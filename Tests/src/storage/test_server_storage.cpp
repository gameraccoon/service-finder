// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "common_shared/cryptography/utils/secret_derivation.h"

#include "server_shared/server_storage.h"

class ServerStorageTest : public testing::Test
{
protected:
	static constexpr std::string_view TEST_DATA_PATH = "tests/test_server_storage";

	void SetUp() override
	{
		std::filesystem::remove_all(TEST_DATA_PATH);
		std::filesystem::create_directories(TEST_DATA_PATH);
	}

	void TearDown() override
	{
		std::filesystem::remove_all(TEST_DATA_PATH);
	}

	static std::optional<std::array<uint32_t, 3>> tagIndexes(uint32_t previous, uint32_t current, uint32_t next)
	{
		return std::optional<std::array<uint32_t, 3>>{ { previous, current, next } };
	}

	static ServerConfigStorage::ClientBinding makeBinding(std::string clientName, const std::string& secret)
	{
		const ServiceFinder::Secrets::NsdCredentials credentials = ServiceFinder::Secrets::deriveNsdCredentials(secret);
		ServerConfigStorage::ClientBinding binding;
		binding.clientName = std::move(clientName);
		binding.identificationHash = credentials.identificationHash.clone();
		binding.encryptionKey = credentials.encryptionKey.clone();
		return binding;
	}
};

TEST_F(ServerStorageTest, Storage_Created_NoErrors)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	EXPECT_TRUE(configStorage.has_value());
}

TEST_F(ServerStorageTest, EmptyStorage_GetNonExistentConfirmedClient_ReturnsNone)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	EXPECT_FALSE(configStorage->hasConfirmedClientBinding(42));
	EXPECT_FALSE(configStorage->getConfirmedClientBinding(42).has_value());
}

TEST_F(ServerStorageTest, Storage_AddConfirmedClientAndGetIt_ReturnsTheBinding)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const auto idx = configStorage->addConfirmedClientBinding(makeBinding("asdf", "super-secret"));
	ASSERT_TRUE(idx.has_value());

	EXPECT_TRUE(configStorage->hasConfirmedClientBinding(*idx));

	const std::optional<ServerConfigStorage::ClientBinding> result = configStorage->getConfirmedClientBinding(*idx);
	ASSERT_TRUE(result.has_value());
	EXPECT_EQ(result->clientName, "asdf");
	const ServiceFinder::Secrets::NsdCredentials expected = ServiceFinder::Secrets::deriveNsdCredentials("super-secret");
	EXPECT_EQ(result->identificationHash, expected.identificationHash);
	EXPECT_EQ(result->encryptionKey, expected.encryptionKey);
}

TEST_F(ServerStorageTest, Storage_AddConfirmedClientWithNameConflict_ReturnsClientWithUniqueName)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	for (size_t i = 0; i < 5; ++i)
	{
		configStorage->addConfirmedClientBinding(makeBinding("asdf", "s"));
	}

	const auto idx = configStorage->addConfirmedClientBinding(makeBinding("asdf", "final"));
	ASSERT_TRUE(idx.has_value());

	const std::optional<ServerConfigStorage::ClientBinding> result = configStorage->getConfirmedClientBinding(*idx);
	ASSERT_TRUE(result.has_value());
	EXPECT_EQ(result->clientName, "asdf_5");
	const ServiceFinder::Secrets::NsdCredentials expected = ServiceFinder::Secrets::deriveNsdCredentials("final");
	EXPECT_EQ(result->identificationHash, expected.identificationHash);
	EXPECT_EQ(result->encryptionKey, expected.encryptionKey);
}

TEST_F(ServerStorageTest, Storage_AddConfirmedClientWithComplexNameConflict_ReturnsClientWithUniqueName)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	configStorage->addConfirmedClientBinding(makeBinding("asdf", "s"));
	configStorage->addConfirmedClientBinding(makeBinding("asdf_1", "s"));
	configStorage->addConfirmedClientBinding(makeBinding("asdf_1000", "s"));
	configStorage->addConfirmedClientBinding(makeBinding("asdf2", "s"));
	configStorage->addConfirmedClientBinding(makeBinding("asdf_3", "s"));

	const auto idx = configStorage->addConfirmedClientBinding(makeBinding("asdf", "s"));
	ASSERT_TRUE(idx.has_value());

	const std::optional<ServerConfigStorage::ClientBinding> result = configStorage->getConfirmedClientBinding(*idx);
	ASSERT_TRUE(result.has_value());
	EXPECT_EQ(result->clientName, "asdf_2");
}

TEST_F(ServerStorageTest, Storage_RemoveExistingConfirmedBindingAndGetIt_ReturnsNone)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const auto idx = configStorage->addConfirmedClientBinding(makeBinding("asdf", "s"));
	ASSERT_TRUE(idx.has_value());

	EXPECT_TRUE(configStorage->removeConfirmedClientBinding(*idx));
	EXPECT_FALSE(configStorage->hasConfirmedClientBinding(*idx));
	EXPECT_FALSE(configStorage->getConfirmedClientBinding(*idx).has_value());
	EXPECT_FALSE(configStorage->removeConfirmedClientBinding(*idx));
}

TEST_F(ServerStorageTest, Storage_GetAllConfirmedClients_ReturnsAll)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const auto idx1 = configStorage->addConfirmedClientBinding(makeBinding("one", "s1"));
	const auto idx2 = configStorage->addConfirmedClientBinding(makeBinding("two", "s2"));
	ASSERT_TRUE(idx1.has_value());
	ASSERT_TRUE(idx2.has_value());

	const std::vector<ServerConfigStorage::ConfirmedClientListItem> clients = configStorage->getAllConfirmedClients();
	ASSERT_EQ(clients.size(), size_t{ 2 });

	const auto findByIdx = [&clients](const ServerConfigStorage::ConnectionIdx idx) {
		return std::find_if(clients.begin(), clients.end(), [idx](const auto& item) {
			return item.connectionIdx == idx;
		});
	};

	const auto c1 = findByIdx(*idx1);
	const auto c2 = findByIdx(*idx2);
	ASSERT_NE(c1, clients.end());
	ASSERT_NE(c2, clients.end());
	EXPECT_EQ(c1->clientName, "one");
	EXPECT_EQ(c2->clientName, "two");
}

TEST_F(ServerStorageTest, Storage_UpdateNsdIdentificationHashes_ReportsNewAndRemovedClients)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const std::string secret1 = "secret-one";
	const std::string secret2 = "secret-two";
	const auto idx1 = configStorage->addConfirmedClientBinding(makeBinding("one", secret1));
	ASSERT_TRUE(idx1.has_value());

	std::vector<Cryptography::HashResult> hashes;
	std::vector<Cryptography::CipherKey> encryptionKeys;
	std::vector<ServerConfigStorage::ConnectionIdx> ids;
	std::vector<size_t> toRemove;
	size_t numAdded = 0;

	configStorage->updateNsdIdentificationHashes(hashes, encryptionKeys, ids, numAdded, toRemove);
	EXPECT_EQ(numAdded, size_t{ 1 });
	ASSERT_EQ(hashes.size(), size_t{ 1 });
	ASSERT_EQ(encryptionKeys.size(), size_t{ 1 });
	ASSERT_EQ(ids.size(), size_t{ 1 });
	EXPECT_EQ(ids[0], *idx1);
	EXPECT_TRUE(toRemove.empty());

	const ServiceFinder::Secrets::NsdCredentials expected1 = ServiceFinder::Secrets::deriveNsdCredentials(secret1);
	EXPECT_EQ(hashes[0], expected1.identificationHash);
	EXPECT_EQ(encryptionKeys[0], expected1.encryptionKey);

	const auto idx2 = configStorage->addConfirmedClientBinding(makeBinding("two", secret2));
	ASSERT_TRUE(idx2.has_value());

	configStorage->updateNsdIdentificationHashes(hashes, encryptionKeys, ids, numAdded, toRemove);
	EXPECT_EQ(numAdded, size_t{ 1 });
	ASSERT_EQ(hashes.size(), size_t{ 2 });
	EXPECT_EQ(ids[1], *idx2);
	EXPECT_TRUE(toRemove.empty());

	const ServiceFinder::Secrets::NsdCredentials expected2 = ServiceFinder::Secrets::deriveNsdCredentials(secret2);
	EXPECT_EQ(hashes[1], expected2.identificationHash);
	EXPECT_EQ(encryptionKeys[1], expected2.encryptionKey);

	ASSERT_TRUE(configStorage->removeConfirmedClientBinding(*idx1));

	configStorage->updateNsdIdentificationHashes(hashes, encryptionKeys, ids, numAdded, toRemove);
	EXPECT_EQ(numAdded, size_t{ 0 });
	ASSERT_EQ(toRemove.size(), size_t{ 1 });
	EXPECT_EQ(toRemove[0], size_t{ 0 });
}

TEST_F(ServerStorageTest, Storage_GetFirstIdentificationKeyIndexesInPeriods_ReturnsZeroesForNewRecord)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	EXPECT_EQ(configStorage->getFirstIdentificationKeyIndexesInPeriods(7, 100), tagIndexes(0, 0, 0));
}

TEST_F(ServerStorageTest, Storage_GetFirstIdentificationKeyIndexesInPeriods_ShiftsPeriodsForward)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	ASSERT_EQ(configStorage->getFirstIdentificationKeyIndexesInPeriods(7, 100), tagIndexes(0, 0, 0));
	configStorage->consumeIdentificationKeyIndexesInPeriod(7, 99, 2);
	configStorage->consumeIdentificationKeyIndexesInPeriod(7, 100, 5);
	configStorage->consumeIdentificationKeyIndexesInPeriod(7, 101, 9);

	// move forward by 1: [prev,cur,next] becomes [cur,next,0]
	EXPECT_EQ(configStorage->getFirstIdentificationKeyIndexesInPeriods(7, 101), tagIndexes(6, 10, 0));
}

TEST_F(ServerStorageTest, Storage_GetFirstIdentificationKeyIndexesInPeriods_ShiftsPeriodsBackward)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	ASSERT_EQ(configStorage->getFirstIdentificationKeyIndexesInPeriods(7, 100), tagIndexes(0, 0, 0));
	configStorage->consumeIdentificationKeyIndexesInPeriod(7, 99, 2);
	configStorage->consumeIdentificationKeyIndexesInPeriod(7, 100, 5);
	configStorage->consumeIdentificationKeyIndexesInPeriod(7, 101, 9);

	// move backward by 1: [0,prev,cur]
	EXPECT_EQ(configStorage->getFirstIdentificationKeyIndexesInPeriods(7, 99), tagIndexes(0, 3, 6));
}

TEST_F(ServerStorageTest, Storage_ConsumeIdentificationKeyIndexesInPeriod_DoesNotRegress)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	ASSERT_EQ(configStorage->getFirstIdentificationKeyIndexesInPeriods(1, 50), tagIndexes(0, 0, 0));
	configStorage->consumeIdentificationKeyIndexesInPeriod(1, 50, 10);
	configStorage->consumeIdentificationKeyIndexesInPeriod(1, 50, 4); // should not regress

	const auto indices = configStorage->getFirstIdentificationKeyIndexesInPeriods(1, 50);
	ASSERT_TRUE(indices.has_value());
	EXPECT_EQ((*indices)[1], uint32_t{ 11 });
}
