// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include <span>

#include "common_shared/cryptography/types/argon2_types.h"

namespace Cryptography
{
	[[nodiscard]] bool deriveArgon2id(
		const std::span<const std::byte> password,
		const Argon2Salt& salt,
		std::uint32_t nbPasses,
		Argon2Key& outKey
	) noexcept;
} // namespace Cryptography
