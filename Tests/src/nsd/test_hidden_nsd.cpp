// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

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

	auto initHashesAndTagsFn = [&clientHash, &encryptionKey](int32_t currentPeriod, std::vector<Cryptography::HashResult>& clientHashes, std::vector<Cryptography::CipherKey>& encryptionKeys, std::vector<uint32_t>& clientIndices, Cryptography::IdentificationTagMap& tagMap) {
		clientHashes.push_back(clientHash.clone());
		encryptionKeys.push_back(encryptionKey.clone());
		clientIndices.push_back(0);
		tagMap.updateTagMap(clientHashes, 0, currentPeriod);
	};

	auto updateClientHashesFn = [](std::vector<Cryptography::HashResult>& /*clientHashes*/, std::vector<Cryptography::CipherKey>& /*encryptionKeys*/, std::vector<uint32_t>& /*clientIndices*/, size_t& /*outNumAddedClients*/, std::vector<size_t>& /*inOutClientsToRemove*/) {
	};

	std::atomic<int> numTagsConsumed = 0;
	const auto onNsdTagConsumedFn = [&numTagsConsumed](const Cryptography::IdentificationTagMap::TagPayload& /*tagPayload*/) {
		numTagsConsumed.fetch_add(1, std::memory_order::relaxed);
	};

	auto serverThread = std::thread([serverSocket, &initHashesAndTagsFn, &updateClientHashesFn, &onNsdTagConsumedFn] {
		constexpr std::string_view payload = "test data";
		constexpr const char* networkInterface = "0.0.0.0";
		constexpr uint16_t advertizedPort = 3456;
		HiddenNsdServer::listen(
			serverSocket,
			Network::AddressType::IpV4,
			networkInterface,
			nsdPort,
			advertizedPort,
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

	auto initHashesAndTagsFn = [&clientHash, &encryptionKey](int32_t currentPeriod, std::vector<Cryptography::HashResult>& clientHashes, std::vector<Cryptography::CipherKey>& encryptionKeys, std::vector<uint32_t>& clientIndices, Cryptography::IdentificationTagMap& tagMap) {
		clientHashes.push_back(clientHash.clone());
		encryptionKeys.push_back(encryptionKey.clone());
		clientIndices.push_back(0);
		tagMap.updateTagMap(clientHashes, 0, currentPeriod);
	};

	auto updateClientHashesFn = [&timeToRemove](std::vector<Cryptography::HashResult>& clientHashes, std::vector<Cryptography::CipherKey>& /*encryptionKeys*/, std::vector<uint32_t>& /*clientIndices*/, size_t& outNumAddedClients, std::vector<size_t>& inOutClientsToRemove) {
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
		constexpr uint16_t advertizedPort = 3456;
		HiddenNsdServer::listen(
			serverSocket,
			Network::AddressType::IpV4,
			networkInterface,
			nsdPort,
			advertizedPort,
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
