// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

#include "common_shared/nsd/service_finder_config.h"

namespace ServerService
{
	struct Config
	{
		std::filesystem::path workingDir = ".";
		uint16_t discoveryPort = ServiceFinder::kDiscoveryPort;
		uint16_t advertisedPort = 0;
	};

	[[nodiscard]] std::optional<std::string> startService(const Config& config);
} // namespace ServerService
