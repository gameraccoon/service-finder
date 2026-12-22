// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

#include "client_shared/client_storage.h"
#include "common_shared/network/utils.h"
#include "common_shared/nsd/nsd_utils.h"
#include "common_shared/nsd/service_finder_config.h"

namespace ServiceFinder::Client
{
	struct NsdClientConfig
	{
		Network::AddressType addressType = Network::AddressType::IpV4;
		uint16_t discoveryPort = ServiceFinder::kDiscoveryPort;
		float broadcastIntervalSec = ServiceFinder::kBroadcastIntervalSec;
		int broadcastCount = ServiceFinder::kBroadcastCount;
		float extraWaitTimeAfterLastBroadcastSec = ServiceFinder::kExtraWaitTimeAfterLastBroadcastSec;
		size_t clientTagCount = ServiceFinder::kClientTagCount;
		ClientConfigStorage::ServerData serverData;
	};

	// Uses the stored identification hash and answer encryption key, sends discovery
	// requests and blocks while listening for answers. The result function is
	// called for every discovered or lost server.
	// Returns an error message on failure, or std::nullopt after a clean stop.
	std::optional<std::string> runNsdClient(const NsdClientConfig& config, const NsdUtils::DiscoveryResultFunction& resultFunction);
} // namespace ServiceFinder::Client
