// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <gtest/gtest.h>

#include "common_shared/cryptography/utils/secret_derivation.h"

#include "client_shared/client_connection_helpers.h"

TEST(ClientConnectionHelpers, DeriveServerDataFromSharedSecret_StableAndSpecific)
{
	const ClientConfigStorage::ServerData first = ClientShared::deriveServerDataFromSharedSecret("my secret");
	const ClientConfigStorage::ServerData sameSecret = ClientShared::deriveServerDataFromSharedSecret("my secret");
	const ClientConfigStorage::ServerData otherSecret = ClientShared::deriveServerDataFromSharedSecret("other secret");

	EXPECT_EQ(first.identificationTagHash, sameSecret.identificationTagHash);
	EXPECT_EQ(first.answerEncryptionKey, sameSecret.answerEncryptionKey);
	EXPECT_NE(first.identificationTagHash, otherSecret.identificationTagHash);
	EXPECT_NE(first.answerEncryptionKey, otherSecret.answerEncryptionKey);

	const ServiceFinder::Secrets::NsdCredentials expected = ServiceFinder::Secrets::deriveNsdCredentials("my secret");
	EXPECT_EQ(first.identificationTagHash, expected.identificationHash);
	EXPECT_EQ(first.answerEncryptionKey, expected.encryptionKey);
}
