// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "nsd/nsd_mocks.h"
#include "tests/random_helpers.h"
#include <gtest/gtest.h>

#include "common_shared/cryptography/utils/secret_derivation.h"
#include "common_shared/nsd/hidden_nsd/hidden_nsd_server.h"
#include "common_shared/nsd/nsd_utils_internal.h"

#include "client_shared/client_connection_helpers.h"
#include "client_shared/nsd_client.h"

#include "server_shared/nsd_server.h"

namespace
{
	ServiceFinder::Client::NsdClientConfig makeClientConfig(ClientConfigStorage::ServerData serverData, size_t clientTagCount = 1)
	{
		ServiceFinder::Client::NsdClientConfig config;
		config.discoveryPort = 1234;
		config.broadcastIntervalSec = 0.01f;
		config.broadcastCount = 5;
		config.extraWaitTimeAfterLastBroadcastSec = 0.01f;
		config.clientTagCount = clientTagCount;
		config.periodIndex = NsdUtils::getCurrentTagRotationPeriod();
		config.serverData = std::move(serverData);
		return config;
	}
} // namespace

class NsdClientSharedTest : public testing::Test
{
protected:
	NsdTestMocks mocks;

	void SetUp() override
	{
		mocks.setUp();
	}

	void TearDown() override
	{
		mocks.tearDown();
	}
};

TEST_F(NsdClientSharedTest, EmptyServerData_RunNsdClient_ReturnsErrorWithoutCallingResultFunction)
{
	bool resultFunctionCalled = false;
	const auto error = ServiceFinder::Client::runNsdClient(
		makeClientConfig(ClientConfigStorage::ServerData{}),
		[&resultFunctionCalled](NsdUtils::DiscoveryResult&&) {
			resultFunctionCalled = true;
		}
	);

	ASSERT_TRUE(error.has_value());
	EXPECT_NE(error->find("credentials"), std::string::npos);
	EXPECT_FALSE(resultFunctionCalled);
}

TEST_F(NsdClientSharedTest, MatchingSecret_RunNsdClient_FindsServerAndForwardsExtraData)
{
	const Network::RawSocket serverSocket = mocks.openListenServerSocket("10.101.1.2");
	const std::string secret = "client shared secret";
	const ServiceFinder::Secrets::NsdCredentials credentials = ServiceFinder::Secrets::deriveNsdCredentials(secret);
	const std::array<std::byte, 4> payload = { std::byte{ 1 }, std::byte{ 2 }, std::byte{ 3 }, std::byte{ 4 } };

	auto initHashesAndTagsFn = [&credentials](int32_t currentPeriod, HiddenNsdServer::ClientHashes& clientHashes, HiddenNsdServer::ClientEncryptionKeys& encryptionKeys, HiddenNsdServer::ClientPorts& clientPorts, HiddenNsdServer::ClientHashIds& clientHashIds, Cryptography::IdentificationTagMap& tagMap) {
		clientHashes.push_back(credentials.identificationHash.clone());
		encryptionKeys.push_back(credentials.encryptionKey.clone());
		clientPorts.push_back(3456);
		clientHashIds.push_back(0);
		tagMap.updateTagMap(clientHashes, 0, currentPeriod);
	};
	auto updateHashesFn = [](HiddenNsdServer::ClientHashes&, HiddenNsdServer::ClientEncryptionKeys&, HiddenNsdServer::ClientPorts&, HiddenNsdServer::ClientHashIds&, size_t& outNumAddedClients, std::vector<size_t>&) {
		outNumAddedClients = 0;
	};
	auto onTagConsumedFn = [](const Cryptography::IdentificationTagMap::TagPayload&) {
	};

	auto serverThread = std::thread([serverSocket, &payload, &initHashesAndTagsFn, &updateHashesFn, &onTagConsumedFn] {
		HiddenNsdServer::listen(
			serverSocket,
			Network::AddressType::IpV4,
			"0.0.0.0",
			1234,
			payload,
			initHashesAndTagsFn,
			updateHashesFn,
			onTagConsumedFn
		);
	});

	std::vector<NsdUtils::DiscoveryResult> results;
	const auto error = ServiceFinder::Client::runNsdClient(
		makeClientConfig(ClientShared::deriveServerDataFromSharedSecret(secret)),
		[&results](NsdUtils::DiscoveryResult&& result) {
			results.push_back(std::move(result));
		}
	);

	mocks.closeServerSocket(serverSocket);
	serverThread.join();

	EXPECT_FALSE(error.has_value());
	ASSERT_EQ(results.size(), size_t{ 1 });
	EXPECT_EQ(results.front().state, NsdUtils::DiscoveryState::Added);
	EXPECT_EQ(results.front().address.toString(), "10.101.1.2:3456");
	EXPECT_EQ(results.front().extraData, std::vector<std::byte>(payload.begin(), payload.end()));
}

TEST_F(NsdClientSharedTest, MultipleClientTags_RunNsdClient_FindsServer)
{
	const Network::RawSocket serverSocket = mocks.openListenServerSocket("10.101.1.3");
	const std::string secret = "secret with several tags";
	const ServiceFinder::Secrets::NsdCredentials credentials = ServiceFinder::Secrets::deriveNsdCredentials(secret);

	auto initHashesAndTagsFn = [&credentials](int32_t currentPeriod, HiddenNsdServer::ClientHashes& clientHashes, HiddenNsdServer::ClientEncryptionKeys& encryptionKeys, HiddenNsdServer::ClientPorts& clientPorts, HiddenNsdServer::ClientHashIds& clientHashIds, Cryptography::IdentificationTagMap& tagMap) {
		clientHashes.push_back(credentials.identificationHash.clone());
		encryptionKeys.push_back(credentials.encryptionKey.clone());
		clientPorts.push_back(3456);
		clientHashIds.push_back(0);
		tagMap.updateTagMap(clientHashes, 0, currentPeriod);
	};
	auto updateHashesFn = [](HiddenNsdServer::ClientHashes&, HiddenNsdServer::ClientEncryptionKeys&, HiddenNsdServer::ClientPorts&, HiddenNsdServer::ClientHashIds&, size_t& outNumAddedClients, std::vector<size_t>&) {
		outNumAddedClients = 0;
	};
	auto onTagConsumedFn = [](const Cryptography::IdentificationTagMap::TagPayload&) {
	};

	auto serverThread = std::thread([serverSocket, &initHashesAndTagsFn, &updateHashesFn, &onTagConsumedFn] {
		HiddenNsdServer::listen(
			serverSocket,
			Network::AddressType::IpV4,
			"0.0.0.0",
			1234,
			{},
			initHashesAndTagsFn,
			updateHashesFn,
			onTagConsumedFn
		);
	});

	std::vector<NsdUtils::DiscoveryResult> results;
	const auto error = ServiceFinder::Client::runNsdClient(
		makeClientConfig(ClientShared::deriveServerDataFromSharedSecret(secret), 3),
		[&results](NsdUtils::DiscoveryResult&& result) {
			results.push_back(std::move(result));
		}
	);

	mocks.closeServerSocket(serverSocket);
	serverThread.join();

	EXPECT_FALSE(error.has_value());
	ASSERT_EQ(results.size(), size_t{ 1 });
	EXPECT_EQ(results.front().address.toString(), "10.101.1.3:3456");
}

TEST_F(NsdClientSharedTest, WrongSecret_RunNsdClient_FindsNothing)
{
	const Network::RawSocket serverSocket = mocks.openListenServerSocket("10.101.1.4");
	const ServiceFinder::Secrets::NsdCredentials credentials = ServiceFinder::Secrets::deriveNsdCredentials("the right secret");

	auto initHashesAndTagsFn = [&credentials](int32_t currentPeriod, HiddenNsdServer::ClientHashes& clientHashes, HiddenNsdServer::ClientEncryptionKeys& encryptionKeys, HiddenNsdServer::ClientPorts& clientPorts, HiddenNsdServer::ClientHashIds& clientHashIds, Cryptography::IdentificationTagMap& tagMap) {
		clientHashes.push_back(credentials.identificationHash.clone());
		encryptionKeys.push_back(credentials.encryptionKey.clone());
		clientPorts.push_back(3456);
		clientHashIds.push_back(0);
		tagMap.updateTagMap(clientHashes, 0, currentPeriod);
	};
	auto updateHashesFn = [](HiddenNsdServer::ClientHashes&, HiddenNsdServer::ClientEncryptionKeys&, HiddenNsdServer::ClientPorts&, HiddenNsdServer::ClientHashIds&, size_t& outNumAddedClients, std::vector<size_t>&) {
		outNumAddedClients = 0;
	};
	auto onTagConsumedFn = [](const Cryptography::IdentificationTagMap::TagPayload&) {
	};

	auto serverThread = std::thread([serverSocket, &initHashesAndTagsFn, &updateHashesFn, &onTagConsumedFn] {
		HiddenNsdServer::listen(
			serverSocket,
			Network::AddressType::IpV4,
			"0.0.0.0",
			1234,
			{},
			initHashesAndTagsFn,
			updateHashesFn,
			onTagConsumedFn
		);
	});

	size_t resultCount = 0;
	const auto error = ServiceFinder::Client::runNsdClient(
		makeClientConfig(ClientShared::deriveServerDataFromSharedSecret("the wrong secret")),
		[&resultCount](NsdUtils::DiscoveryResult&&) {
			++resultCount;
		}
	);

	mocks.closeServerSocket(serverSocket);
	serverThread.join();

	EXPECT_FALSE(error.has_value());
	EXPECT_EQ(resultCount, size_t{ 0 });
}

TEST_F(NsdClientSharedTest, SameSecret_ActualServerAndClient_DiscoversServer)
{
	std::atomic_bool serverBound{ false };
	const auto originalBindMock = NsdInternalUtils::gBindServerSocketMock;
	NsdInternalUtils::gBindServerSocketMock = [&originalBindMock, &serverBound](const Network::RawSocket socket, const uint16_t port) {
		originalBindMock(socket, port);
		serverBound = true;
	};

	ServiceFinder::Server::NsdServerConfig serverConfig;
	serverConfig.discoveryPort = 1234;
	serverConfig.sharedSecret = "end to end shared secret";

	std::optional<std::string> serverError;
	std::thread serverThread([&serverConfig, &serverError] {
		serverError = ServiceFinder::Server::runNsdServer(serverConfig);
	});

	for (int i = 0; i < 5000 && !serverBound.load(); ++i)
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	ASSERT_TRUE(serverBound.load()) << "The server did not bind its socket in time";

	std::vector<NsdUtils::DiscoveryResult> results;
	ServiceFinder::Client::NsdClientConfig clientConfig = makeClientConfig(ClientShared::deriveServerDataFromSharedSecret(serverConfig.sharedSecret));
	const auto clientError = ServiceFinder::Client::runNsdClient(
		clientConfig,
		[&results](NsdUtils::DiscoveryResult&& result) {
			results.push_back(std::move(result));
		}
	);

	mocks.closeHookedServerSocket();
	serverThread.join();
	NsdInternalUtils::gBindServerSocketMock = originalBindMock;

	EXPECT_FALSE(clientError.has_value());
	ASSERT_EQ(results.size(), size_t{ 1 });
	EXPECT_EQ(results.front().state, NsdUtils::DiscoveryState::Added);
	EXPECT_EQ(results.front().address.toString(), "10.101.2.1:0");
	EXPECT_FALSE(serverError.has_value());
}

TEST_F(NsdClientSharedTest, NonDefaultPeriodAndTagIndex_RunNsdClient_FindsServerAndUsesReservedIndices)
{
	constexpr int32_t PeriodIndex = 700;
	constexpr uint32_t FirstTagIndexInPeriod = 10;
	constexpr int BroadcastCount = 3;
	mocks.setCurrentKeyRotationPeriod(PeriodIndex);

	const Network::RawSocket serverSocket = mocks.openListenServerSocket("10.101.1.5");
	const std::string secret = "secret with reserved tag indices";
	const ServiceFinder::Secrets::NsdCredentials credentials = ServiceFinder::Secrets::deriveNsdCredentials(secret);

	auto initHashesAndTagsFn = [&credentials](int32_t currentPeriod, HiddenNsdServer::ClientHashes& clientHashes, HiddenNsdServer::ClientEncryptionKeys& encryptionKeys, HiddenNsdServer::ClientPorts& clientPorts, HiddenNsdServer::ClientHashIds& clientHashIds, Cryptography::IdentificationTagMap& tagMap) {
		clientHashes.push_back(credentials.identificationHash.clone());
		encryptionKeys.push_back(credentials.encryptionKey.clone());
		clientPorts.push_back(3456);
		clientHashIds.push_back(0);
		const std::array<uint32_t, 1> firstUnconsumedIndexes = { FirstTagIndexInPeriod };
		tagMap.appendOneClientTagsForPeriods(clientHashes[0], 0, currentPeriod, currentPeriod, firstUnconsumedIndexes);
	};
	auto updateHashesFn = [](HiddenNsdServer::ClientHashes&, HiddenNsdServer::ClientEncryptionKeys&, HiddenNsdServer::ClientPorts&, HiddenNsdServer::ClientHashIds&, size_t& outNumAddedClients, std::vector<size_t>&) {
		outNumAddedClients = 0;
	};

	std::mutex consumedMutex;
	std::atomic<int> consumedCount{ 0 };
	std::vector<Cryptography::IdentificationTagMap::TagPayload> consumedTags;
	auto onTagConsumedFn = [&consumedMutex, &consumedCount, &consumedTags](const Cryptography::IdentificationTagMap::TagPayload& payload) {
		{
			std::scoped_lock l(consumedMutex);
			consumedTags.push_back(payload);
		}
		consumedCount.fetch_add(1, std::memory_order::relaxed);
	};

	auto serverThread = std::thread([serverSocket, &initHashesAndTagsFn, &updateHashesFn, &onTagConsumedFn] {
		HiddenNsdServer::listen(
			serverSocket,
			Network::AddressType::IpV4,
			"0.0.0.0",
			1234,
			{},
			initHashesAndTagsFn,
			updateHashesFn,
			onTagConsumedFn
		);
	});

	ServiceFinder::Client::NsdClientConfig config = makeClientConfig(ClientShared::deriveServerDataFromSharedSecret(secret));
	config.broadcastCount = BroadcastCount;
	config.periodIndex = PeriodIndex;
	config.firstTagIndexInPeriod = FirstTagIndexInPeriod;

	std::vector<NsdUtils::DiscoveryResult> results;
	const auto error = ServiceFinder::Client::runNsdClient(
		config,
		[&results](NsdUtils::DiscoveryResult&& result) {
			results.push_back(std::move(result));
		}
	);

	for (int i = 0; i < 2000 && consumedCount.load(std::memory_order::relaxed) < BroadcastCount; ++i)
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}

	mocks.closeServerSocket(serverSocket);
	serverThread.join();

	EXPECT_FALSE(error.has_value());
	ASSERT_EQ(results.size(), size_t{ 1 });
	EXPECT_EQ(results.front().state, NsdUtils::DiscoveryState::Added);
	EXPECT_EQ(results.front().address.toString(), "10.101.1.5:3456");

	ASSERT_EQ(consumedTags.size(), size_t{ BroadcastCount });
	for (int i = 0; i < BroadcastCount; ++i)
	{
		EXPECT_EQ(consumedTags[i].periodIndex, static_cast<uint32_t>(PeriodIndex));
		EXPECT_EQ(consumedTags[i].keyIndexInPeriod, FirstTagIndexInPeriod + static_cast<uint32_t>(i));
	}
}
