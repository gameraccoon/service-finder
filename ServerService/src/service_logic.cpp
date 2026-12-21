// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "server_service/service_logic.h"

#include <cstdint>
#include <format>
#include <span>
#include <variant>
#include <vector>

#include "common_shared/nsd/hidden_nsd/hidden_nsd_server.h"
#include "common_shared/nsd/nsd_utils.h"

#include "server_shared/nsd_client_hashes.h"
#include "server_shared/server_storage.h"

namespace ServerService
{
	std::optional<std::string> startService(const Config& config)
	{
		std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(config.workingDir);
		if (!storage.has_value())
		{
			return std::format("Failed to open server config storage in '{}'", config.workingDir.string());
		}

		const std::optional<std::array<std::byte, 16>> serverId = storage->getOrGenerateServerId();
		if (!serverId.has_value())
		{
			return "Failed to get or generate the server id";
		}

		const std::variant<Network::RawSocket, std::string> socketResult = NsdUtils::openNsdServerSocket(Network::AddressType::IpV4);
		if (const auto* error = std::get_if<std::string>(&socketResult))
		{
			return *error;
		}

		const Network::AutoclosingSocket socket{ std::get<Network::RawSocket>(socketResult) };

		// Keep the storage connection indices aligned with the hashes passed to
		// HiddenNsdServer so consumed tags can be attributed to the right client.
		std::vector<ServerConfigStorage::ConnectionIdx> clientIds;
		const HiddenNsdServer::InitHashesAndTagsFn storageInitFn = ServerShared::makeNsdClientHashesInit(*storage);
		const HiddenNsdServer::UpdateHashesFn storageUpdateFn = ServerShared::makeNsdClientHashesUpdater(*storage);

		const HiddenNsdServer::InitHashesAndTagsFn initHashesAndTagsFn =
			[&storageInitFn, &clientIds](
				int32_t lastPeriodIndex,
				HiddenNsdServer::ClientHashes& clientHashes,
				HiddenNsdServer::ClientEncryptionKeys& encryptionKeys,
				HiddenNsdServer::ClientHashIds& hashIds,
				Cryptography::IdentificationTagMap& tagMap
			) {
				storageInitFn(lastPeriodIndex, clientHashes, encryptionKeys, hashIds, tagMap);
				clientIds = hashIds;
			};

		const HiddenNsdServer::UpdateHashesFn updateHashesFn =
			[&storageUpdateFn, &clientIds](
				HiddenNsdServer::ClientHashes& clientHashes,
				HiddenNsdServer::ClientEncryptionKeys& encryptionKeys,
				HiddenNsdServer::ClientHashIds& hashIds,
				size_t& outNumAddedClients,
				std::vector<size_t>& clientsToRemove
			) {
				storageUpdateFn(clientHashes, encryptionKeys, hashIds, outNumAddedClients, clientsToRemove);
				clientIds = hashIds;
			};

		const HiddenNsdServer::OnTagConsumedFn onTagConsumedFn = ServerShared::makeNsdClientTagConsumedFn(*storage, clientIds);

		const HiddenNsdServer::ListenResult result = HiddenNsdServer::listen(
			socket,
			Network::AddressType::IpV4,
			"0.0.0.0",
			config.discoveryPort,
			config.advertisedPort,
			std::span<const std::byte>(serverId->data(), serverId->size()),
			initHashesAndTagsFn,
			updateHashesFn,
			onTagConsumedFn
		);

		if (const auto* setupError = std::get_if<HiddenNsdServer::SetupError>(&result))
		{
			return setupError->error;
		}
		if (const auto* socketError = std::get_if<HiddenNsdServer::SocketError>(&result))
		{
			return socketError->error;
		}

		return std::nullopt;
	}
} // namespace ServerService
