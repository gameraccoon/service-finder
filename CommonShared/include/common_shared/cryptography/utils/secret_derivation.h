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

	// Derives everything HiddenNsd needs from a user-provided shared secret:
	// an Argon2id stretch produces a master key, which becomes the encryption
	// key directly and is expanded into the identification hash via BLAKE2b.
	NsdCredentials deriveNsdCredentials(std::string_view sharedSecret);
} // namespace ServiceFinder::Secrets
