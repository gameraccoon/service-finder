// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include <optional>

#include "client_shared/nsd_client.h"

namespace ClientShared
{
	[[nodiscard]] std::optional<std::string> resolveFirstNsdServer(
		const ServiceFinder::Client::NsdClientConfig& config,
		std::optional<NsdUtils::DiscoveryResult>& outResult
	);
} // namespace ClientShared
