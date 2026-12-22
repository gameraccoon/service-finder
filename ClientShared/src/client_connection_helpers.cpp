// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "client_shared/client_connection_helpers.h"

#include <utility>

#include "common_shared/cryptography/utils/secret_derivation.h"

namespace ClientShared
{
	ClientConfigStorage::ServerData deriveServerDataFromSharedSecret(const std::string_view sharedSecret) noexcept
	{
		ServiceFinder::Secrets::NsdCredentials credentials = ServiceFinder::Secrets::deriveNsdCredentials(sharedSecret);

		return ClientConfigStorage::ServerData{
			.identificationTagHash = std::move(credentials.identificationHash),
			.answerEncryptionKey = std::move(credentials.encryptionKey),
		};
	}
} // namespace ClientShared
