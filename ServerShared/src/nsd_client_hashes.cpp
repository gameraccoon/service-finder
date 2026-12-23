// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "server_shared/nsd_client_hashes.h"

#include "common_shared/debug/assert.h"

namespace ServerShared
{
	HiddenNsdServer::InitHashesAndTagsFn makeNsdClientHashesInit(ServerConfigStorage& configStorage)
	{
		return [&configStorage](int32_t currentPeriodIndex, std::vector<Cryptography::HashResult>& clientHashes, std::vector<Cryptography::CipherKey>& encryptionKeys, HiddenNsdServer::ClientPorts& clientPorts, std::vector<uint32_t>& clientIndices, Cryptography::IdentificationTagMap& tagMap) {
			std::vector<size_t> indicesToRemove;
			size_t numAdded;
			std::optional<uint32_t> readVersion;
			configStorage.updateNsdIdentificationHashes(clientHashes, encryptionKeys, clientPorts, clientIndices, numAdded, indicesToRemove, std::nullopt, readVersion);

			const int32_t firstPeriodIndexToPopulate = currentPeriodIndex - 1;
			const int32_t lastPeriodIndexToPopulate = currentPeriodIndex + 1;
			for (uint32_t clientIdx = 0; clientIdx < clientHashes.size(); ++clientIdx)
			{
				const std::optional<std::array<uint32_t, 3>> tagIndexesInPeriods = configStorage.getFirstIdentificationKeyIndexesInPeriods(clientIndices[clientIdx], currentPeriodIndex);
				if (tagIndexesInPeriods)
				{
					tagMap.appendOneClientTagsForPeriods(clientHashes[clientIdx], clientIdx, firstPeriodIndexToPopulate, lastPeriodIndexToPopulate, *tagIndexesInPeriods);
				}
				else
				{
					reportReleaseError("Could not read or create tag indexes, don't initialize the client");
				}
			}
		};
	}

	HiddenNsdServer::UpdateHashesFn makeNsdClientHashesUpdater(ServerConfigStorage& configStorage, std::optional<uint32_t>& lastReadVersion)
	{
		return [&configStorage, &lastReadVersion](HiddenNsdServer::ClientHashes& clientHashes, std::vector<Cryptography::CipherKey>& encryptionKeys, HiddenNsdServer::ClientPorts& clientPorts, HiddenNsdServer::ClientHashIds& clientIndices, size_t& outNumClientsAdded, std::vector<size_t>& clientsToRemove) {
			// updateNsdIdentificationHashes requires ports.size() == encryptionKeys.size() on entry,
			// but it only pushes a port for each newly added client, so grow the vector first
			if (clientPorts.size() < encryptionKeys.size())
			{
				clientPorts.resize(encryptionKeys.size());
			}
			configStorage.updateNsdIdentificationHashes(clientHashes, encryptionKeys, clientPorts, clientIndices, outNumClientsAdded, clientsToRemove, lastReadVersion, lastReadVersion);
		};
	}

	HiddenNsdServer::OnTagConsumedFn makeNsdClientTagConsumedFn(
		ServerConfigStorage& configStorage,
		const std::vector<ServerConfigStorage::ConnectionIdx>& clientIds
	)
	{
		return [&configStorage, &clientIds](const Cryptography::IdentificationTagMap::TagPayload& payload) {
			if (payload.clientIndex >= clientIds.size()) [[unlikely]]
			{
				reportDebugError("Tag for an unknown client hash index {}", payload.clientIndex);
				return;
			}

			configStorage.consumeIdentificationKeyIndexesInPeriod(
				clientIds[payload.clientIndex],
				payload.periodIndex,
				payload.keyIndexInPeriod
			);
		};
	}
} // namespace ServerShared
