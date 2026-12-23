// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "client_shared/nsd_client.h"

#include <algorithm>
#include <utility>
#include <vector>

#include "common_shared/nsd/hidden_nsd/hidden_nsd_client.h"

namespace ServiceFinder::Client
{
	std::optional<std::string> runNsdClient(const NsdClientConfig& config, const NsdUtils::DiscoveryResultFunction& resultFunction)
	{
		const auto isAllZeroes = [](const auto& bytes) {
			return std::ranges::all_of(bytes.raw, [](std::byte b) { return b == std::byte{ 0 }; });
		};
		if (isAllZeroes(config.serverData.identificationTagHash) || isAllZeroes(config.serverData.answerEncryptionKey))
		{
			return "server credentials can't be empty";
		}

		std::vector<HiddenNsdClient::NsdServerData> serverData;
		serverData.reserve(config.clientTagCount);
		for (size_t i = 0; i < config.clientTagCount; ++i)
		{
			HiddenNsdClient::NsdServerData data;
			data.hash = config.serverData.identificationTagHash.clone();
			data.encryptionKey = config.serverData.answerEncryptionKey.clone();
			data.keyIndexInPeriod = static_cast<int>(config.firstTagIndexInPeriod + static_cast<uint32_t>(i * config.broadcastCount));
			serverData.push_back(std::move(data));
		}

		return HiddenNsdClient::processServiceDiscoveryThread(
			config.addressType,
			config.discoveryPort,
			config.broadcastIntervalSec,
			config.broadcastCount,
			config.extraWaitTimeAfterLastBroadcastSec,
			config.periodIndex,
			serverData,
			resultFunction
		);
	}
} // namespace ServiceFinder::Client
