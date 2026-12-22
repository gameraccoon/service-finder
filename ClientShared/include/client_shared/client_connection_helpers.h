// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include <string_view>

#include "client_shared/client_storage.h"

namespace ClientShared
{
	[[nodiscard]] ClientConfigStorage::ServerData deriveServerDataFromSharedSecret(std::string_view sharedSecret) noexcept;
} // namespace ClientShared
