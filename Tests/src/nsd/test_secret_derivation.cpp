// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "tests/helper_utils.h"
#include <gtest/gtest.h>

#include "common_shared/cryptography/utils/secret_derivation.h"

TEST(SecretDerivation, KnownSecret_ProducesExpectedCredentials)
{
	const ServiceFinder::Secrets::NsdCredentials credentials = ServiceFinder::Secrets::deriveNsdCredentials("service-finder test secret");

	EXPECT_EQ(credentials.identificationHash.raw, vectorToArray<64>(hexToBytes("7a1ee3c556169affa2f7f9d33238571d0422e79d1503a7e225fc8a704bef624757a00ef752ab023b55ebf55d3c3199afe1841d8fc13b9af281ff762c9e27f1d6")));
	EXPECT_EQ(credentials.encryptionKey.raw, vectorToArray<32>(hexToBytes("e98613cc7e2616451caa74e11f17766944354515af6a5d26c54feff4e79384b5")));
}

TEST(SecretDerivation, SameSecret_DeriveTwice_ProducesSameCredentials)
{
	const ServiceFinder::Secrets::NsdCredentials first = ServiceFinder::Secrets::deriveNsdCredentials("shared secret");
	const ServiceFinder::Secrets::NsdCredentials second = ServiceFinder::Secrets::deriveNsdCredentials("shared secret");

	EXPECT_EQ(first.identificationHash, second.identificationHash);
	EXPECT_EQ(first.encryptionKey, second.encryptionKey);
}

TEST(SecretDerivation, DifferentSecrets_Derive_ProducesDifferentCredentials)
{
	const ServiceFinder::Secrets::NsdCredentials first = ServiceFinder::Secrets::deriveNsdCredentials("secret one");
	const ServiceFinder::Secrets::NsdCredentials second = ServiceFinder::Secrets::deriveNsdCredentials("secret two");

	EXPECT_NE(first.identificationHash, second.identificationHash);
	EXPECT_NE(first.encryptionKey, second.encryptionKey);
}

TEST(SecretDerivation, DerivedIdentificationHashAndKey_AreDomainSeparated)
{
	const ServiceFinder::Secrets::NsdCredentials credentials = ServiceFinder::Secrets::deriveNsdCredentials("shared secret");

	ASSERT_LT(credentials.encryptionKey.raw.size(), credentials.identificationHash.raw.size());
	for (size_t i = 0; i < credentials.encryptionKey.raw.size(); ++i)
	{
		EXPECT_NE(credentials.encryptionKey.raw[i], credentials.identificationHash.raw[i]);
	}
}
