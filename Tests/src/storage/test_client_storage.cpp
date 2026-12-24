// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "common_shared/nsd/service_finder_config.h"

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

	static ClientConfigStorage::ServerData makeServerData(std::byte value)
	{
		ClientConfigStorage::ServerData data;
		data.identificationTagHash.raw.fill(value);
		data.answerEncryptionKey.raw.fill(value);
		return data;
	}
};

TEST_F(ClientConfigStorageTest, Storage_Created_NoErrors)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	EXPECT_TRUE(storage.has_value());
}

TEST_F(ClientConfigStorageTest, EmptyStorage_GetNonExistentServer_ReturnsNone)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	EXPECT_FALSE(storage->hasServerBinding("missing"));
	EXPECT_FALSE(storage->getServerBinding("missing").has_value());
	EXPECT_FALSE(storage->removeServerBinding("missing"));
}

TEST_F(ClientConfigStorageTest, Storage_AddServerAndGetIt_ReturnsTheBinding)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	const ClientConfigStorage::ServerData data = makeServerData(std::byte{ 0x42 });
	ASSERT_TRUE(storage->addServerBinding("asdf", data));

	EXPECT_TRUE(storage->hasServerBinding("asdf"));

	const std::optional<ClientConfigStorage::ServerData> result = storage->getServerBinding("asdf");
	ASSERT_TRUE(result.has_value());
	EXPECT_EQ(result->identificationTagHash, data.identificationTagHash);
	EXPECT_EQ(result->answerEncryptionKey, data.answerEncryptionKey);
}

TEST_F(ClientConfigStorageTest, Storage_UpdateExistingServer_ReusesEntry)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	ASSERT_TRUE(storage->addServerBinding("server", makeServerData(std::byte{ 0x11 })));
	const ClientConfigStorage::ServerData updated = makeServerData(std::byte{ 0x22 });
	ASSERT_TRUE(storage->addServerBinding("server", updated));

	const std::vector<std::string> servers = storage->getAllServers();
	ASSERT_EQ(servers.size(), size_t{ 1 });
	EXPECT_EQ(servers[0], "server");

	const std::optional<ClientConfigStorage::ServerData> result = storage->getServerBinding("server");
	ASSERT_TRUE(result.has_value());
	EXPECT_EQ(result->identificationTagHash, updated.identificationTagHash);
	EXPECT_EQ(result->answerEncryptionKey, updated.answerEncryptionKey);
}

TEST_F(ClientConfigStorageTest, Storage_RemoveExistingBindingAndGetIt_ReturnsNone)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	ASSERT_TRUE(storage->addServerBinding("asdf", makeServerData(std::byte{ 0x33 })));
	EXPECT_TRUE(storage->removeServerBinding("asdf"));

	EXPECT_FALSE(storage->hasServerBinding("asdf"));
	EXPECT_FALSE(storage->getServerBinding("asdf").has_value());
	EXPECT_FALSE(storage->removeServerBinding("asdf"));
}

TEST_F(ClientConfigStorageTest, Storage_AddTwoServers_GetAllReturnsBoth)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	ASSERT_TRUE(storage->addServerBinding("server one", makeServerData(std::byte{ 0x01 })));
	ASSERT_TRUE(storage->addServerBinding("server two", makeServerData(std::byte{ 0x02 })));

	std::vector<std::string> servers = storage->getAllServers();
	ASSERT_EQ(servers.size(), size_t{ 2 });
	std::sort(servers.begin(), servers.end());
	EXPECT_EQ(servers[0], "server one");
	EXPECT_EQ(servers[1], "server two");
}

TEST_F(ClientConfigStorageTest, Storage_GetAllIdentificationHashes_ReturnsStoredBindings)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	const ClientConfigStorage::ServerData data = makeServerData(std::byte{ 0x55 });
	ASSERT_TRUE(storage->addServerBinding("server", data));

	std::vector<ClientConfigStorage::ServerData> hashes;
	storage->getAllIdentificationHashes(hashes);

	ASSERT_EQ(hashes.size(), size_t{ 1 });
	EXPECT_EQ(hashes[0].identificationTagHash, data.identificationTagHash);
	EXPECT_EQ(hashes[0].answerEncryptionKey, data.answerEncryptionKey);
}

TEST_F(ClientConfigStorageTest, Storage_ConsumeNextIdentificationKeyIndicesInPeriod_AllocatesSequentialRanges)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	ASSERT_TRUE(storage->addServerBinding("server", makeServerData(std::byte{ 0x77 })));

	const auto first = storage->consumeNextIdentificationKeyIndicesInPeriod("server", 100, 5);
	const auto second = storage->consumeNextIdentificationKeyIndicesInPeriod("server", 100, 2);
	ASSERT_TRUE(first.has_value());
	ASSERT_TRUE(second.has_value());
	EXPECT_EQ(*first, uint32_t{ 0 });
	EXPECT_EQ(*second, uint32_t{ 5 });
}

TEST_F(ClientConfigStorageTest, Storage_ConsumeNextIdentificationKeyIndicesInPeriod_ShiftsOnPeriodChange)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	ASSERT_TRUE(storage->addServerBinding("server", makeServerData(std::byte{ 0x88 })));

	ASSERT_TRUE(storage->consumeNextIdentificationKeyIndicesInPeriod("server", 100, 4).has_value()); // consumes 0-3
	// move forward by 1 period: previous=current becomes 4, current=next becomes 0
	const auto afterShift = storage->consumeNextIdentificationKeyIndicesInPeriod("server", 101, 2);
	ASSERT_TRUE(afterShift.has_value());
	EXPECT_EQ(*afterShift, uint32_t{ 0 });
}

TEST_F(ClientConfigStorageTest, Storage_ConsumeNextIdentificationKeyIndicesInPeriod_RewindWithinWindowPreservesIndices)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	ASSERT_TRUE(storage->addServerBinding("server", makeServerData(std::byte{ 0x99 })));

	ASSERT_EQ(storage->consumeNextIdentificationKeyIndicesInPeriod("server", 100, 4), uint32_t{ 0 });
	ASSERT_EQ(storage->consumeNextIdentificationKeyIndicesInPeriod("server", 101, 2), uint32_t{ 0 });
	// rewind by 1 period: the previously current period keeps its consumed index
	EXPECT_EQ(storage->consumeNextIdentificationKeyIndicesInPeriod("server", 100, 3), uint32_t{ 4 });
	EXPECT_EQ(storage->consumeNextIdentificationKeyIndicesInPeriod("server", 100, 1), uint32_t{ 7 });
	EXPECT_EQ(storage->consumeNextIdentificationKeyIndicesInPeriod("server", 101, 1), uint32_t{ 2 });
}

TEST_F(ClientConfigStorageTest, Storage_ConsumeNextIdentificationKeyIndicesInPeriod_StaysWithinServerTagLimitOverManyResolves)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	ASSERT_TRUE(storage->addServerBinding("server", makeServerData(std::byte{ 0xbb })));

	// ClientCli reserves one tag per broadcast, with kBroadcastCount = 2,
	// while ServiceFinder::kTagsPerPeriod = 256 (default); at least 100 resolves must fit
	// in a single period without running out of tags.
	constexpr uint32_t ResolveTagCount = ServiceFinder::kBroadcastCount;
	constexpr uint32_t TagsPerPeriod = static_cast<uint32_t>(ServiceFinder::kTagsPerPeriod);
	for (uint32_t resolve = 0; resolve < 100; ++resolve)
	{
		const std::optional<uint32_t> firstIndex = storage->consumeNextIdentificationKeyIndicesInPeriod("server", 100, ResolveTagCount);
		ASSERT_TRUE(firstIndex.has_value());
		EXPECT_LT(*firstIndex, TagsPerPeriod) << "resolve " << resolve << " asks for tag indices beyond the server's tag map";
	}
}

TEST_F(ClientConfigStorageTest, Storage_ConsumeNextIdentificationKeyIndicesInPeriod_LargePeriodJumpResetsIndices)
{
	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	ASSERT_TRUE(storage->addServerBinding("server", makeServerData(std::byte{ 0xaa })));

	ASSERT_EQ(storage->consumeNextIdentificationKeyIndicesInPeriod("server", 100, 10), uint32_t{ 0 });
	// jump forward by more than 2 periods: all period indices are zeroed
	EXPECT_EQ(storage->consumeNextIdentificationKeyIndicesInPeriod("server", 105, 3), uint32_t{ 0 });
	// rewind by more than 2 periods: all period indices are zeroed again
	EXPECT_EQ(storage->consumeNextIdentificationKeyIndicesInPeriod("server", 100, 2), uint32_t{ 0 });
}
