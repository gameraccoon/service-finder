// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "common_shared/cryptography/utils/random.h"
#include "common_shared/cryptography/utils/secret_derivation.h"

#include "client_shared/client_storage.h"

class ClientConfigStorageTest : public testing::Test
{
protected:
	static constexpr std::string_view TEST_DATA_PATH = "tests/test_client_config_storage";

	void SetUp() override
	{
		std::filesystem::remove_all(TEST_DATA_PATH);
		std::filesystem::create_directories(TEST_DATA_PATH);
	}

	void TearDown() override
	{
		std::filesystem::remove_all(TEST_DATA_PATH);
	}

	static ClientConfigStorage::ServerBinding makeBinding(std::string serverName, std::string secret)
	{
		ClientConfigStorage::ServerBinding binding;
		binding.serverName = std::move(serverName);
		binding.sharedSecret = std::move(secret);
		return binding;
	}
};

TEST_F(ClientConfigStorageTest, Storage_Created_NoErrors)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	EXPECT_TRUE(storage.has_value());
}

TEST_F(ClientConfigStorageTest, EmptyStorage_GetNonExistentConfirmedServer_ReturnsNone)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	ClientConfigStorage::ServerId id{};
	Cryptography::fillWithRandomBytes(id);
	EXPECT_FALSE(storage->hasConfirmedServerBinding(id));
	EXPECT_FALSE(storage->getConfirmedServerBinding(id).has_value());
}

TEST_F(ClientConfigStorageTest, Storage_AddConfirmedServerAndGetIt_ReturnsTheBinding)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	ClientConfigStorage::ServerId id{};
	Cryptography::fillWithRandomBytes(id);

	const ClientConfigStorage::ServerBinding binding = makeBinding("asdf", "secret-123");
	ASSERT_TRUE(storage->addConfirmedServerBinding(id, binding));

	EXPECT_TRUE(storage->hasConfirmedServerBinding(id));

	const std::optional<ClientConfigStorage::ServerBinding> result = storage->getConfirmedServerBinding(id);
	ASSERT_TRUE(result.has_value());
	EXPECT_EQ(result->serverIdx, uint8_t(0));
	EXPECT_EQ(result->serverName, "asdf");
	EXPECT_EQ(result->sharedSecret, "secret-123");
}

TEST_F(ClientConfigStorageTest, Storage_RemoveExistingConfirmedBindingAndGetIt_ReturnsNone)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	ClientConfigStorage::ServerId id{};
	Cryptography::fillWithRandomBytes(id);

	ASSERT_TRUE(storage->addConfirmedServerBinding(id, makeBinding("asdf", "s")));
	EXPECT_TRUE(storage->removeConfirmedServerBinding(id).has_value());

	EXPECT_FALSE(storage->hasConfirmedServerBinding(id));
	EXPECT_FALSE(storage->getConfirmedServerBinding(id).has_value());
	EXPECT_FALSE(storage->removeConfirmedServerBinding(id).has_value());
}

TEST_F(ClientConfigStorageTest, Storage_AddTwoServers_GetAllReturnsBothWithDifferentIndices)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	ClientConfigStorage::ServerId id1{};
	ClientConfigStorage::ServerId id2{};
	Cryptography::fillWithRandomBytes(id1);
	Cryptography::fillWithRandomBytes(id2);

	ASSERT_TRUE(storage->addConfirmedServerBinding(id1, makeBinding("server one", "s1")));
	ASSERT_TRUE(storage->addConfirmedServerBinding(id2, makeBinding("server two", "s2")));

	const std::vector<ClientConfigStorage::ConfirmedServerListItem> servers = storage->getAllConfirmedServers();
	ASSERT_EQ(servers.size(), size_t{ 2 });

	const auto findById = [&servers](const ClientConfigStorage::ServerId& id) {
		return std::find_if(servers.begin(), servers.end(), [&id](const auto& item) {
			return item.serverId == id;
		});
	};
	const auto server1 = findById(id1);
	const auto server2 = findById(id2);
	ASSERT_NE(server1, servers.end());
	ASSERT_NE(server2, servers.end());
	EXPECT_EQ(server1->serverName, "server one");
	EXPECT_EQ(server2->serverName, "server two");

	const auto b1 = storage->getConfirmedServerBinding(id1);
	const auto b2 = storage->getConfirmedServerBinding(id2);
	ASSERT_TRUE(b1.has_value());
	ASSERT_TRUE(b2.has_value());
	EXPECT_NE(b1->serverIdx, b2->serverIdx);
}

TEST_F(ClientConfigStorageTest, Storage_GetAllIdentificationHashes_DerivesCredentialsFromStoredSecret)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	ClientConfigStorage::ServerId id{};
	Cryptography::fillWithRandomBytes(id);
	const std::string secret = "derived-secret";
	ASSERT_TRUE(storage->addConfirmedServerBinding(id, makeBinding("server", secret)));

	const std::optional<ClientConfigStorage::ServerBinding> stored = storage->getConfirmedServerBinding(id);
	ASSERT_TRUE(stored.has_value());

	std::vector<ClientConfigStorage::ServerIdentificationHashData> hashes;
	storage->getAllIdentificationHashes(hashes);

	ASSERT_EQ(hashes.size(), size_t{ 1 });
	EXPECT_EQ(hashes[0].serverIdx, stored->serverIdx);

	const ServiceFinder::Secrets::NsdCredentials expected = ServiceFinder::Secrets::deriveNsdCredentials(secret);
	EXPECT_EQ(hashes[0].hash, expected.identificationHash);
	ASSERT_TRUE(hashes[0].encryptionKey.has_value());
	EXPECT_EQ(*hashes[0].encryptionKey, expected.encryptionKey);
}

TEST_F(ClientConfigStorageTest, Storage_GetConfirmedServersAsBitmask_ReflectsAddedAndRemovedServers)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	EXPECT_EQ(storage->getConfirmedServersAsBitmask(), uint64_t(0));

	ClientConfigStorage::ServerId id1{};
	ClientConfigStorage::ServerId id2{};
	Cryptography::fillWithRandomBytes(id1);
	Cryptography::fillWithRandomBytes(id2);
	ASSERT_TRUE(storage->addConfirmedServerBinding(id1, makeBinding("s1", "a")));
	ASSERT_TRUE(storage->addConfirmedServerBinding(id2, makeBinding("s2", "b")));

	const auto b1 = storage->getConfirmedServerBinding(id1);
	const auto b2 = storage->getConfirmedServerBinding(id2);
	ASSERT_TRUE(b1.has_value());
	ASSERT_TRUE(b2.has_value());
	const uint64_t both = (uint64_t(1) << b1->serverIdx) | (uint64_t(1) << b2->serverIdx);
	EXPECT_EQ(storage->getConfirmedServersAsBitmask(), both);

	EXPECT_TRUE(storage->removeConfirmedServerBinding(id1).has_value());
	EXPECT_EQ(storage->getConfirmedServersAsBitmask(), uint64_t(1) << b2->serverIdx);
}

class ClientSentFilesStorageTest : public testing::Test
{
protected:
	static constexpr std::string_view TEST_DATA_PATH = "tests/test_client_sent_files_storage";

	void SetUp() override
	{
		std::filesystem::remove_all(TEST_DATA_PATH);
		std::filesystem::create_directories(TEST_DATA_PATH);
	}

	void TearDown() override
	{
		std::filesystem::remove_all(TEST_DATA_PATH);
	}
};

TEST_F(ClientSentFilesStorageTest, Storage_ConsumeNextIdentificationKeyIndicesInPeriod_AllocatesSequentialRanges)
{
	std::optional<ClientSentFilesStorage> storage = ClientSentFilesStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	const auto first = storage->consumeNextIdentificationKeyIndicesInPeriod(3, 100, 5);
	const auto second = storage->consumeNextIdentificationKeyIndicesInPeriod(3, 100, 2);
	ASSERT_TRUE(first.has_value());
	ASSERT_TRUE(second.has_value());
	EXPECT_EQ(*first, uint32_t{ 0 });
	EXPECT_EQ(*second, uint32_t{ 5 });
}

TEST_F(ClientSentFilesStorageTest, Storage_ConsumeNextIdentificationKeyIndicesInPeriod_ShiftsOnPeriodChange)
{
	std::optional<ClientSentFilesStorage> storage = ClientSentFilesStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	ASSERT_TRUE(storage->consumeNextIdentificationKeyIndicesInPeriod(1, 100, 4).has_value()); // consumes 0-3
	// move forward by 1 period: previous=current becomes 4, current=next becomes 0
	const auto afterShift = storage->consumeNextIdentificationKeyIndicesInPeriod(1, 101, 2);
	ASSERT_TRUE(afterShift.has_value());
	EXPECT_EQ(*afterShift, uint32_t{ 0 });
}
