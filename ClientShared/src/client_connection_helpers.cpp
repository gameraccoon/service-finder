// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "client_shared/client_connection_helpers.h"

#include <algorithm>
#include <span>

#include "common_shared/cryptography/primitives/hash_functions.h"

namespace ClientShared
{
	ClientConfigStorage::ServerId deriveServerIdFromName(const std::string_view serverName) noexcept
	{
		Cryptography::HashResult hash;
		Cryptography::hash_blake2b(std::as_bytes(std::span(serverName.data(), serverName.size())), hash);

		ClientConfigStorage::ServerId result{};
		std::copy_n(hash.raw.begin(), result.size(), result.begin());
		return result;
	}
} // namespace ClientShared
