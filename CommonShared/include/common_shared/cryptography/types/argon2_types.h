// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include <cstdint>

#include "common_shared/cryptography/types/cipher_types.h"
#include "common_shared/cryptography/types/hash_types.h"
#include "common_shared/cryptography/utils/erasable_data.h"

namespace Cryptography
{
	constexpr std::size_t Argon2BlockSize = 1024;

	// nb_blocks must be at least 8 * nb_lanes and a multiple of 4 * nb_lanes
	constexpr std::uint32_t Argon2NbBlocks = 100000;
	static_assert(Argon2NbBlocks >= 8, "Argon2NbBlocks must have at least 8 blocks");
	static_assert(Argon2NbBlocks % 4 == 0, "Argon2NbBlocks must be a multiple of 4 blocks");

	constexpr std::size_t Argon2SaltSize = 16;

	using Argon2Salt = ByteSequence<ByteSequenceTag::Argon2Salt, Argon2SaltSize>;

	constexpr std::size_t Argon2KeySize = CipherKeySize;

	using Argon2Key = ByteSequence<ByteSequenceTag::Argon2Key, Argon2KeySize>;
} // namespace Cryptography
