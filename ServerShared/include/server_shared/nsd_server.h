// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include "common_shared/network/utils.h"
#include "common_shared/nsd/service_finder_config.h"

namespace ServiceFinder::Server
{
	struct NsdServerConfig
	{
		Network::AddressType addressType = Network::AddressType::IpV4;
		const char* interfaceAddress = "0.0.0.0";
		uint16_t discoveryPort = 5355;
		std::string sharedSecret;
		size_t tagsPerPeriod = ServiceFinder::kTagsPerPeriod;
	};

	// Opens the UDP socket and blocks while answering HiddenNsd discovery requests.
	// Returns an error message on failure, or std::nullopt after a clean stop.
	std::optional<std::string> runNsdServer(const NsdServerConfig& config);
} // namespace ServiceFinder::Server
