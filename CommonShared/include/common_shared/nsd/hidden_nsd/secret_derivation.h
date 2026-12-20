// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include <string_view>

#include "common_shared/cryptography/types/cipher_types.h"
#include "common_shared/cryptography/types/hash_types.h"

namespace ServiceFinder::Secrets
{
	struct NsdCredentials
	{
		Cryptography::HashResult identificationHash;
		Cryptography::CipherKey encryptionKey;
	};

	// Derives everything HiddenNsd needs from a user-provided shared secret.
	// Argon2 password stretching is intentionally out of scope for now, so this
	// uses BLAKE2b directly with domain-separation salts.
	NsdCredentials deriveNsdCredentials(std::string_view sharedSecret);
} // namespace ServiceFinder::Secrets
