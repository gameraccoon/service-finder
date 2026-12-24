// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "server_shared/nsd_server.h"

#include <array>
#include <cstdint>
#include <utility>
#include <variant>
#include <vector>

#include "common_shared/cryptography/utils/secret_derivation.h"
#include "common_shared/nsd/hidden_nsd/hidden_nsd_server.h"
#include "common_shared/nsd/nsd_utils.h"
#include "common_shared/nsd/service_finder_config.h"

namespace ServiceFinder::Server
{
	std::optional<std::string> runNsdServer(const NsdServerConfig& config)
	{
		if (config.sharedSecret.empty())
		{
			return "shared secret can't be empty";
		}

		const Secrets::NsdCredentials credentials = Secrets::deriveNsdCredentials(config.sharedSecret);
		const auto socketResult = NsdUtils::openNsdServerSocket(config.addressType);
		if (const auto* error = std::get_if<std::string>(&socketResult))
		{
			return *error;
		}

		const Network::AutoclosingSocket socket = Network::AutoclosingSocket(std::get<Network::RawSocket>(socketResult));

		const HiddenNsdServer::InitHashesAndTagsFn initHashesAndTagsFn =
			[&credentials](
				int32_t lastPeriodIndex,
				HiddenNsdServer::ClientHashes& clientHashes,
				HiddenNsdServer::ClientEncryptionKeys& encryptionKeys,
				HiddenNsdServer::ClientPorts& clientPorts,
				HiddenNsdServer::ClientHashIds& clientHashIds,
				Cryptography::IdentificationTagMap& tagMap
			) {
				clientHashes.push_back(credentials.identificationHash.clone());
				encryptionKeys.push_back(credentials.encryptionKey.clone());
				clientPorts.push_back(0);
				clientHashIds.push_back(0);

				// Cover the previous, current and next day so small clock differences don't break discovery.
				std::array<uint32_t, 3> consumedTagIndexes{};
				tagMap.appendOneClientTagsForPeriods(
					clientHashes.front(),
					0,
					lastPeriodIndex - 1,
					lastPeriodIndex + 1,
					consumedTagIndexes
				);
			};

		const HiddenNsdServer::UpdateHashesFn updateHashesFn =
			[](
				HiddenNsdServer::ClientHashes&,
				HiddenNsdServer::ClientEncryptionKeys&,
				HiddenNsdServer::ClientPorts&,
				HiddenNsdServer::ClientHashIds&,
				size_t& outNumAddedClients,
				std::vector<size_t>&
			) {
				outNumAddedClients = 0;
			};

		const HiddenNsdServer::OnTagConsumedFn onTagConsumedFn = [](const Cryptography::IdentificationTagMap::TagPayload&) {
		};

		const HiddenNsdServer::ListenResult result = HiddenNsdServer::listen(
			socket,
			config.addressType,
			config.interfaceAddress,
			config.discoveryPort,
			{},
			initHashesAndTagsFn,
			updateHashesFn,
			onTagConsumedFn,
			config.tagsPerPeriod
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
} // namespace ServiceFinder::Server
