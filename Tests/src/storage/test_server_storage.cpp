// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "common_shared/cryptography/utils/secret_derivation.h"
#include "common_shared/serialization/number_serialization.h"
#include "common_shared/storage/lmdb_environment.h"
#include "common_shared/storage/lmdb_helpers.h"

#include "server_shared/server_storage.h"
#include "server_shared/server_storage_versioning.h"

class ServerStorageTest : public testing::Test
{
protected:
	static constexpr std::string_view TEST_DATA_PATH = "tests/test_server_storage";
	static constexpr std::zstring_view CLIENT_BINDING_VERSION_DB_NAME = "clientBindingVersion";
	static constexpr std::array<std::byte, 1> CLIENT_BINDING_VERSION_KEY = { std::byte(0x00) };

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

	static ServerConfigStorage::ClientBinding makeBinding(std::string clientName, const std::string& secret, uint16_t advertisedPort = 0)
	{
		const ServiceFinder::Secrets::NsdCredentials credentials = ServiceFinder::Secrets::deriveNsdCredentials(secret);
		ServerConfigStorage::ClientBinding binding;
		binding.clientName = std::move(clientName);
		binding.identificationHash = credentials.identificationHash.clone();
		binding.encryptionKey = credentials.encryptionKey.clone();
		binding.advertisedPort = advertisedPort;
		return binding;
	}

	static std::optional<uint32_t> readClientBindingVersion()
	{
		const std::filesystem::path dbPath = std::filesystem::path(TEST_DATA_PATH) / "server_config_storage";
		Lmdb::Result<Lmdb::ReadOnlyEnvironment> envResult = Lmdb::ReadOnlyEnvironment::open(dbPath, 5, 0);
		if (envResult.isError()) [[unlikely]]
		{
			ADD_FAILURE() << "Could not open the read-only environment to read the client binding version";
			return std::nullopt;
		}

		Lmdb::ReadOnlyEnvironment environment = envResult.consumeResult();

		Lmdb::Result<Lmdb::ReadOnlySingleDbWrapper> wrapper = Lmdb::openReadOnlySingleDbTransaction(environment, CLIENT_BINDING_VERSION_DB_NAME);
		if (wrapper.isError()) [[unlikely]]
		{
			// the version DB is created lazily, so it does not exist until the first binding change
			return std::nullopt;
		}

		std::array<std::byte, sizeof(uint32_t)> value;
		size_t readBytes = 0;
		const Lmdb::ReturnCode returnCode = wrapper->database.get(CLIENT_BINDING_VERSION_KEY, value, readBytes);
		if (returnCode == Lmdb::ReturnCode::NotFound)
		{
			return std::nullopt;
		}
		if (returnCode != Lmdb::ReturnCode::Success) [[unlikely]]
		{
			ADD_FAILURE() << "Could not read the client binding version";
			return std::nullopt;
		}
		if (readBytes != value.size()) [[unlikely]]
		{
			ADD_FAILURE() << "Unexpected client binding version value size: " << readBytes;
			return std::nullopt;
		}
		return Serialization::readUint32(value);
	}

	// drops the client binding version DB, to simulate a storage upgraded from a pre-version build
	static void dropClientBindingVersionDb()
	{
		const std::filesystem::path dbPath = std::filesystem::path(TEST_DATA_PATH) / "server_config_storage";
		Lmdb::Result<Lmdb::ReadWriteEnvironment> envResult = Lmdb::ReadWriteEnvironment::open(dbPath, 5, ServerStorageVersioning::createServerConfigStorageUpdater());
		if (envResult.isError()) [[unlikely]]
		{
			ADD_FAILURE() << "Could not open the environment to drop the client binding version database";
			return;
		}

		Lmdb::ReadWriteEnvironment environment = envResult.consumeResult();

		Lmdb::Result<Lmdb::ReadWriteSingleDbWrapper> wrapper = Lmdb::openReadWriteSingleDbTransaction(environment, CLIENT_BINDING_VERSION_DB_NAME);
		if (wrapper.isError()) [[unlikely]]
		{
			ADD_FAILURE() << "Could not open the client binding version database";
			return;
		}

		if (wrapper->database.dropDatabase() != Lmdb::ReturnCode::Success) [[unlikely]]
		{
			ADD_FAILURE() << "Could not drop the client binding version database";
		}
		if (wrapper->commitTransactionNoCursors() != Lmdb::ReturnCode::Success) [[unlikely]]
		{
			ADD_FAILURE() << "Could not commit the transaction dropping the client binding version database";
		}
	}

	static void setClientBindingVersion(uint32_t value)
	{
		const std::filesystem::path dbPath = std::filesystem::path(TEST_DATA_PATH) / "server_config_storage";
		Lmdb::Result<Lmdb::ReadWriteEnvironment> envResult = Lmdb::ReadWriteEnvironment::open(dbPath, 5, ServerStorageVersioning::createServerConfigStorageUpdater());
		if (envResult.isError()) [[unlikely]]
		{
			ADD_FAILURE() << "Could not open the environment to set the client binding version";
			return;
		}

		Lmdb::ReadWriteEnvironment environment = envResult.consumeResult();

		Lmdb::Result<Lmdb::ReadWriteSingleDbWrapper> wrapper = Lmdb::openReadWriteSingleDbTransaction(environment, CLIENT_BINDING_VERSION_DB_NAME);
		if (wrapper.isError()) [[unlikely]]
		{
			ADD_FAILURE() << "Could not open the client binding version database";
			return;
		}

		std::array<std::byte, sizeof(uint32_t)> versionValue;
		Serialization::writeUint32(versionValue, value);
		if (wrapper->database.put(CLIENT_BINDING_VERSION_KEY, versionValue) != Lmdb::ReturnCode::Success) [[unlikely]]
		{
			ADD_FAILURE() << "Could not write the client binding version";
			return;
		}
		if (wrapper->commitTransactionNoCursors() != Lmdb::ReturnCode::Success) [[unlikely]]
		{
			ADD_FAILURE() << "Could not commit the transaction with the new client binding version";
		}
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

TEST_F(ServerStorageTest, Storage_AddConfirmedClientWithAdvertisedPort_RoundTripsThePort)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const auto idx = configStorage->addConfirmedClientBinding(makeBinding("asdf", "super-secret", 3456));
	ASSERT_TRUE(idx.has_value());

	const std::optional<ServerConfigStorage::ClientBinding> result = configStorage->getConfirmedClientBinding(*idx);
	ASSERT_TRUE(result.has_value());
	EXPECT_EQ(result->advertisedPort, uint16_t{ 3456 });
}

TEST_F(ServerStorageTest, Storage_AddConfirmedClientWithMaxAdvertisedPort_RoundTripsThePort)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const auto idx = configStorage->addConfirmedClientBinding(makeBinding("asdf", "super-secret", 0xFFFF));
	ASSERT_TRUE(idx.has_value());

	const std::optional<ServerConfigStorage::ClientBinding> result = configStorage->getConfirmedClientBinding(*idx);
	ASSERT_TRUE(result.has_value());
	EXPECT_EQ(result->advertisedPort, uint16_t{ 0xFFFF });
}

TEST_F(ServerStorageTest, Storage_AddConfirmedClientWithDefaultAdvertisedPort_ReadsBackZero)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const auto idx = configStorage->addConfirmedClientBinding(makeBinding("asdf", "super-secret"));
	ASSERT_TRUE(idx.has_value());

	const std::optional<ServerConfigStorage::ClientBinding> result = configStorage->getConfirmedClientBinding(*idx);
	ASSERT_TRUE(result.has_value());
	EXPECT_EQ(result->advertisedPort, uint16_t{ 0 });
}

TEST_F(ServerStorageTest, Storage_SetConfirmedClientAdvertisedPort_ReturnsTheNewPort)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const auto idx = configStorage->addConfirmedClientBinding(makeBinding("asdf", "super-secret", 3456));
	ASSERT_TRUE(idx.has_value());

	EXPECT_TRUE(configStorage->setConfirmedClientAdvertisedPort(*idx, 4321));

	const std::optional<ServerConfigStorage::ClientBinding> result = configStorage->getConfirmedClientBinding(*idx);
	ASSERT_TRUE(result.has_value());
	EXPECT_EQ(result->advertisedPort, uint16_t{ 4321 });
}

TEST_F(ServerStorageTest, DatabaseWithBindingWithSetAdvertisedPort_ReopenStorage_PortPersists)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const auto idx = configStorage->addConfirmedClientBinding(makeBinding("asdf", "super-secret", 3456));
	ASSERT_TRUE(idx.has_value());

	EXPECT_TRUE(configStorage->setConfirmedClientAdvertisedPort(*idx, 4321));

	configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const std::optional<ServerConfigStorage::ClientBinding> result = configStorage->getConfirmedClientBinding(*idx);
	ASSERT_TRUE(result.has_value());
	EXPECT_EQ(result->advertisedPort, uint16_t{ 4321 });
}

TEST_F(ServerStorageTest, DatabaseWithBinding_SetAdvertisedPort_ClientBindingVersionIncrementsByOne)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const auto idx = configStorage->addConfirmedClientBinding(makeBinding("asdf", "super-secret"));
	ASSERT_TRUE(idx.has_value());

	const auto versionBefore = readClientBindingVersion();
	ASSERT_TRUE(versionBefore.has_value());
	EXPECT_EQ(*versionBefore, uint32_t{ 1 });

	EXPECT_TRUE(configStorage->setConfirmedClientAdvertisedPort(*idx, 4321));

	const auto versionAfter = readClientBindingVersion();
	ASSERT_TRUE(versionAfter.has_value());
	EXPECT_EQ(*versionAfter, uint32_t{ 2 });
}

TEST_F(ServerStorageTest, DatabaseWithBinding_SetAdvertisedPortToZero_RoundTripsZero)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const auto idx = configStorage->addConfirmedClientBinding(makeBinding("asdf", "super-secret", 3456));
	ASSERT_TRUE(idx.has_value());

	EXPECT_TRUE(configStorage->setConfirmedClientAdvertisedPort(*idx, 0));

	const std::optional<ServerConfigStorage::ClientBinding> result = configStorage->getConfirmedClientBinding(*idx);
	ASSERT_TRUE(result.has_value());
	EXPECT_EQ(result->advertisedPort, uint16_t{ 0 });
}

TEST_F(ServerStorageTest, DatabaseWithBindingWithAdvertisedPort_ReopenStorage_PortPersists)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const auto idx = configStorage->addConfirmedClientBinding(makeBinding("one", "s1", 3456));
	ASSERT_TRUE(idx.has_value());
	configStorage->addConfirmedClientBinding(makeBinding("two", "s2", 0xFFFF));
	ASSERT_TRUE(idx.has_value());

	configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const std::optional<ServerConfigStorage::ClientBinding> result1 = configStorage->getConfirmedClientBinding(*idx);
	ASSERT_TRUE(result1.has_value());
	EXPECT_EQ(result1->advertisedPort, uint16_t{ 3456 });

	const std::optional<ServerConfigStorage::ClientBinding> result2 = configStorage->getConfirmedClientBinding(1);
	ASSERT_TRUE(result2.has_value());
	EXPECT_EQ(result2->advertisedPort, uint16_t{ 0xFFFF });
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

	const auto idx1 = configStorage->addConfirmedClientBinding(makeBinding("one", "s1", 3456));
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
	EXPECT_EQ(c1->advertisedPort, uint16_t{ 3456 });
	EXPECT_EQ(c2->advertisedPort, uint16_t{ 0 });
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
	std::vector<uint16_t> ports;
	std::vector<ServerConfigStorage::ConnectionIdx> ids;
	std::vector<size_t> toRemove;
	size_t numAdded = 0;
	std::optional<uint32_t> readVersion;

	configStorage->updateNsdIdentificationHashes(hashes, encryptionKeys, ports, ids, numAdded, toRemove, std::nullopt, readVersion);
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

	configStorage->updateNsdIdentificationHashes(hashes, encryptionKeys, ports, ids, numAdded, toRemove, std::nullopt, readVersion);
	EXPECT_EQ(numAdded, size_t{ 1 });
	ASSERT_EQ(hashes.size(), size_t{ 2 });
	EXPECT_EQ(ids[1], *idx2);
	EXPECT_TRUE(toRemove.empty());

	const ServiceFinder::Secrets::NsdCredentials expected2 = ServiceFinder::Secrets::deriveNsdCredentials(secret2);
	EXPECT_EQ(hashes[1], expected2.identificationHash);
	EXPECT_EQ(encryptionKeys[1], expected2.encryptionKey);

	ASSERT_TRUE(configStorage->removeConfirmedClientBinding(*idx1));

	configStorage->updateNsdIdentificationHashes(hashes, encryptionKeys, ports, ids, numAdded, toRemove, std::nullopt, readVersion);
	EXPECT_EQ(numAdded, size_t{ 0 });
	ASSERT_EQ(toRemove.size(), size_t{ 1 });
	EXPECT_EQ(toRemove[0], size_t{ 0 });
}

TEST_F(ServerStorageTest, Storage_UpdateNsdIdentificationHashes_CollectsAdvertisedPortsAlongsideHashesAndKeys)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const auto idx1 = configStorage->addConfirmedClientBinding(makeBinding("one", "s1", 3456));
	ASSERT_TRUE(idx1.has_value());
	const auto idx2 = configStorage->addConfirmedClientBinding(makeBinding("two", "s2", 0xFFFF));
	ASSERT_TRUE(idx2.has_value());
	const auto idx3 = configStorage->addConfirmedClientBinding(makeBinding("three", "s3"));
	ASSERT_TRUE(idx3.has_value());

	std::vector<Cryptography::HashResult> hashes;
	std::vector<Cryptography::CipherKey> encryptionKeys;
	std::vector<uint16_t> ports;
	std::vector<ServerConfigStorage::ConnectionIdx> ids;
	std::vector<size_t> toRemove;
	size_t numAdded = 0;
	std::optional<uint32_t> readVersion;

	configStorage->updateNsdIdentificationHashes(hashes, encryptionKeys, ports, ids, numAdded, toRemove, std::nullopt, readVersion);
	EXPECT_EQ(numAdded, size_t{ 3 });
	ASSERT_EQ(hashes.size(), size_t{ 3 });
	ASSERT_EQ(encryptionKeys.size(), size_t{ 3 });
	ASSERT_EQ(ports.size(), size_t{ 3 });
	ASSERT_EQ(ids.size(), size_t{ 3 });
	EXPECT_EQ(ids[0], *idx1);
	EXPECT_EQ(ids[1], *idx2);
	EXPECT_EQ(ids[2], *idx3);
	EXPECT_EQ(ports[0], uint16_t{ 3456 });
	EXPECT_EQ(ports[1], uint16_t{ 0xFFFF });
	EXPECT_EQ(ports[2], uint16_t{ 0 });
	EXPECT_TRUE(toRemove.empty());

	// the ports must survive a rescan cycle and a newly added client's port must be appended
	const auto idx4 = configStorage->addConfirmedClientBinding(makeBinding("four", "s4", 1234));
	ASSERT_TRUE(idx4.has_value());

	configStorage->updateNsdIdentificationHashes(hashes, encryptionKeys, ports, ids, numAdded, toRemove, std::nullopt, readVersion);
	EXPECT_EQ(numAdded, size_t{ 1 });
	ASSERT_EQ(hashes.size(), size_t{ 4 });
	ASSERT_EQ(encryptionKeys.size(), size_t{ 4 });
	ASSERT_EQ(ports.size(), size_t{ 4 });
	ASSERT_EQ(ids.size(), size_t{ 4 });
	EXPECT_EQ(ids[3], *idx4);
	EXPECT_EQ(ports[0], uint16_t{ 3456 });
	EXPECT_EQ(ports[1], uint16_t{ 0xFFFF });
	EXPECT_EQ(ports[2], uint16_t{ 0 });
	EXPECT_EQ(ports[3], uint16_t{ 1234 });
	EXPECT_TRUE(toRemove.empty());
}

TEST_F(ServerStorageTest, DatabaseWithMatchingVersion_CallUpdateNsdIdentificationHashes_SkipsScan)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const auto idx1 = configStorage->addConfirmedClientBinding(makeBinding("one", "s1"));
	ASSERT_TRUE(idx1.has_value());

	std::vector<Cryptography::HashResult> hashes;
	std::vector<Cryptography::CipherKey> encryptionKeys;
	std::vector<uint16_t> ports;
	std::vector<ServerConfigStorage::ConnectionIdx> ids;
	std::vector<size_t> toRemove;
	size_t numAdded = 0;
	std::optional<uint32_t> readVersion;

	configStorage->updateNsdIdentificationHashes(hashes, encryptionKeys, ports, ids, numAdded, toRemove, std::nullopt, readVersion);
	EXPECT_EQ(numAdded, size_t{ 1 });
	ASSERT_TRUE(readVersion.has_value());

	// no binding changes since the first scan, so the second call must skip it entirely
	const std::optional<uint32_t> lastKnownVersion = readVersion;
	numAdded = 0;
	toRemove.clear();

	configStorage->updateNsdIdentificationHashes(hashes, encryptionKeys, ports, ids, numAdded, toRemove, lastKnownVersion, readVersion);
	EXPECT_EQ(numAdded, size_t{ 0 });
	EXPECT_TRUE(toRemove.empty());
	ASSERT_EQ(hashes.size(), size_t{ 1 });
	EXPECT_EQ(ids[0], *idx1);
	EXPECT_EQ(readVersion, lastKnownVersion);
}

TEST_F(ServerStorageTest, DatabaseWithStaleVersion_CallUpdateNsdIdentificationHashes_ScansAndBumpsReadVersion)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const auto idx1 = configStorage->addConfirmedClientBinding(makeBinding("one", "s1"));
	ASSERT_TRUE(idx1.has_value());

	std::vector<Cryptography::HashResult> hashes;
	std::vector<Cryptography::CipherKey> encryptionKeys;
	std::vector<uint16_t> ports;
	std::vector<ServerConfigStorage::ConnectionIdx> ids;
	std::vector<size_t> toRemove;
	size_t numAdded = 0;
	std::optional<uint32_t> readVersion;

	configStorage->updateNsdIdentificationHashes(hashes, encryptionKeys, ports, ids, numAdded, toRemove, std::nullopt, readVersion);
	EXPECT_EQ(numAdded, size_t{ 1 });
	ASSERT_TRUE(readVersion.has_value());
	const std::optional<uint32_t> staleVersion = readVersion;

	const auto idx2 = configStorage->addConfirmedClientBinding(makeBinding("two", "s2"));
	ASSERT_TRUE(idx2.has_value());

	// the version bumped on the add, so the stale lastKnownVersion must not skip the scan
	numAdded = 0;
	configStorage->updateNsdIdentificationHashes(hashes, encryptionKeys, ports, ids, numAdded, toRemove, staleVersion, readVersion);
	EXPECT_EQ(numAdded, size_t{ 1 });
	ASSERT_EQ(hashes.size(), size_t{ 2 });
	EXPECT_EQ(ids[1], *idx2);
	EXPECT_TRUE(toRemove.empty());
	ASSERT_TRUE(readVersion.has_value());
	EXPECT_NE(readVersion, staleVersion);
}

TEST_F(ServerStorageTest, DatabaseWithoutVersionDb_CallUpdateNsdIdentificationHashes_ForceScans)
{
	// the version DB is created lazily on the first binding change, so drop it to simulate a
	// storage upgraded from a pre-version build, where the version DB is absent
	{
		std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
		ASSERT_TRUE(configStorage.has_value());

		const auto idx = configStorage->addConfirmedClientBinding(makeBinding("one", "s1"));
		ASSERT_TRUE(idx.has_value());

		dropClientBindingVersionDb();
	}
	EXPECT_FALSE(readClientBindingVersion().has_value());

	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	std::vector<Cryptography::HashResult> hashes;
	std::vector<Cryptography::CipherKey> encryptionKeys;
	std::vector<uint16_t> ports;
	std::vector<ServerConfigStorage::ConnectionIdx> ids;
	std::vector<size_t> toRemove;
	size_t numAdded = 0;
	std::optional<uint32_t> readVersion;

	// lastKnownVersion = nullopt must force the scan even though the version DB is absent
	configStorage->updateNsdIdentificationHashes(hashes, encryptionKeys, ports, ids, numAdded, toRemove, std::nullopt, readVersion);
	EXPECT_EQ(numAdded, size_t{ 1 });
	ASSERT_EQ(hashes.size(), size_t{ 1 });
	EXPECT_EQ(ids[0], uint32_t{ 0 });
	EXPECT_TRUE(toRemove.empty());
	EXPECT_FALSE(readVersion.has_value());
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

TEST_F(ServerStorageTest, FreshStorage_ReadClientBindingVersion_DoesNotExistUntilFirstChange)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	// the version DB is created lazily, so it does not exist on a fresh storage
	EXPECT_FALSE(readClientBindingVersion().has_value());

	const auto idx = configStorage->addConfirmedClientBinding(makeBinding("asdf", "s"));
	ASSERT_TRUE(idx.has_value());

	const auto version = readClientBindingVersion();
	ASSERT_TRUE(version.has_value());
	EXPECT_EQ(*version, uint32_t{ 1 });

	ASSERT_TRUE(configStorage->removeConfirmedClientBinding(*idx));

	const auto versionAfterRemove = readClientBindingVersion();
	ASSERT_TRUE(versionAfterRemove.has_value());
	EXPECT_EQ(*versionAfterRemove, uint32_t{ 2 });
}

TEST_F(ServerStorageTest, DatabaseWithBinding_FailedRemove_ClientBindingVersionDoesNotIncrement)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const auto idx = configStorage->addConfirmedClientBinding(makeBinding("asdf", "s"));
	ASSERT_TRUE(idx.has_value());

	const auto versionBefore = readClientBindingVersion();
	ASSERT_TRUE(versionBefore.has_value());
	EXPECT_EQ(*versionBefore, uint32_t{ 1 });

	// removing a nonexistent index should not increment the version
	EXPECT_FALSE(configStorage->removeConfirmedClientBinding(42));

	const auto versionAfterFailedRemove = readClientBindingVersion();
	ASSERT_TRUE(versionAfterFailedRemove.has_value());
	EXPECT_EQ(*versionAfterFailedRemove, uint32_t{ 1 });
}

TEST_F(ServerStorageTest, DatabaseWithBinding_FailedSetAdvertisedPort_ClientBindingVersionDoesNotIncrement)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const auto idx = configStorage->addConfirmedClientBinding(makeBinding("asdf", "s"));
	ASSERT_TRUE(idx.has_value());

	const auto versionBefore = readClientBindingVersion();
	ASSERT_TRUE(versionBefore.has_value());
	EXPECT_EQ(*versionBefore, uint32_t{ 1 });

	// setting the port on a nonexistent index should not increment the version
	EXPECT_FALSE(configStorage->setConfirmedClientAdvertisedPort(42, 4321));

	const auto versionAfterFailedSet = readClientBindingVersion();
	ASSERT_TRUE(versionAfterFailedSet.has_value());
	EXPECT_EQ(*versionAfterFailedSet, uint32_t{ 1 });
}

TEST_F(ServerStorageTest, DatabaseWithMaxVersion_AddConfirmedClientBinding_WrapsAroundOnOverflow)
{
	// create the storage first, so the environment exists before we seed the version DB
	{
		std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
		ASSERT_TRUE(configStorage.has_value());
	}

	setClientBindingVersion(0xFFFFFFFF);

	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const auto idx = configStorage->addConfirmedClientBinding(makeBinding("asdf", "s"));
	ASSERT_TRUE(idx.has_value());

	const auto version = readClientBindingVersion();
	ASSERT_TRUE(version.has_value());
	EXPECT_EQ(*version, uint32_t{ 0 });
}

TEST_F(ServerStorageTest, DatabaseWithBindings_ReopenStorage_ClientBindingVersionPersists)
{
	std::optional<ServerConfigStorage> configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const auto idx = configStorage->addConfirmedClientBinding(makeBinding("one", "s1"));
	ASSERT_TRUE(idx.has_value());
	configStorage->addConfirmedClientBinding(makeBinding("two", "s2"));
	ASSERT_TRUE(configStorage->removeConfirmedClientBinding(*idx));

	const auto versionBefore = readClientBindingVersion();
	ASSERT_TRUE(versionBefore.has_value());
	EXPECT_EQ(*versionBefore, uint32_t{ 3 });

	configStorage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(configStorage.has_value());

	const auto versionAfter = readClientBindingVersion();
	ASSERT_TRUE(versionAfter.has_value());
	EXPECT_EQ(*versionAfter, uint32_t{ 3 });
}
