// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "common_shared/cryptography/utils/secret_derivation.h"

#include <algorithm>
#include <span>
#include <utility>

#include "common_shared/cryptography/primitives/argon2_functions.h"
#include "common_shared/cryptography/primitives/hash_functions.h"

namespace ServiceFinder::Secrets
{
	namespace
	{
		constexpr std::string_view kArgon2SaltText = "service-finder hidden nsd argon2 salt v1";
		constexpr std::string_view kIdentificationHashSalt = "service-finder hidden nsd identification hash salt v1";

		constexpr std::uint32_t kArgon2NbPasses = 3;

		std::span<const std::byte> asBytes(std::string_view text) noexcept
		{
			return std::as_bytes(std::span<const char>(text.data(), text.size()));
		}
	} // namespace

	NsdCredentials deriveNsdCredentials(const std::string_view sharedSecret)
	{
		// the salt must be exactly 16 bytes, so derive it from a readable constant
		Cryptography::HashResult saltHash;
		Cryptography::hash_blake2b(asBytes(kArgon2SaltText), saltHash);

		Cryptography::Argon2Salt salt;
		std::copy_n(saltHash.raw.begin(), Cryptography::Argon2SaltSize, salt.raw.begin());

		Cryptography::Argon2Key masterKey;
		// deriveArgon2id always succeeds for now; the bool is reserved for future error paths
		[[maybe_unused]] const bool derived = Cryptography::deriveArgon2id(asBytes(sharedSecret), salt, kArgon2NbPasses, masterKey);

		Cryptography::CipherKey encryptionKey;
		std::copy_n(masterKey.raw.begin(), Cryptography::CipherKeySize, encryptionKey.raw.begin());

		Cryptography::HashResult identificationHash;
		Cryptography::hashWithContext_blake2b(masterKey, asBytes(kIdentificationHashSalt), identificationHash);

		return NsdCredentials{ std::move(identificationHash), std::move(encryptionKey) };
	}
} // namespace ServiceFinder::Secrets
