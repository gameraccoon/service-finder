// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "tests/helper_utils.h"
#include <gtest/gtest.h>

#include "client_shared/client_connection_helpers.h"

TEST(ClientConnectionHelpers, DeriveServerIdFromName_StableAndSpecific)
{
	const ClientConfigStorage::ServerId first = ClientShared::deriveServerIdFromName("my server");
	const ClientConfigStorage::ServerId sameName = ClientShared::deriveServerIdFromName("my server");
	const ClientConfigStorage::ServerId otherName = ClientShared::deriveServerIdFromName("other server");

	EXPECT_EQ(first, sameName);
	EXPECT_NE(first, otherName);
	EXPECT_FALSE(isAllZeroes(first));
}
