// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "client_shared/nsd_client.h"

#include <utility>
#include <vector>

#include "common_shared/cryptography/utils/secret_derivation.h"
#include "common_shared/nsd/hidden_nsd/hidden_nsd_client.h"

namespace ServiceFinder::Client
{
	std::optional<std::string> runNsdClient(const NsdClientConfig& config, const NsdUtils::DiscoveryResultFunction& resultFunction)
	{
		if (config.sharedSecret.empty())
		{
			return "shared secret can't be empty";
		}

		// Every entry sends a different identification tag derived from the same secret.
		std::vector<HiddenNsdClient::NsdServerData> serverData;
		serverData.reserve(config.clientTagCount);
		for (size_t i = 0; i < config.clientTagCount; ++i)
		{
			Secrets::NsdCredentials credentials = Secrets::deriveNsdCredentials(config.sharedSecret);
			HiddenNsdClient::NsdServerData data;
			data.hash = std::move(credentials.identificationHash);
			data.encryptionKey = std::move(credentials.encryptionKey);
			data.keyIndexInPeriod = static_cast<int>(i * config.broadcastCount);
			serverData.push_back(std::move(data));
		}

		return HiddenNsdClient::processServiceDiscoveryThread(
			config.addressType,
			config.discoveryPort,
			config.broadcastIntervalSec,
			config.broadcastCount,
			config.extraWaitTimeAfterLastBroadcastSec,
			serverData,
			resultFunction
		);
	}
} // namespace ServiceFinder::Client
