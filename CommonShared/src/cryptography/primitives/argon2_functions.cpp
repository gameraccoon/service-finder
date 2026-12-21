// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "common_shared/cryptography/primitives/argon2_functions.h"

#include <algorithm>
#include <vector>

#include <monocypher.h>

#include "common_shared/debug/assert.h"

namespace Cryptography
{
	[[nodiscard]] bool deriveArgon2id(
		const std::span<const std::byte> password,
		const Argon2Salt& salt,
		std::uint32_t nbPasses,
		Argon2Key& outKey
	) noexcept
	{
		static_assert(sizeof(*password.data()) == sizeof(uint8_t), "Expected password to be a byte array");
		static_assert(sizeof(*salt.raw.data()) == sizeof(uint8_t), "Expected salt to be a byte array");
		static_assert(sizeof(*outKey.raw.data()) == sizeof(uint8_t), "Expected output key to be a byte array");
		static_assert(sizeof(salt.raw) == Argon2SaltSize, "Unexpected salt size");
		static_assert(sizeof(outKey.raw) == Argon2KeySize, "Unexpected output key size");
		static_assert(Argon2KeySize <= HASHLEN, "The derived key must fit into the hash output");
		assertFatalRelease(salt.raw.size() == Argon2SaltSize, "Unexpected salt size");
		assertFatalRelease(outKey.raw.size() == Argon2KeySize, "Unexpected output key size");
		assertFatalRelease(nbPasses >= 1, "Argon2 requires at least 1 pass");

		// the work area must be nb_blocks * 1024 bytes and aligned for 64-bit
		// integers; std::vector<std::uint64_t> satisfies both requirements.
		// It must live on the heap because 100 MB doesn't fit into a typical
		// 8 MB thread stack.
		std::vector<std::uint64_t> workArea(Argon2NbBlocks * Argon2BlockSize / sizeof(std::uint64_t));

		crypto_argon2_config config;
		config.algorithm = CRYPTO_ARGON2_ID;
		config.nb_blocks = Argon2NbBlocks;
		config.nb_passes = nbPasses;
		config.nb_lanes = 1;

		crypto_argon2_inputs inputs;
		inputs.pass = reinterpret_cast<const uint8_t*>(password.data());
		inputs.pass_size = static_cast<std::uint32_t>(password.size());
		inputs.salt = reinterpret_cast<const uint8_t*>(salt.raw.data());
		inputs.salt_size = static_cast<std::uint32_t>(salt.raw.size());

		std::array<std::byte, HASHLEN> hashBuffer;
		std::fill(hashBuffer.begin(), hashBuffer.end(), std::byte(0));

		crypto_argon2(
			reinterpret_cast<uint8_t*>(hashBuffer.data()),
			static_cast<std::uint32_t>(Argon2KeySize),
			workArea.data(),
			config,
			inputs,
			crypto_argon2_no_extras
		);

		std::copy_n(hashBuffer.begin(), Argon2KeySize, outKey.raw.begin());
		cryptoWipeRawData(hashBuffer);

		return true;
	}
} // namespace Cryptography
