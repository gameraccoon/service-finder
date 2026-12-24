// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <array>
#include <filesystem>
#include <utility>

#include <gtest/gtest.h>

#include "common_shared/cryptography/utils/identification_tags.h"
#include "common_shared/cryptography/utils/secret_derivation.h"
#include "common_shared/debug/assert.h"
#include "common_shared/nsd/hidden_nsd/hidden_nsd_server.h"

#include "server_shared/nsd_client_hashes.h"
#include "server_shared/server_storage.h"

namespace
{
	bool gFatalAssertTriggered = false;

	// updateNsdIdentificationHashes is noexcept, so a fatal assert cannot be caught with
	// an exception; capture it with a handler instead of terminating the test process.
	class ScopedFatalAssertCapture
	{
	public:
		ScopedFatalAssertCapture() noexcept
			: mPreviousHandler(Debug::Assert::gGlobalFatalAssertHandler)
		{
			gFatalAssertTriggered = false;
			Debug::Assert::gGlobalFatalAssertHandler = [] {
				gFatalAssertTriggered = true;
			};
		}

		~ScopedFatalAssertCapture() noexcept
		{
			Debug::Assert::gGlobalFatalAssertHandler = mPreviousHandler;
		}

		ScopedFatalAssertCapture(const ScopedFatalAssertCapture&) = delete;
		ScopedFatalAssertCapture& operator=(const ScopedFatalAssertCapture&) = delete;

		[[nodiscard]] bool wasTriggered() const noexcept
		{
			return gFatalAssertTriggered;
		}

	private:
		Debug::Assert::AssertHandlerFn mPreviousHandler;
	};
} // namespace

class NsdClientHashesTest : public testing::Test
{
protected:
	static constexpr std::string_view TEST_DATA_PATH = "tests/test_nsd_client_hashes";

	void SetUp() override
	{
		std::filesystem::remove_all(TEST_DATA_PATH);
		std::filesystem::create_directories(TEST_DATA_PATH);
	}

	void TearDown() override
	{
		std::filesystem::remove_all(TEST_DATA_PATH);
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

	// Reproduces the server's updateClientAndPeriodData sequence when a client is removed
	// and the period advances: storage scan, tag-map update, then pending-removal compaction.
	void removeOneClientAndApplyPendingRemovals(
		ServerConfigStorage& storage,
		int32_t currentPeriod,
		HiddenNsdServer::ClientHashes& clientHashes,
		HiddenNsdServer::ClientEncryptionKeys& encryptionKeys,
		HiddenNsdServer::ClientPorts& clientPorts,
		HiddenNsdServer::ClientHashIds& clientIndices,
		Cryptography::IdentificationTagMap& tagMap,
		std::optional<uint32_t>& lastReadBindingVersion
	)
	{
		const std::optional<ServerConfigStorage::ConnectionIdx> firstIdx = storage.addConfirmedClientBinding(makeBinding("c1", "s1"));
		const std::optional<ServerConfigStorage::ConnectionIdx> secondIdx = storage.addConfirmedClientBinding(makeBinding("c2", "s2"));
		ASSERT_TRUE(firstIdx.has_value());
		ASSERT_TRUE(secondIdx.has_value());

		const HiddenNsdServer::InitHashesAndTagsFn init = ServerShared::makeNsdClientHashesInit(storage);
		init(currentPeriod, clientHashes, encryptionKeys, clientPorts, clientIndices, tagMap);
		ASSERT_EQ(clientHashes.size(), size_t{ 2 });

		ASSERT_TRUE(storage.removeConfirmedClientBinding(*firstIdx));

		const HiddenNsdServer::UpdateHashesFn updater = ServerShared::makeNsdClientHashesUpdater(storage, lastReadBindingVersion);
		std::vector<size_t> clientsToRemove;
		size_t numAddedClients = 0;
		updater(clientHashes, encryptionKeys, clientPorts, clientIndices, numAddedClients, clientsToRemove);
		ASSERT_EQ(clientsToRemove.size(), size_t{ 1 });
		ASSERT_EQ(clientsToRemove[0], size_t{ 0 });

		Cryptography::IdentificationTagsUtils::processClientModificationRequests(clientHashes, tagMap, currentPeriod, currentPeriod + 1, numAddedClients, clientsToRemove);
		Cryptography::IdentificationTagsUtils::applyPendingRemovals(clientHashes, encryptionKeys, clientIndices, clientPorts, tagMap, std::move(clientsToRemove));
	}

	static void expectVectorsMatchStorage(
		ServerConfigStorage& storage,
		const HiddenNsdServer::ClientHashes& clientHashes,
		const HiddenNsdServer::ClientEncryptionKeys& encryptionKeys,
		const HiddenNsdServer::ClientHashIds& clientIndices
	)
	{
		ASSERT_EQ(encryptionKeys.size(), clientHashes.size());
		ASSERT_EQ(clientIndices.size(), clientHashes.size());
		for (size_t i = 0; i < clientHashes.size(); ++i)
		{
			const std::optional<ServerConfigStorage::ClientBinding> binding = storage.getConfirmedClientBinding(clientIndices[i]);
			ASSERT_TRUE(binding.has_value()) << "unknown connection idx " << clientIndices[i];
			EXPECT_EQ(clientHashes[i], binding->identificationHash);
			EXPECT_EQ(encryptionKeys[i], binding->encryptionKey) << "encryption key misaligned at index " << i;
		}
	}
};

TEST_F(NsdClientHashesTest, Updater_ClientAddedAfterInitialLoad_ReportsNewClient)
{
	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	const std::string secret1 = "secret-1";
	const std::optional<ServerConfigStorage::ConnectionIdx> firstIdx = storage->addConfirmedClientBinding(makeBinding("c1", secret1));
	ASSERT_TRUE(firstIdx.has_value());

	std::optional<uint32_t> lastReadBindingVersion;
	const HiddenNsdServer::UpdateHashesFn updater = ServerShared::makeNsdClientHashesUpdater(*storage, lastReadBindingVersion);

	HiddenNsdServer::ClientHashes clientHashes;
	HiddenNsdServer::ClientEncryptionKeys encryptionKeys;
	HiddenNsdServer::ClientPorts clientPorts;
	HiddenNsdServer::ClientHashIds clientIndices;
	std::vector<size_t> clientsToRemove;
	size_t numAddedClients = 0;

	updater(clientHashes, encryptionKeys, clientPorts, clientIndices, numAddedClients, clientsToRemove);
	EXPECT_EQ(numAddedClients, size_t{ 1 });
	ASSERT_EQ(clientHashes.size(), size_t{ 1 });
	ASSERT_EQ(encryptionKeys.size(), size_t{ 1 });
	ASSERT_EQ(clientIndices.size(), size_t{ 1 });
	EXPECT_EQ(clientIndices[0], *firstIdx);
	EXPECT_TRUE(clientsToRemove.empty());

	const ServiceFinder::Secrets::NsdCredentials creds1 = ServiceFinder::Secrets::deriveNsdCredentials(secret1);
	EXPECT_EQ(clientHashes[0], creds1.identificationHash);
	EXPECT_EQ(encryptionKeys[0], creds1.encryptionKey);

	const std::string secret2 = "secret-2";
	const std::optional<ServerConfigStorage::ConnectionIdx> secondIdx = storage->addConfirmedClientBinding(makeBinding("c2", secret2));
	ASSERT_TRUE(secondIdx.has_value());

	updater(clientHashes, encryptionKeys, clientPorts, clientIndices, numAddedClients, clientsToRemove);
	EXPECT_EQ(numAddedClients, size_t{ 1 });
	ASSERT_EQ(clientHashes.size(), size_t{ 2 });
	ASSERT_EQ(encryptionKeys.size(), size_t{ 2 });
	EXPECT_EQ(clientIndices[1], *secondIdx);
	EXPECT_TRUE(clientsToRemove.empty());

	const ServiceFinder::Secrets::NsdCredentials creds2 = ServiceFinder::Secrets::deriveNsdCredentials(secret2);
	EXPECT_EQ(clientHashes[1], creds2.identificationHash);
	EXPECT_EQ(encryptionKeys[1], creds2.encryptionKey);
}

TEST_F(NsdClientHashesTest, Updater_ClientRemoved_ReportsIndexToRemove)
{
	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	const std::optional<ServerConfigStorage::ConnectionIdx> firstIdx = storage->addConfirmedClientBinding(makeBinding("c1", "s1"));
	const std::optional<ServerConfigStorage::ConnectionIdx> secondIdx = storage->addConfirmedClientBinding(makeBinding("c2", "s2"));
	ASSERT_TRUE(firstIdx.has_value());
	ASSERT_TRUE(secondIdx.has_value());

	std::optional<uint32_t> lastReadBindingVersion;
	const HiddenNsdServer::UpdateHashesFn updater = ServerShared::makeNsdClientHashesUpdater(*storage, lastReadBindingVersion);

	HiddenNsdServer::ClientHashes clientHashes;
	HiddenNsdServer::ClientEncryptionKeys encryptionKeys;
	HiddenNsdServer::ClientPorts clientPorts;
	HiddenNsdServer::ClientHashIds clientIndices;
	std::vector<size_t> clientsToRemove;
	size_t numAddedClients = 0;

	updater(clientHashes, encryptionKeys, clientPorts, clientIndices, numAddedClients, clientsToRemove);
	EXPECT_EQ(numAddedClients, size_t{ 2 });
	ASSERT_EQ(clientHashes.size(), size_t{ 2 });
	ASSERT_TRUE(clientsToRemove.empty());

	ASSERT_TRUE(storage->removeConfirmedClientBinding(*firstIdx));

	updater(clientHashes, encryptionKeys, clientPorts, clientIndices, numAddedClients, clientsToRemove);
	EXPECT_EQ(numAddedClients, size_t{ 0 });
	ASSERT_EQ(clientHashes.size(), size_t{ 2 });
	ASSERT_EQ(clientsToRemove.size(), size_t{ 1 });
	EXPECT_EQ(clientsToRemove[0], size_t{ 0 });
}

TEST_F(NsdClientHashesTest, Updater_SecondCallWithMatchingVersion_SkipsScanAndUpdatesCache)
{
	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	const std::optional<ServerConfigStorage::ConnectionIdx> firstIdx = storage->addConfirmedClientBinding(makeBinding("c1", "s1"));
	ASSERT_TRUE(firstIdx.has_value());

	std::optional<uint32_t> lastReadBindingVersion;
	const HiddenNsdServer::UpdateHashesFn updater = ServerShared::makeNsdClientHashesUpdater(*storage, lastReadBindingVersion);

	HiddenNsdServer::ClientHashes clientHashes;
	HiddenNsdServer::ClientEncryptionKeys encryptionKeys;
	HiddenNsdServer::ClientPorts clientPorts;
	HiddenNsdServer::ClientHashIds clientIndices;
	std::vector<size_t> clientsToRemove;
	size_t numAddedClients = 0;

	updater(clientHashes, encryptionKeys, clientPorts, clientIndices, numAddedClients, clientsToRemove);
	EXPECT_EQ(numAddedClients, size_t{ 1 });
	ASSERT_EQ(clientHashes.size(), size_t{ 1 });
	EXPECT_EQ(clientIndices[0], *firstIdx);
	EXPECT_TRUE(clientsToRemove.empty());

	// the closure must have updated the cache variable with the version it read
	ASSERT_TRUE(lastReadBindingVersion.has_value());

	// no binding changes since the first call, so the second call must be a no-op
	const std::optional<uint32_t> lastKnownVersion = lastReadBindingVersion;
	numAddedClients = 0;
	clientsToRemove.clear();

	updater(clientHashes, encryptionKeys, clientPorts, clientIndices, numAddedClients, clientsToRemove);
	EXPECT_EQ(numAddedClients, size_t{ 0 });
	EXPECT_TRUE(clientsToRemove.empty());
	ASSERT_EQ(clientHashes.size(), size_t{ 1 });
	EXPECT_EQ(clientIndices[0], *firstIdx);
	EXPECT_EQ(lastReadBindingVersion, lastKnownVersion);
}

TEST_F(NsdClientHashesTest, Init_ClientWithConsumedTags_SkipsAlreadyConsumedTags)
{
	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	constexpr size_t TagsPerPeriod = 16;
	constexpr int32_t CurrentPeriod = 700;

	const std::string secret = "tag-secret";
	const std::optional<ServerConfigStorage::ConnectionIdx> clientIdx = storage->addConfirmedClientBinding(makeBinding("client", secret));
	ASSERT_TRUE(clientIdx.has_value());

	// creates the period record that is later updated by consuming tags
	ASSERT_TRUE(storage->getFirstIdentificationKeyIndexesInPeriods(*clientIdx, CurrentPeriod).has_value());
	storage->consumeIdentificationKeyIndexesInPeriod(*clientIdx, CurrentPeriod - 1, 2);
	storage->consumeIdentificationKeyIndexesInPeriod(*clientIdx, CurrentPeriod, 7);
	storage->consumeIdentificationKeyIndexesInPeriod(*clientIdx, CurrentPeriod + 1, 10);

	HiddenNsdServer::ClientHashes clientHashes;
	HiddenNsdServer::ClientEncryptionKeys encryptionKeys;
	HiddenNsdServer::ClientPorts clientPorts;
	HiddenNsdServer::ClientHashIds clientIndices;
	Cryptography::IdentificationTagMap tagMap{ TagsPerPeriod };
	const HiddenNsdServer::InitHashesAndTagsFn initHashesAndTags = ServerShared::makeNsdClientHashesInit(*storage);
	initHashesAndTags(CurrentPeriod, clientHashes, encryptionKeys, clientPorts, clientIndices, tagMap);

	ASSERT_EQ(clientHashes.size(), size_t{ 1 });
	ASSERT_EQ(encryptionKeys.size(), size_t{ 1 });
	ASSERT_EQ(clientIndices.size(), size_t{ 1 });
	EXPECT_EQ(clientIndices[0], *clientIdx);

	const ServiceFinder::Secrets::NsdCredentials creds = ServiceFinder::Secrets::deriveNsdCredentials(secret);
	EXPECT_EQ(clientHashes[0], creds.identificationHash);
	EXPECT_EQ(encryptionKeys[0], creds.encryptionKey);

	// values are "first unconsumed index" for the previous, current and next periods respectively
	const std::array<uint32_t, 3> firstUnconsumedIndexes = { 3, 8, 11 };
	for (uint32_t periodOffset = 0; periodOffset < firstUnconsumedIndexes.size(); ++periodOffset)
	{
		const uint32_t periodIndex = static_cast<uint32_t>(CurrentPeriod - 1) + periodOffset;
		const uint32_t firstUnconsumedIndex = firstUnconsumedIndexes[periodOffset];
		for (uint32_t indexInPeriod = 0; indexInPeriod < TagsPerPeriod; ++indexInPeriod)
		{
			const std::optional<Cryptography::IdentificationTagMap::TagPayload> payload = tagMap.consumeTag(
				Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHashes[0], periodIndex, indexInPeriod)
			);

			EXPECT_EQ(indexInPeriod >= firstUnconsumedIndex, payload.has_value()) << "period " << periodIndex << ", index " << indexInPeriod;
			if (payload.has_value())
			{
				EXPECT_EQ(payload->clientIndex, 0u);
				EXPECT_EQ(payload->periodIndex, periodIndex);
				EXPECT_EQ(payload->keyIndexInPeriod, indexInPeriod);
			}
		}
	}
}

TEST_F(NsdClientHashesTest, TagConsumedFn_MarksConsumedTagForMappedClient)
{
	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	constexpr uint32_t CurrentPeriod = 700;
	const std::optional<ServerConfigStorage::ConnectionIdx> firstIdx = storage->addConfirmedClientBinding(makeBinding("c1", "s1"));
	const std::optional<ServerConfigStorage::ConnectionIdx> secondIdx = storage->addConfirmedClientBinding(makeBinding("c2", "s2"));
	ASSERT_TRUE(firstIdx.has_value());
	ASSERT_TRUE(secondIdx.has_value());

	HiddenNsdServer::ClientHashes clientHashes;
	HiddenNsdServer::ClientEncryptionKeys encryptionKeys;
	HiddenNsdServer::ClientPorts clientPorts;
	HiddenNsdServer::ClientHashIds clientIndices;
	std::vector<size_t> clientsToRemove;
	size_t numAddedClients = 0;
	std::optional<uint32_t> lastReadBindingVersion;
	const HiddenNsdServer::UpdateHashesFn updater = ServerShared::makeNsdClientHashesUpdater(*storage, lastReadBindingVersion);
	updater(clientHashes, encryptionKeys, clientPorts, clientIndices, numAddedClients, clientsToRemove);
	ASSERT_EQ(clientIndices.size(), size_t{ 2 });
	ASSERT_EQ(clientIndices[1], *secondIdx);

	// create the period records before consuming tags, like the NSD init callback does
	ASSERT_TRUE(storage->getFirstIdentificationKeyIndexesInPeriods(*firstIdx, CurrentPeriod).has_value());
	ASSERT_TRUE(storage->getFirstIdentificationKeyIndexesInPeriods(*secondIdx, CurrentPeriod).has_value());

	const HiddenNsdServer::OnTagConsumedFn onTagConsumed = ServerShared::makeNsdClientTagConsumedFn(*storage, clientIndices);
	onTagConsumed(Cryptography::IdentificationTagMap::TagPayload{ 1, CurrentPeriod, 7 });

	const std::optional<std::array<uint32_t, 3>> secondAfter = storage->getFirstIdentificationKeyIndexesInPeriods(*secondIdx, CurrentPeriod);
	const std::optional<std::array<uint32_t, 3>> firstAfter = storage->getFirstIdentificationKeyIndexesInPeriods(*firstIdx, CurrentPeriod);
	ASSERT_TRUE(secondAfter.has_value());
	ASSERT_TRUE(firstAfter.has_value());
	EXPECT_EQ((*secondAfter)[1], uint32_t{ 8 });
	EXPECT_EQ((*firstAfter)[1], uint32_t{ 0 });
}

TEST_F(NsdClientHashesTest, Updater_ClientRemovedAndPendingRemovalApplied_EncryptionKeysStayAligned)
{
	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	constexpr int32_t CurrentPeriod = 700;
	HiddenNsdServer::ClientHashes clientHashes;
	HiddenNsdServer::ClientEncryptionKeys encryptionKeys;
	HiddenNsdServer::ClientPorts clientPorts;
	HiddenNsdServer::ClientHashIds clientIndices;
	Cryptography::IdentificationTagMap tagMap{ 16 };
	std::optional<uint32_t> lastReadBindingVersion;

	ASSERT_NO_FATAL_FAILURE(removeOneClientAndApplyPendingRemovals(*storage, CurrentPeriod, clientHashes, encryptionKeys, clientPorts, clientIndices, tagMap, lastReadBindingVersion));

	// all per-client vectors must be compacted together when pending removals are applied
	expectVectorsMatchStorage(*storage, clientHashes, encryptionKeys, clientIndices);
}

TEST_F(NsdClientHashesTest, Updater_AfterPendingRemovalApplied_NextUpdateDoesNotHitFatalAssert)
{
	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	constexpr int32_t CurrentPeriod = 700;
	HiddenNsdServer::ClientHashes clientHashes;
	HiddenNsdServer::ClientEncryptionKeys encryptionKeys;
	HiddenNsdServer::ClientPorts clientPorts;
	HiddenNsdServer::ClientHashIds clientIndices;
	Cryptography::IdentificationTagMap tagMap{ 16 };
	std::optional<uint32_t> lastReadBindingVersion;

	ASSERT_NO_FATAL_FAILURE(removeOneClientAndApplyPendingRemovals(*storage, CurrentPeriod, clientHashes, encryptionKeys, clientPorts, clientIndices, tagMap, lastReadBindingVersion));

	// the server runs updateHashesFn on the next UDP packet, where
	// updateNsdIdentificationHashes asserts hashes.size() == encryptionKeys.size()
	const HiddenNsdServer::UpdateHashesFn updater = ServerShared::makeNsdClientHashesUpdater(*storage, lastReadBindingVersion);
	std::vector<size_t> clientsToRemove;
	size_t numAddedClients = 0;
	ScopedFatalAssertCapture capture;
	updater(clientHashes, encryptionKeys, clientPorts, clientIndices, numAddedClients, clientsToRemove);
	EXPECT_FALSE(capture.wasTriggered()) << "fatal assert kills the server on the packet after a period rollover with removals";
}

TEST_F(NsdClientHashesTest, Updater_ClientReAddedAfterRemoval_EncryptionKeysStayAligned)
{
	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(TEST_DATA_PATH);
	ASSERT_TRUE(storage.has_value());

	constexpr int32_t CurrentPeriod = 700;
	HiddenNsdServer::ClientHashes clientHashes;
	HiddenNsdServer::ClientEncryptionKeys encryptionKeys;
	HiddenNsdServer::ClientPorts clientPorts;
	HiddenNsdServer::ClientHashIds clientIndices;
	Cryptography::IdentificationTagMap tagMap{ 16 };
	std::optional<uint32_t> lastReadBindingVersion;

	ASSERT_NO_FATAL_FAILURE(removeOneClientAndApplyPendingRemovals(*storage, CurrentPeriod, clientHashes, encryptionKeys, clientPorts, clientIndices, tagMap, lastReadBindingVersion));

	const std::optional<ServerConfigStorage::ConnectionIdx> reAddedIdx = storage->addConfirmedClientBinding(makeBinding("c3", "s3"));
	ASSERT_TRUE(reAddedIdx.has_value());

	const HiddenNsdServer::UpdateHashesFn updater = ServerShared::makeNsdClientHashesUpdater(*storage, lastReadBindingVersion);
	std::vector<size_t> clientsToRemove;
	size_t numAddedClients = 0;
	ScopedFatalAssertCapture capture;
	updater(clientHashes, encryptionKeys, clientPorts, clientIndices, numAddedClients, clientsToRemove);
	EXPECT_FALSE(capture.wasTriggered());
	ASSERT_EQ(numAddedClients, size_t{ 1 });

	// a re-added client must be appended to all vectors at the same index
	expectVectorsMatchStorage(*storage, clientHashes, encryptionKeys, clientIndices);
}
