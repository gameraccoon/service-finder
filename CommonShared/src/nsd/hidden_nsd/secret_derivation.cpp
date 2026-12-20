// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "common_shared/nsd/hidden_nsd/secret_derivation.h"

#include <algorithm>
#include <array>
#include <span>
#include <utility>

#include "common_shared/cryptography/primitives/hash_functions.h"
#include "common_shared/cryptography/utils/identification_tags.h"

namespace ServiceFinder::Secrets
{
	namespace
	{
		constexpr std::string_view kIdentificationHashSalt = "service-finder hidden nsd identification hash salt v1";
		constexpr std::string_view kEncryptionKeySalt = "service-finder hidden nsd encryption key salt v1";

		std::span<const std::byte> asBytes(std::string_view text) noexcept
		{
			return std::as_bytes(std::span<const char>(text.data(), text.size()));
		}
	} // namespace

	NsdCredentials deriveNsdCredentials(const std::string_view sharedSecret)
	{
		Cryptography::HashResult masterHash;
		Cryptography::hash_blake2b(asBytes(sharedSecret), masterHash);

		Cryptography::HashResult identificationHash = Cryptography::IdentificationTagsUtils::generateIdentificationHash(
			masterHash,
			asBytes(kIdentificationHashSalt)
		);

		Cryptography::HashResult keyMaterial;
		Cryptography::HMAC_blake2b(masterHash, asBytes(kEncryptionKeySalt), keyMaterial);

		Cryptography::CipherKey encryptionKey;
		static_assert(Cryptography::HASHLEN >= Cryptography::CipherKeySize, "Hash output must be at least as large as the cipher key");
		std::copy_n(keyMaterial.raw.begin(), Cryptography::CipherKeySize, encryptionKey.raw.begin());

		return NsdCredentials{ std::move(identificationHash), std::move(encryptionKey) };
	}
} // namespace ServiceFinder::Secrets
