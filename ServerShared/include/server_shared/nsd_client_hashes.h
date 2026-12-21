// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include "common_shared/nsd/hidden_nsd/hidden_nsd_server.h"

class ServerConfigStorage;

namespace ServerShared
{
	[[nodiscard]] HiddenNsdServer::InitHashesAndTagsFn makeNsdClientHashesInit(ServerConfigStorage& configStorage);
	[[nodiscard]] HiddenNsdServer::UpdateHashesFn makeNsdClientHashesUpdater(ServerConfigStorage& configStorage);
} // namespace ServerShared
