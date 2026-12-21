// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include <cstdint>
#include <vector>

#include "common_shared/nsd/hidden_nsd/hidden_nsd_client.h"
#include "common_shared/nsd/nsd_utils.h"

struct ServerConnectionInfo
{
	Network::NetworkAddress address;
	std::array<std::byte, 16> serverId;
};

class HiddenNsdClientWrapper
{
public:
	static std::vector<ServerConnectionInfo> runDiscovery(const std::vector<HiddenNsdClient::NsdServerData>& serverData, uint32_t numRequests) noexcept;
};
