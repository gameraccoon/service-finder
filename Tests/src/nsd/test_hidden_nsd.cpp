// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <atomic>
#include <cstring>

#include "nsd/nsd_mocks.h"
#include "tests/helper_utils.h"
#include "tests/random_helpers.h"
#include <gtest/gtest.h>

#include "common_shared/nsd/hidden_nsd/hidden_nsd_client.h"
#include "common_shared/nsd/hidden_nsd/hidden_nsd_server.h"

class HiddenNsdTest : public testing::Test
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

// baseline test that confirms the "golden path" of the functionality works
TEST_F(HiddenNsdTest, NsdServer_StartClient_FindTheServer)
{
	Network::RawSocket serverSocket = mocks.openListenServerSocket("10.101.1.2");
	Cryptography::HashResult clientHash;
	fillWithTestRandomBytes(clientHash, getSessionRandomSeed());
	Cryptography::CipherKey encryptionKey;
	fillWithTestRandomBytes(encryptionKey, getSessionRandomSeed() + 1);
	constexpr uint16_t nsdPort = 1234;

	auto initHashesAndTagsFn = [&clientHash, &encryptionKey](int32_t currentPeriod, std::vector<Cryptography::HashResult>& clientHashes, std::vector<Cryptography::CipherKey>& encryptionKeys, HiddenNsdServer::ClientPorts& clientPorts, std::vector<uint32_t>& clientIndices, Cryptography::IdentificationTagMap& tagMap) {
		clientHashes.push_back(clientHash.clone());
		encryptionKeys.push_back(encryptionKey.clone());
		clientPorts.push_back(3456);
		clientIndices.push_back(0);
		tagMap.updateTagMap(clientHashes, 0, currentPeriod);
	};

	auto updateClientHashesFn = [](std::vector<Cryptography::HashResult>& /*clientHashes*/, std::vector<Cryptography::CipherKey>& /*encryptionKeys*/, HiddenNsdServer::ClientPorts& /*clientPorts*/, std::vector<uint32_t>& /*clientIndices*/, size_t& /*outNumAddedClients*/, std::vector<size_t>& /*inOutClientsToRemove*/) {
	};

	std::atomic<int> numTagsConsumed = 0;
	const auto onNsdTagConsumedFn = [&numTagsConsumed](const Cryptography::IdentificationTagMap::TagPayload& /*tagPayload*/) {
		numTagsConsumed.fetch_add(1, std::memory_order::relaxed);
	};

	auto serverThread = std::thread([serverSocket, &initHashesAndTagsFn, &updateClientHashesFn, &onNsdTagConsumedFn] {
		constexpr std::string_view payload = "test data";
		constexpr const char* networkInterface = "0.0.0.0";
		HiddenNsdServer::listen(
			serverSocket,
			Network::AddressType::IpV4,
			networkInterface,
			nsdPort,
			std::as_bytes(std::span(payload)),
			initHashesAndTagsFn,
			updateClientHashesFn,
			onNsdTagConsumedFn
		);
	});

	std::atomic_bool gotAnswer{ false };
	auto answerFn = [&clientStopSignal = mocks.clientStopSignal, &gotAnswer](NsdUtils::DiscoveryResult&& result) {
		clientStopSignal.store(true, std::memory_order::relaxed);
		gotAnswer.store(true, std::memory_order::relaxed);

		const std::string expectedPayloadStr = "test data";
		const std::span<const std::byte> expectedPayload = std::as_bytes(std::span(expectedPayloadStr));

		ASSERT_EQ(result.state, NsdUtils::DiscoveryState::Added);
		EXPECT_EQ(result.address.addressType, Network::AddressType::IpV4);
		EXPECT_EQ(result.address.toString(), "10.101.1.2:3456");
		assertSpansEqual(std::vector<std::byte>(expectedPayload.begin(), expectedPayload.end()), result.extraData);
	};

	std::vector<HiddenNsdClient::NsdServerData> serverData;
	serverData.emplace_back(clientHash.clone(), encryptionKey.clone(), 0);
	constexpr float timeBetweenBroadcastsSec = 0.01f;
	constexpr int numberOfBroadcasts = 5;
	constexpr float extraWaitTimeAfterLastBroadcastSec = 0.01f;
	HiddenNsdClient::processServiceDiscoveryThread(
		Network::AddressType::IpV4,
		nsdPort,
		timeBetweenBroadcastsSec,
		numberOfBroadcasts,
		extraWaitTimeAfterLastBroadcastSec,
		NsdUtils::getCurrentTagRotationPeriod(),
		serverData,
		answerFn
	);
	EXPECT_TRUE(gotAnswer.load(std::memory_order::relaxed));

	mocks.closeServerSocket(serverSocket);
	serverThread.join();

	EXPECT_EQ(numTagsConsumed.load(std::memory_order::relaxed), 5);
}

TEST_F(HiddenNsdTest, NsdServer_CustomTagsPerPeriod1024_ClientFindsServer)
{
	Network::RawSocket serverSocket = mocks.openListenServerSocket("10.101.1.2");
	Cryptography::HashResult clientHash;
	fillWithTestRandomBytes(clientHash, getSessionRandomSeed());
	Cryptography::CipherKey encryptionKey;
	fillWithTestRandomBytes(encryptionKey, getSessionRandomSeed() + 1);
	constexpr uint16_t nsdPort = 1235;

	auto initHashesAndTagsFn = [&clientHash, &encryptionKey](int32_t currentPeriod, std::vector<Cryptography::HashResult>& clientHashes, std::vector<Cryptography::CipherKey>& encryptionKeys, HiddenNsdServer::ClientPorts& clientPorts, std::vector<uint32_t>& clientIndices, Cryptography::IdentificationTagMap& tagMap) {
		clientHashes.push_back(clientHash.clone());
		encryptionKeys.push_back(encryptionKey.clone());
		clientPorts.push_back(3456);
		clientIndices.push_back(0);
		tagMap.updateTagMap(clientHashes, 0, currentPeriod);
	};

	auto updateClientHashesFn = [](std::vector<Cryptography::HashResult>& /*clientHashes*/, std::vector<Cryptography::CipherKey>& /*encryptionKeys*/, HiddenNsdServer::ClientPorts& /*clientPorts*/, std::vector<uint32_t>& /*clientIndices*/, size_t& /*outNumAddedClients*/, std::vector<size_t>& /*inOutClientsToRemove*/) {
	};

	std::atomic<int> numTagsConsumed = 0;
	const auto onNsdTagConsumedFn = [&numTagsConsumed](const Cryptography::IdentificationTagMap::TagPayload& /*tagPayload*/) {
		numTagsConsumed.fetch_add(1, std::memory_order::relaxed);
	};

	auto serverThread = std::thread([serverSocket, &initHashesAndTagsFn, &updateClientHashesFn, &onNsdTagConsumedFn] {
		constexpr std::string_view payload = "test data";
		constexpr const char* networkInterface = "0.0.0.0";
		HiddenNsdServer::listen(
			serverSocket,
			Network::AddressType::IpV4,
			networkInterface,
			nsdPort,
			std::as_bytes(std::span(payload)),
			initHashesAndTagsFn,
			updateClientHashesFn,
			onNsdTagConsumedFn,
			1024
		);
	});

	std::atomic_bool gotAnswer{ false };
	auto answerFn = [&clientStopSignal = mocks.clientStopSignal, &gotAnswer](NsdUtils::DiscoveryResult&& result) {
		clientStopSignal.store(true, std::memory_order::relaxed);
		gotAnswer.store(true, std::memory_order::relaxed);

		const std::string expectedPayloadStr = "test data";
		const std::span<const std::byte> expectedPayload = std::as_bytes(std::span(expectedPayloadStr));

		ASSERT_EQ(result.state, NsdUtils::DiscoveryState::Added);
		EXPECT_EQ(result.address.addressType, Network::AddressType::IpV4);
		EXPECT_EQ(result.address.toString(), "10.101.1.2:3456");
		assertSpansEqual(std::vector<std::byte>(expectedPayload.begin(), expectedPayload.end()), result.extraData);
	};

	std::vector<HiddenNsdClient::NsdServerData> serverData;
	serverData.emplace_back(clientHash.clone(), encryptionKey.clone(), 300);
	constexpr float timeBetweenBroadcastsSec = 0.01f;
	constexpr int numberOfBroadcasts = 5;
	constexpr float extraWaitTimeAfterLastBroadcastSec = 0.01f;
	HiddenNsdClient::processServiceDiscoveryThread(
		Network::AddressType::IpV4,
		nsdPort,
		timeBetweenBroadcastsSec,
		numberOfBroadcasts,
		extraWaitTimeAfterLastBroadcastSec,
		NsdUtils::getCurrentTagRotationPeriod(),
		serverData,
		answerFn
	);
	EXPECT_TRUE(gotAnswer.load(std::memory_order::relaxed));

	mocks.closeServerSocket(serverSocket);
	serverThread.join();

	EXPECT_EQ(numTagsConsumed.load(std::memory_order::relaxed), 5);
}

TEST_F(HiddenNsdTest, NsdServer_AddAndRemovePairedClient_ClientIsNotRecognizedAnymore)
{
	Network::RawSocket serverSocket = mocks.openListenServerSocket("10.101.1.2");
	Cryptography::HashResult clientHash;
	fillWithTestRandomBytes(clientHash, getSessionRandomSeed());
	Cryptography::CipherKey encryptionKey;
	fillWithTestRandomBytes(encryptionKey, getSessionRandomSeed() + 1);
	constexpr uint16_t nsdPort = 1234;
	std::atomic_bool timeToRemove = false;
	const int32_t keyRotationPeriod = getRandom<int32_t>(getSessionRandomSeed());
	mocks.setCurrentKeyRotationPeriod(keyRotationPeriod);

	auto initHashesAndTagsFn = [&clientHash, &encryptionKey](int32_t currentPeriod, std::vector<Cryptography::HashResult>& clientHashes, std::vector<Cryptography::CipherKey>& encryptionKeys, HiddenNsdServer::ClientPorts& clientPorts, std::vector<uint32_t>& clientIndices, Cryptography::IdentificationTagMap& tagMap) {
		clientHashes.push_back(clientHash.clone());
		encryptionKeys.push_back(encryptionKey.clone());
		clientPorts.push_back(3456);
		clientIndices.push_back(0);
		tagMap.updateTagMap(clientHashes, 0, currentPeriod);
	};

	auto updateClientHashesFn = [&timeToRemove](std::vector<Cryptography::HashResult>& clientHashes, std::vector<Cryptography::CipherKey>& /*encryptionKeys*/, HiddenNsdServer::ClientPorts& /*clientPorts*/, std::vector<uint32_t>& /*clientIndices*/, size_t& outNumAddedClients, std::vector<size_t>& inOutClientsToRemove) {
		if (timeToRemove.load(std::memory_order::relaxed))
		{
			outNumAddedClients = 0;
			if (!clientHashes.empty())
			{
				for (size_t i = 0; i < clientHashes.size(); ++i)
				{
					inOutClientsToRemove.push_back(i);
				}
			}
		}
	};

	std::atomic<int> numTagsConsumed = 0;
	const auto onNsdTagConsumedFn = [&numTagsConsumed](const Cryptography::IdentificationTagMap::TagPayload& /*tagMap*/) {
		numTagsConsumed.fetch_add(1, std::memory_order::relaxed);
	};

	auto serverThread = std::thread([serverSocket, &initHashesAndTagsFn, &updateClientHashesFn, &onNsdTagConsumedFn] {
		constexpr std::string_view payload = "test data";
		constexpr const char* networkInterface = "0.0.0.0";
		HiddenNsdServer::listen(
			serverSocket,
			Network::AddressType::IpV4,
			networkInterface,
			nsdPort,
			std::as_bytes(std::span(payload)),
			initHashesAndTagsFn,
			updateClientHashesFn,
			onNsdTagConsumedFn
		);
	});

	std::atomic_bool gotAnswer{ false };
	auto answerFn = [&clientStopSignal = mocks.clientStopSignal, &gotAnswer](NsdUtils::DiscoveryResult&& result) {
		clientStopSignal.store(true, std::memory_order::relaxed);
		gotAnswer.store(true, std::memory_order::relaxed);

		const std::string expectedPayloadStr = "test data";
		const std::span<const std::byte> expectedPayload = std::as_bytes(std::span(expectedPayloadStr));

		ASSERT_EQ(result.state, NsdUtils::DiscoveryState::Added);
		EXPECT_EQ(result.address.addressType, Network::AddressType::IpV4);
		EXPECT_EQ(result.address.toString(), "10.101.1.2:3456");
		assertSpansEqual(std::vector<std::byte>(expectedPayload.begin(), expectedPayload.end()), result.extraData);
	};

	std::vector<HiddenNsdClient::NsdServerData> serverData;
	serverData.emplace_back(clientHash.clone(), encryptionKey.clone(), 0);
	constexpr float timeBetweenBroadcastsSec = 0.01f;
	constexpr int numberOfBroadcasts = 5;
	constexpr float extraWaitTimeAfterLastBroadcastSec = 0.01f;
	HiddenNsdClient::processServiceDiscoveryThread(
		Network::AddressType::IpV4,
		nsdPort,
		timeBetweenBroadcastsSec,
		numberOfBroadcasts,
		extraWaitTimeAfterLastBroadcastSec,
		keyRotationPeriod,
		serverData,
		answerFn
	);
	EXPECT_TRUE(gotAnswer.load(std::memory_order::relaxed));

	EXPECT_EQ(numTagsConsumed.load(std::memory_order::relaxed), 5);

	gotAnswer.store(false, std::memory_order::relaxed);
	timeToRemove.store(true, std::memory_order::relaxed);
	mocks.setCurrentKeyRotationPeriod(keyRotationPeriod + 1);

	HiddenNsdClient::processServiceDiscoveryThread(
		Network::AddressType::IpV4,
		nsdPort,
		timeBetweenBroadcastsSec,
		numberOfBroadcasts,
		extraWaitTimeAfterLastBroadcastSec,
		keyRotationPeriod + 1,
		serverData,
		answerFn
	);
	EXPECT_FALSE(gotAnswer.load(std::memory_order::relaxed));

	mocks.closeServerSocket(serverSocket);
	serverThread.join();

	EXPECT_EQ(numTagsConsumed.load(std::memory_order::relaxed), 5);
}

// each client should get its own advertised port in the answer, even though
// the client never learns its server-side client index
TEST_F(HiddenNsdTest, NsdServer_TwoClients_EachClientGetsItsOwnPort)
{
	Network::RawSocket serverSocket = mocks.openListenServerSocket("10.101.1.2");
	Cryptography::HashResult clientHash1;
	fillWithTestRandomBytes(clientHash1, getSessionRandomSeed());
	Cryptography::CipherKey encryptionKey1;
	fillWithTestRandomBytes(encryptionKey1, getSessionRandomSeed() + 1);
	Cryptography::HashResult clientHash2;
	fillWithTestRandomBytes(clientHash2, getSessionRandomSeed() + 2);
	Cryptography::CipherKey encryptionKey2;
	fillWithTestRandomBytes(encryptionKey2, getSessionRandomSeed() + 3);
	constexpr uint16_t nsdPort = 1234;
	constexpr uint16_t firstClientPort = 3456;
	constexpr uint16_t secondClientPort = 4567;

	auto initHashesAndTagsFn = [&clientHash1, &encryptionKey1, &clientHash2, &encryptionKey2, firstClientPort, secondClientPort](int32_t currentPeriod, HiddenNsdServer::ClientHashes& clientHashes, HiddenNsdServer::ClientEncryptionKeys& encryptionKeys, HiddenNsdServer::ClientPorts& clientPorts, std::vector<uint32_t>& clientIndices, Cryptography::IdentificationTagMap& tagMap) {
		clientHashes.push_back(clientHash1.clone());
		encryptionKeys.push_back(encryptionKey1.clone());
		clientPorts.push_back(firstClientPort);
		clientIndices.push_back(0);
		clientHashes.push_back(clientHash2.clone());
		encryptionKeys.push_back(encryptionKey2.clone());
		clientPorts.push_back(secondClientPort);
		clientIndices.push_back(1);
		tagMap.updateTagMap(clientHashes, 0, currentPeriod);
	};

	auto updateClientHashesFn = [](HiddenNsdServer::ClientHashes& /*clientHashes*/, HiddenNsdServer::ClientEncryptionKeys& /*encryptionKeys*/, HiddenNsdServer::ClientPorts& /*clientPorts*/, std::vector<uint32_t>& /*clientIndices*/, size_t& /*outNumAddedClients*/, std::vector<size_t>& /*inOutClientsToRemove*/) {
	};

	std::atomic<int> numTagsConsumed = 0;
	const auto onNsdTagConsumedFn = [&numTagsConsumed](const Cryptography::IdentificationTagMap::TagPayload& /*tagPayload*/) {
		numTagsConsumed.fetch_add(1, std::memory_order::relaxed);
	};

	auto serverThread = std::thread([serverSocket, &initHashesAndTagsFn, &updateClientHashesFn, &onNsdTagConsumedFn] {
		constexpr std::string_view payload = "test data";
		constexpr const char* networkInterface = "0.0.0.0";
		HiddenNsdServer::listen(
			serverSocket,
			Network::AddressType::IpV4,
			networkInterface,
			nsdPort,
			std::as_bytes(std::span(payload)),
			initHashesAndTagsFn,
			updateClientHashesFn,
			onNsdTagConsumedFn
		);
	});

	std::atomic_bool gotAnswer1{ false };
	std::atomic_bool gotAnswer2{ false };
	auto answerFn1 = [&clientStopSignal = mocks.clientStopSignal, &gotAnswer1](NsdUtils::DiscoveryResult&& result) {
		clientStopSignal.store(true, std::memory_order::relaxed);
		gotAnswer1.store(true, std::memory_order::relaxed);

		const std::string expectedPayloadStr = "test data";
		const std::span<const std::byte> expectedPayload = std::as_bytes(std::span(expectedPayloadStr));

		ASSERT_EQ(result.state, NsdUtils::DiscoveryState::Added);
		EXPECT_EQ(result.address.addressType, Network::AddressType::IpV4);
		EXPECT_EQ(result.address.toString(), "10.101.1.2:3456");
		assertSpansEqual(std::vector<std::byte>(expectedPayload.begin(), expectedPayload.end()), result.extraData);
	};
	auto answerFn2 = [&clientStopSignal = mocks.clientStopSignal, &gotAnswer2](NsdUtils::DiscoveryResult&& result) {
		clientStopSignal.store(true, std::memory_order::relaxed);
		gotAnswer2.store(true, std::memory_order::relaxed);

		const std::string expectedPayloadStr = "test data";
		const std::span<const std::byte> expectedPayload = std::as_bytes(std::span(expectedPayloadStr));

		ASSERT_EQ(result.state, NsdUtils::DiscoveryState::Added);
		EXPECT_EQ(result.address.addressType, Network::AddressType::IpV4);
		EXPECT_EQ(result.address.toString(), "10.101.1.2:4567");
		assertSpansEqual(std::vector<std::byte>(expectedPayload.begin(), expectedPayload.end()), result.extraData);
	};

	std::vector<HiddenNsdClient::NsdServerData> serverData;
	serverData.emplace_back(clientHash1.clone(), encryptionKey1.clone(), 0);
	serverData.emplace_back(clientHash2.clone(), encryptionKey2.clone(), 0);
	constexpr float timeBetweenBroadcastsSec = 0.01f;
	constexpr int numberOfBroadcasts = 5;
	constexpr float extraWaitTimeAfterLastBroadcastSec = 0.01f;
	HiddenNsdClient::processServiceDiscoveryThread(
		Network::AddressType::IpV4,
		nsdPort,
		timeBetweenBroadcastsSec,
		numberOfBroadcasts,
		extraWaitTimeAfterLastBroadcastSec,
		NsdUtils::getCurrentTagRotationPeriod(),
		serverData,
		answerFn1
	);
	EXPECT_TRUE(gotAnswer1.load(std::memory_order::relaxed));

	HiddenNsdClient::processServiceDiscoveryThread(
		Network::AddressType::IpV4,
		nsdPort,
		timeBetweenBroadcastsSec,
		numberOfBroadcasts,
		extraWaitTimeAfterLastBroadcastSec,
		NsdUtils::getCurrentTagRotationPeriod(),
		serverData,
		answerFn2
	);
	EXPECT_TRUE(gotAnswer2.load(std::memory_order::relaxed));

	mocks.closeServerSocket(serverSocket);
	serverThread.join();

	// each client consumes only its own tags, so 5 tags per client
	EXPECT_EQ(numTagsConsumed.load(std::memory_order::relaxed), 10);
}

// port 0 should be advertised literally, not treated as "no port"
TEST_F(HiddenNsdTest, NsdServer_ClientWithPortZero_AdvertisesPortZero)
{
	Network::RawSocket serverSocket = mocks.openListenServerSocket("10.101.1.2");
	Cryptography::HashResult clientHash;
	fillWithTestRandomBytes(clientHash, getSessionRandomSeed());
	Cryptography::CipherKey encryptionKey;
	fillWithTestRandomBytes(encryptionKey, getSessionRandomSeed() + 1);
	constexpr uint16_t nsdPort = 1234;

	auto initHashesAndTagsFn = [&clientHash, &encryptionKey](int32_t currentPeriod, std::vector<Cryptography::HashResult>& clientHashes, std::vector<Cryptography::CipherKey>& encryptionKeys, HiddenNsdServer::ClientPorts& clientPorts, std::vector<uint32_t>& clientIndices, Cryptography::IdentificationTagMap& tagMap) {
		clientHashes.push_back(clientHash.clone());
		encryptionKeys.push_back(encryptionKey.clone());
		clientPorts.push_back(0);
		clientIndices.push_back(0);
		tagMap.updateTagMap(clientHashes, 0, currentPeriod);
	};

	auto updateClientHashesFn = [](std::vector<Cryptography::HashResult>& /*clientHashes*/, std::vector<Cryptography::CipherKey>& /*encryptionKeys*/, HiddenNsdServer::ClientPorts& /*clientPorts*/, std::vector<uint32_t>& /*clientIndices*/, size_t& /*outNumAddedClients*/, std::vector<size_t>& /*inOutClientsToRemove*/) {
	};

	std::atomic<int> numTagsConsumed = 0;
	const auto onNsdTagConsumedFn = [&numTagsConsumed](const Cryptography::IdentificationTagMap::TagPayload& /*tagPayload*/) {
		numTagsConsumed.fetch_add(1, std::memory_order::relaxed);
	};

	auto serverThread = std::thread([serverSocket, &initHashesAndTagsFn, &updateClientHashesFn, &onNsdTagConsumedFn] {
		constexpr std::string_view payload = "test data";
		constexpr const char* networkInterface = "0.0.0.0";
		HiddenNsdServer::listen(
			serverSocket,
			Network::AddressType::IpV4,
			networkInterface,
			nsdPort,
			std::as_bytes(std::span(payload)),
			initHashesAndTagsFn,
			updateClientHashesFn,
			onNsdTagConsumedFn
		);
	});

	std::atomic_bool gotAnswer{ false };
	auto answerFn = [&clientStopSignal = mocks.clientStopSignal, &gotAnswer](NsdUtils::DiscoveryResult&& result) {
		clientStopSignal.store(true, std::memory_order::relaxed);
		gotAnswer.store(true, std::memory_order::relaxed);

		const std::string expectedPayloadStr = "test data";
		const std::span<const std::byte> expectedPayload = std::as_bytes(std::span(expectedPayloadStr));

		ASSERT_EQ(result.state, NsdUtils::DiscoveryState::Added);
		EXPECT_EQ(result.address.addressType, Network::AddressType::IpV4);
		EXPECT_EQ(result.address.toString(), "10.101.1.2:0");
		assertSpansEqual(std::vector<std::byte>(expectedPayload.begin(), expectedPayload.end()), result.extraData);
	};

	std::vector<HiddenNsdClient::NsdServerData> serverData;
	serverData.emplace_back(clientHash.clone(), encryptionKey.clone(), 0);
	constexpr float timeBetweenBroadcastsSec = 0.01f;
	constexpr int numberOfBroadcasts = 5;
	constexpr float extraWaitTimeAfterLastBroadcastSec = 0.01f;
	HiddenNsdClient::processServiceDiscoveryThread(
		Network::AddressType::IpV4,
		nsdPort,
		timeBetweenBroadcastsSec,
		numberOfBroadcasts,
		extraWaitTimeAfterLastBroadcastSec,
		NsdUtils::getCurrentTagRotationPeriod(),
		serverData,
		answerFn
	);
	EXPECT_TRUE(gotAnswer.load(std::memory_order::relaxed));

	mocks.closeServerSocket(serverSocket);
	serverThread.join();

	EXPECT_EQ(numTagsConsumed.load(std::memory_order::relaxed), 5);
}

// a client added later through the updater should get its own port, even
// though it was not present when the server started
TEST_F(HiddenNsdTest, NsdServer_ClientAddedLater_ClientGetsItsOwnPort)
{
	Network::RawSocket serverSocket = mocks.openListenServerSocket("10.101.1.2");
	Cryptography::HashResult clientHash1;
	fillWithTestRandomBytes(clientHash1, getSessionRandomSeed());
	Cryptography::CipherKey encryptionKey1;
	fillWithTestRandomBytes(encryptionKey1, getSessionRandomSeed() + 1);
	Cryptography::HashResult clientHash2;
	fillWithTestRandomBytes(clientHash2, getSessionRandomSeed() + 2);
	Cryptography::CipherKey encryptionKey2;
	fillWithTestRandomBytes(encryptionKey2, getSessionRandomSeed() + 3);
	constexpr uint16_t nsdPort = 1234;
	constexpr uint16_t firstClientPort = 3456;
	constexpr uint16_t secondClientPort = 4567;
	std::atomic_bool addSecondClient = false;

	auto initHashesAndTagsFn = [&clientHash1, &encryptionKey1, firstClientPort](int32_t currentPeriod, std::vector<Cryptography::HashResult>& clientHashes, std::vector<Cryptography::CipherKey>& encryptionKeys, HiddenNsdServer::ClientPorts& clientPorts, std::vector<uint32_t>& clientIndices, Cryptography::IdentificationTagMap& tagMap) {
		clientHashes.push_back(clientHash1.clone());
		encryptionKeys.push_back(encryptionKey1.clone());
		clientPorts.push_back(firstClientPort);
		clientIndices.push_back(0);
		tagMap.updateTagMap(clientHashes, 0, currentPeriod);
	};

	auto updateClientHashesFn = [&addSecondClient, &clientHash2, &encryptionKey2, secondClientPort](std::vector<Cryptography::HashResult>& clientHashes, std::vector<Cryptography::CipherKey>& encryptionKeys, HiddenNsdServer::ClientPorts& clientPorts, std::vector<uint32_t>& clientIndices, size_t& outNumAddedClients, std::vector<size_t>& /*inOutClientsToRemove*/) {
		if (addSecondClient.load(std::memory_order::relaxed) && clientHashes.size() == 1)
		{
			clientHashes.push_back(clientHash2.clone());
			encryptionKeys.push_back(encryptionKey2.clone());
			clientPorts.push_back(secondClientPort);
			clientIndices.push_back(1);
			outNumAddedClients = 1;
		}
	};

	std::atomic<int> numTagsConsumed = 0;
	const auto onNsdTagConsumedFn = [&numTagsConsumed](const Cryptography::IdentificationTagMap::TagPayload& /*tagPayload*/) {
		numTagsConsumed.fetch_add(1, std::memory_order::relaxed);
	};

	auto serverThread = std::thread([serverSocket, &initHashesAndTagsFn, &updateClientHashesFn, &onNsdTagConsumedFn] {
		constexpr std::string_view payload = "test data";
		constexpr const char* networkInterface = "0.0.0.0";
		HiddenNsdServer::listen(
			serverSocket,
			Network::AddressType::IpV4,
			networkInterface,
			nsdPort,
			std::as_bytes(std::span(payload)),
			initHashesAndTagsFn,
			updateClientHashesFn,
			onNsdTagConsumedFn
		);
	});

	std::atomic_bool gotAnswer{ false };
	auto answerFn = [&clientStopSignal = mocks.clientStopSignal, &gotAnswer](NsdUtils::DiscoveryResult&& result) {
		clientStopSignal.store(true, std::memory_order::relaxed);
		gotAnswer.store(true, std::memory_order::relaxed);

		const std::string expectedPayloadStr = "test data";
		const std::span<const std::byte> expectedPayload = std::as_bytes(std::span(expectedPayloadStr));

		ASSERT_EQ(result.state, NsdUtils::DiscoveryState::Added);
		EXPECT_EQ(result.address.addressType, Network::AddressType::IpV4);
		EXPECT_EQ(result.address.toString(), "10.101.1.2:4567");
		assertSpansEqual(std::vector<std::byte>(expectedPayload.begin(), expectedPayload.end()), result.extraData);
	};

	// the flag is set before discovery starts, so the server adds the second
	// client when it first processes a request, which is the second client's
	// first broadcast
	addSecondClient.store(true, std::memory_order::relaxed);

	std::vector<HiddenNsdClient::NsdServerData> serverData;
	serverData.emplace_back(clientHash2.clone(), encryptionKey2.clone(), 0);
	constexpr float timeBetweenBroadcastsSec = 0.01f;
	constexpr int numberOfBroadcasts = 5;
	constexpr float extraWaitTimeAfterLastBroadcastSec = 0.01f;
	HiddenNsdClient::processServiceDiscoveryThread(
		Network::AddressType::IpV4,
		nsdPort,
		timeBetweenBroadcastsSec,
		numberOfBroadcasts,
		extraWaitTimeAfterLastBroadcastSec,
		NsdUtils::getCurrentTagRotationPeriod(),
		serverData,
		answerFn
	);
	EXPECT_TRUE(gotAnswer.load(std::memory_order::relaxed));

	mocks.closeServerSocket(serverSocket);
	serverThread.join();

	// the first client never broadcasts, so only the second client's tags are consumed
	EXPECT_EQ(numTagsConsumed.load(std::memory_order::relaxed), 5);
}
