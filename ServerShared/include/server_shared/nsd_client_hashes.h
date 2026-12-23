// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include "common_shared/nsd/hidden_nsd/hidden_nsd_server.h"

#include "server_shared/server_storage.h"

namespace ServerShared
{
	[[nodiscard]] HiddenNsdServer::InitHashesAndTagsFn makeNsdClientHashesInit(ServerConfigStorage& configStorage);
	[[nodiscard]] HiddenNsdServer::UpdateHashesFn makeNsdClientHashesUpdater(
		ServerConfigStorage& configStorage,
		std::optional<uint32_t>& lastReadVersion
	);
	[[nodiscard]] HiddenNsdServer::OnTagConsumedFn makeNsdClientTagConsumedFn(
		ServerConfigStorage& configStorage,
		const std::vector<ServerConfigStorage::ConnectionIdx>& clientIds
	);
} // namespace ServerShared
