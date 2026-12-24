// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <chrono>
#include <string_view>

#include "tests/helper_utils.h"
#include "tests/random_helpers.h"
#include <gtest/gtest.h>

#include "common_shared/cryptography/types/cipher_types.h"
#include "common_shared/cryptography/utils/identification_tags.h"

TEST(IdentificationTags, EmptyTagMap_Populate_ContainsTagsForThreePeriods)
{
	constexpr size_t PeriodSize = 16;
	Cryptography::IdentificationTagMap tagMap{ PeriodSize };

	std::vector<Cryptography::HashResult> clients;
	Cryptography::HashResult clientHash;
	fillWithTestRandomBytes(clientHash, getSessionRandomSeed());
	clients.push_back(clientHash.clone());
	tagMap.updateTagMap(clients, 0, 100);

	int count = 0;
	tagMap.forEachPayload([&count](auto /*tag*/) {
		++count;
	});
	EXPECT_EQ(16 * 3, count);
}

TEST(IdentificationTags, PopulatedTagMap_ConsumeTags_AllTagsFound)
{
	constexpr size_t PeriodSize = 16;
	Cryptography::IdentificationTagMap tagMap{ PeriodSize };
	std::vector<Cryptography::HashResult> clients;
	Cryptography::HashResult clientHash;
	fillWithTestRandomBytes(clientHash, getSessionRandomSeed());
	clients.push_back(clientHash.clone());
	tagMap.updateTagMap(clients, 0, 120);

	for (uint32_t periodIndex = 119; periodIndex <= 121; ++periodIndex)
	{
		for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
		{
			auto value = tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, periodIndex, indexInPeriod));
			ASSERT_TRUE(value.has_value());
			EXPECT_EQ(value->clientIndex, static_cast<uint32_t>(0));
			EXPECT_EQ(value->periodIndex, periodIndex);
			EXPECT_EQ(value->keyIndexInPeriod, indexInPeriod);
		}
	}
}

TEST(IdentificationTags, PopulatedTagMap_ConsumeTagsTwice_OnlyFirstConsumed)
{
	constexpr size_t PeriodSize = 16;
	Cryptography::IdentificationTagMap tagMap{ PeriodSize };
	std::vector<Cryptography::HashResult> clients;
	Cryptography::HashResult clientHash;
	fillWithTestRandomBytes(clientHash, getSessionRandomSeed());
	clients.push_back(clientHash.clone());
	tagMap.updateTagMap(clients, 0, 140);

	EXPECT_TRUE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, 140, 3)).has_value());
	EXPECT_FALSE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, 140, 3)).has_value());
	EXPECT_TRUE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, 139, 6)).has_value());
	EXPECT_FALSE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, 139, 6)).has_value());
	EXPECT_TRUE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, 141, 10)).has_value());
	EXPECT_FALSE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, 141, 10)).has_value());
}

TEST(IdentificationTags, PopulatedTagMap_ConsumeFromBeyondPopulatedPeriods_NotFound)
{
	constexpr size_t PeriodSize = 16;
	Cryptography::IdentificationTagMap tagMap{ PeriodSize };
	std::vector<Cryptography::HashResult> clients;
	Cryptography::HashResult clientHash;
	fillWithTestRandomBytes(clientHash, getSessionRandomSeed());
	clients.push_back(clientHash.clone());
	tagMap.updateTagMap(clients, 0, 160);

	EXPECT_FALSE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, 120, 10)).has_value());
	EXPECT_FALSE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, 158, 0)).has_value());
	EXPECT_FALSE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, 162, 4)).has_value());
	EXPECT_FALSE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, 160, 16)).has_value());
}

TEST(IdentificationTags, PopulatedTagMap_MovePeriodForwardByOneAndConsumeAll_OnlyCorrectPeriodsAreConsumed)
{
	constexpr size_t PeriodSize = 16;
	Cryptography::IdentificationTagMap tagMap{ PeriodSize };

	std::vector<Cryptography::HashResult> clients;
	Cryptography::HashResult clientHash;
	fillWithTestRandomBytes(clientHash, getSessionRandomSeed());
	clients.push_back(clientHash.clone());
	tagMap.updateTagMap(clients, 0, 180);

	tagMap.updateTagMap(clients, 180, 181);

	for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
	{
		EXPECT_FALSE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, 179, indexInPeriod)).has_value());
	}
	for (uint32_t periodIndex = 180; periodIndex <= 182; ++periodIndex)
	{
		for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
		{
			EXPECT_TRUE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, periodIndex, indexInPeriod)).has_value());
		}
	}
	for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
	{
		EXPECT_FALSE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, 183, indexInPeriod)).has_value());
	}
}

TEST(IdentificationTags, PopulatedTagMap_MovePeriodForwardByTwoAndConsumeAll_OnlyCorrectPeriodsAreConsumed)
{
	constexpr size_t PeriodSize = 16;
	Cryptography::IdentificationTagMap tagMap{ PeriodSize };

	std::vector<Cryptography::HashResult> clients;
	Cryptography::HashResult clientHash;
	fillWithTestRandomBytes(clientHash, getSessionRandomSeed());
	clients.push_back(clientHash.clone());
	tagMap.updateTagMap(clients, 0, 200);

	tagMap.updateTagMap(clients, 200, 202);

	for (uint32_t periodIndex = 199; periodIndex <= 200; ++periodIndex)
	{
		for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
		{
			EXPECT_FALSE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, periodIndex, indexInPeriod)).has_value());
		}
	}
	for (uint32_t periodIndex = 201; periodIndex <= 203; ++periodIndex)
	{
		for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
		{
			EXPECT_TRUE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, periodIndex, indexInPeriod)).has_value());
		}
	}
	for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
	{
		EXPECT_FALSE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, 204, indexInPeriod)).has_value());
	}
}

TEST(IdentificationTags, PopulatedTagMap_MovePeriodForwardByThreeAndConsumeAll_OnlyCorrectPeriodsAreConsumed)
{
	constexpr size_t PeriodSize = 16;
	Cryptography::IdentificationTagMap tagMap{ PeriodSize };

	std::vector<Cryptography::HashResult> clients;
	Cryptography::HashResult clientHash;
	fillWithTestRandomBytes(clientHash, getSessionRandomSeed());
	clients.push_back(clientHash.clone());
	tagMap.updateTagMap(clients, 0, 220);

	tagMap.updateTagMap(clients, 220, 223);

	for (uint32_t periodIndex = 219; periodIndex <= 221; ++periodIndex)
	{
		for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
		{
			EXPECT_FALSE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, periodIndex, indexInPeriod)).has_value());
		}
	}
	for (uint32_t periodIndex = 222; periodIndex <= 224; ++periodIndex)
	{
		for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
		{
			EXPECT_TRUE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, periodIndex, indexInPeriod)).has_value());
		}
	}
	for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
	{
		EXPECT_FALSE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, 225, indexInPeriod)).has_value());
	}
}

TEST(IdentificationTags, PopulatedTagMap_MovePeriodForwardByTenAndConsumeAll_OnlyCorrectPeriodsAreConsumed)
{
	constexpr size_t PeriodSize = 16;
	Cryptography::IdentificationTagMap tagMap{ PeriodSize };

	std::vector<Cryptography::HashResult> clients;
	Cryptography::HashResult clientHash;
	fillWithTestRandomBytes(clientHash, getSessionRandomSeed());
	clients.push_back(clientHash.clone());
	tagMap.updateTagMap(clients, 0, 240);

	tagMap.updateTagMap(clients, 240, 250);

	for (uint32_t periodIndex = 239; periodIndex <= 248; ++periodIndex)
	{
		for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
		{
			EXPECT_FALSE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, periodIndex, indexInPeriod)).has_value());
		}
	}
	for (uint32_t periodIndex = 249; periodIndex <= 251; ++periodIndex)
	{
		for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
		{
			EXPECT_TRUE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, periodIndex, indexInPeriod)).has_value());
		}
	}
	for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
	{
		EXPECT_FALSE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, 252, indexInPeriod)).has_value());
	}
}

TEST(IdentificationTags, PopulatedTagMap_MovePeriodBackwardByOneAndConsumeAll_PeriodDoesNotChange)
{
	constexpr size_t PeriodSize = 16;
	Cryptography::IdentificationTagMap tagMap{ PeriodSize };

	std::vector<Cryptography::HashResult> clients;
	Cryptography::HashResult clientHash;
	fillWithTestRandomBytes(clientHash, getSessionRandomSeed());
	clients.push_back(clientHash.clone());
	tagMap.updateTagMap(clients, 0, 260);

	tagMap.updateTagMap(clients, 260, 259);

	for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
	{
		EXPECT_FALSE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, 258, indexInPeriod)).has_value());
	}
	for (uint32_t periodIndex = 259; periodIndex <= 261; ++periodIndex)
	{
		for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
		{
			EXPECT_TRUE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, periodIndex, indexInPeriod)).has_value());
		}
	}
	for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
	{
		EXPECT_FALSE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, 262, indexInPeriod)).has_value());
	}
}

TEST(IdentificationTags, PopulatedTagMap_MovePeriodBackwardByTwoAndConsumeAll_PeriodDoesNotChange)
{
	constexpr size_t PeriodSize = 16;
	Cryptography::IdentificationTagMap tagMap{ PeriodSize };

	std::vector<Cryptography::HashResult> clients;
	Cryptography::HashResult clientHash;
	fillWithTestRandomBytes(clientHash, getSessionRandomSeed());
	clients.push_back(clientHash.clone());
	tagMap.updateTagMap(clients, 0, 280);

	tagMap.updateTagMap(clients, 280, 278);

	for (uint32_t periodIndex = 277; periodIndex <= 278; ++periodIndex)
	{
		for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
		{
			EXPECT_FALSE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, periodIndex, indexInPeriod)).has_value());
		}
	}
	for (uint32_t periodIndex = 279; periodIndex <= 281; ++periodIndex)
	{
		for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
		{
			EXPECT_TRUE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, periodIndex, indexInPeriod)).has_value());
		}
	}
	for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
	{
		EXPECT_FALSE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, 282, indexInPeriod)).has_value());
	}
}

TEST(IdentificationTags, PopulatedTagMap_ResetPeriodBackwardByThreeAndConsumeAll_OnlyTheNewPeriodConsumed)
{
	constexpr size_t PeriodSize = 16;
	Cryptography::IdentificationTagMap tagMap{ PeriodSize };

	std::vector<Cryptography::HashResult> clients;
	Cryptography::HashResult clientHash;
	fillWithTestRandomBytes(clientHash, getSessionRandomSeed());
	clients.push_back(clientHash.clone());
	tagMap.updateTagMap(clients, 0, 300);

	tagMap.updateTagMap(clients, 0, 297);

	for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
	{
		EXPECT_FALSE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, 295, indexInPeriod)).has_value());
	}
	for (uint32_t periodIndex = 296; periodIndex <= 298; ++periodIndex)
	{
		for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
		{
			EXPECT_TRUE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, periodIndex, indexInPeriod)).has_value());
		}
	}
	for (uint32_t periodIndex = 299; periodIndex <= 301; ++periodIndex)
	{
		for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
		{
			EXPECT_FALSE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, periodIndex, indexInPeriod)).has_value());
		}
	}
}

TEST(IdentificationTags, PartiallyConsumedPopulatedTagMap_MovePeriodForwardByOneAndConsumeAll_AlreadyConsumedRecordsDoNotExist)
{
	constexpr size_t PeriodSize = 16;
	Cryptography::IdentificationTagMap tagMap{ PeriodSize };

	std::vector<Cryptography::HashResult> clients;
	Cryptography::HashResult clientHash;
	fillWithTestRandomBytes(clientHash, getSessionRandomSeed());
	clients.push_back(clientHash.clone());
	std::array<size_t, 3> consumedInPeriod = { 8, 11, 3 };
	tagMap.updateTagMap(clients, 0, 320);

	for (size_t i = 0; i < 3; ++i)
	{
		for (uint32_t indexInPeriod = 0; indexInPeriod < consumedInPeriod[i]; ++indexInPeriod)
		{
			EXPECT_TRUE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, static_cast<uint32_t>(319 + i), indexInPeriod)).has_value());
		}
	}

	tagMap.updateTagMap(clients, 320, 321);

	for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
	{
		EXPECT_FALSE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, 319, indexInPeriod)).has_value());
	}
	// we skip i == 0 (period 319), since that one is gone and this fact is checked above
	for (size_t i = 1; i < 3; ++i)
	{
		for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
		{
			EXPECT_EQ(indexInPeriod >= consumedInPeriod[i], tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, static_cast<uint32_t>(319 + i), indexInPeriod)).has_value());
		}
	}
	// this is the completely new period
	for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
	{
		EXPECT_TRUE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, 322, indexInPeriod)).has_value());
	}
	for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
	{
		EXPECT_FALSE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, 323, indexInPeriod)).has_value());
	}
}

TEST(IdentificationTags, TagMapPopulatedForTwoClients_ConsumeTags_TagsReturnCorrectClientIndex)
{
	constexpr size_t PeriodSize = 16;
	Cryptography::IdentificationTagMap tagMap{ PeriodSize };
	std::vector<Cryptography::HashResult> clients;
	Cryptography::HashResult clientHash1;
	fillWithTestRandomBytes(clientHash1, getSessionRandomSeed());
	clients.push_back(clientHash1.clone());
	Cryptography::HashResult clientHash2;
	fillWithTestRandomBytes(clientHash2, getSessionRandomSeed() + 1);
	clients.push_back(clientHash2.clone());
	tagMap.updateTagMap(clients, 0, 340);

	for (uint32_t periodIndex = 339; periodIndex <= 341; ++periodIndex)
	{
		for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
		{
			auto value1 = tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash1, periodIndex, indexInPeriod));
			ASSERT_TRUE(value1.has_value());
			EXPECT_EQ(value1->clientIndex, static_cast<uint32_t>(0));
			EXPECT_EQ(value1->periodIndex, periodIndex);
			EXPECT_EQ(value1->keyIndexInPeriod, indexInPeriod);

			auto value2 = tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash2, periodIndex, indexInPeriod));
			ASSERT_TRUE(value2.has_value());
			EXPECT_EQ(value2->clientIndex, static_cast<uint32_t>(1));
			EXPECT_EQ(value2->periodIndex, periodIndex);
			EXPECT_EQ(value2->keyIndexInPeriod, indexInPeriod);
		}
	}
}

TEST(IdentificationTags, TagMapPopulatedForTwoClients_MoveForwardByOneAndConsumeTags_OnlyCorrectPeriodsConsumed)
{
	constexpr size_t PeriodSize = 16;
	Cryptography::IdentificationTagMap tagMap{ PeriodSize };
	std::vector<Cryptography::HashResult> clients;
	Cryptography::HashResult clientHash1;
	fillWithTestRandomBytes(clientHash1, getSessionRandomSeed());
	clients.push_back(clientHash1.clone());
	Cryptography::HashResult clientHash2;
	fillWithTestRandomBytes(clientHash2, getSessionRandomSeed() + 1);
	clients.push_back(clientHash2.clone());
	tagMap.updateTagMap(clients, 0, 360);

	tagMap.updateTagMap(clients, 360, 361);

	for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
	{
		EXPECT_FALSE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash1, 359, indexInPeriod)).has_value());
		EXPECT_FALSE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash2, 359, indexInPeriod)).has_value());
	}
	for (uint32_t periodIndex = 360; periodIndex <= 362; ++periodIndex)
	{
		for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
		{
			auto value1 = tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash1, periodIndex, indexInPeriod));
			ASSERT_TRUE(value1.has_value());
			EXPECT_EQ(value1->clientIndex, static_cast<uint32_t>(0));
			EXPECT_EQ(value1->periodIndex, periodIndex);
			EXPECT_EQ(value1->keyIndexInPeriod, indexInPeriod);

			auto value2 = tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash2, periodIndex, indexInPeriod));
			ASSERT_TRUE(value2.has_value());
			EXPECT_EQ(value2->clientIndex, static_cast<uint32_t>(1));
			EXPECT_EQ(value2->periodIndex, periodIndex);
			EXPECT_EQ(value2->keyIndexInPeriod, indexInPeriod);
		}
	}
	for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
	{
		EXPECT_FALSE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash1, 363, indexInPeriod)).has_value());
		EXPECT_FALSE(tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash2, 363, indexInPeriod)).has_value());
	}
}

TEST(IdentificationTags, TagMapPopulatedForOneClients_AddOneClientTagsAndConsumeTags_BothClientTagsExist)
{
	constexpr size_t PeriodSize = 16;
	Cryptography::IdentificationTagMap tagMap{ PeriodSize };
	std::vector<Cryptography::HashResult> clients;
	Cryptography::HashResult clientHash1;
	fillWithTestRandomBytes(clientHash1, getSessionRandomSeed());
	clients.push_back(clientHash1.clone());
	tagMap.updateTagMap(clients, 0, 380);

	Cryptography::HashResult clientHash2;
	fillWithTestRandomBytes(clientHash2, getSessionRandomSeed() + 1);
	clients.push_back(clientHash2.clone());
	const std::array<uint32_t, 3> noConsumedTagIndexes = { 0, 0, 0 };
	tagMap.appendOneClientTagsForPeriods(clientHash2, 1, 379, 381, noConsumedTagIndexes);

	for (uint32_t periodIndex = 379; periodIndex <= 381; ++periodIndex)
	{
		for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
		{
			auto value1 = tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash1, periodIndex, indexInPeriod));
			ASSERT_TRUE(value1.has_value());
			EXPECT_EQ(value1->clientIndex, static_cast<uint32_t>(0));
			EXPECT_EQ(value1->periodIndex, periodIndex);
			EXPECT_EQ(value1->keyIndexInPeriod, indexInPeriod);

			auto value2 = tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash2, periodIndex, indexInPeriod));
			ASSERT_TRUE(value2.has_value());
			EXPECT_EQ(value2->clientIndex, static_cast<uint32_t>(1));
			EXPECT_EQ(value2->periodIndex, periodIndex);
			EXPECT_EQ(value2->keyIndexInPeriod, indexInPeriod);
		}
	}
}

TEST(IdentificationTags, AppendOneClientTags_WithConsumedIndexes_OnlyUnconsumedTagsExist)
{
	constexpr size_t PeriodSize = 16;
	constexpr uint32_t FirstPeriod = 500;
	Cryptography::IdentificationTagMap tagMap{ PeriodSize };
	Cryptography::HashResult clientHash;
	fillWithTestRandomBytes(clientHash, getSessionRandomSeed());

	// values are "first unconsumed index" for periods first, first + 1 and first + 2 respectively
	const std::array<uint32_t, 3> firstUnconsumedIndexes = { 3, 8, 15 };
	tagMap.appendOneClientTagsForPeriods(clientHash, 0, FirstPeriod, FirstPeriod + 2, firstUnconsumedIndexes);

	for (uint32_t periodOffset = 0; periodOffset < firstUnconsumedIndexes.size(); ++periodOffset)
	{
		const uint32_t periodIndex = FirstPeriod + periodOffset;
		const uint32_t firstUnconsumedIndex = firstUnconsumedIndexes[periodOffset];
		for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
		{
			const std::optional<Cryptography::IdentificationTagMap::TagPayload> payload = tagMap.consumeTag(
				Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, periodIndex, indexInPeriod)
			);

			EXPECT_EQ(indexInPeriod >= firstUnconsumedIndex, payload.has_value()) << "period " << periodIndex << ", index " << indexInPeriod;
			if (payload.has_value())
			{
				EXPECT_EQ(payload->clientIndex, 0u);
				EXPECT_EQ(payload->periodIndex, periodIndex);
				EXPECT_EQ(payload->keyIndexInPeriod, indexInPeriod);
			}
		}
	}
}

TEST(IdentificationTags, ProcessClientModificationRequests_NewClientAddedDuringPeriodAdvance_PopulatesTagsForAllPeriods)
{
	constexpr size_t PeriodSize = 16;
	constexpr int32_t LastPeriod = 500;
	Cryptography::IdentificationTagMap tagMap{ PeriodSize };

	std::vector<Cryptography::HashResult> clients;
	Cryptography::HashResult existingClientHash;
	fillWithTestRandomBytes(existingClientHash, getSessionRandomSeed());
	clients.push_back(existingClientHash.clone());
	tagMap.updateTagMap(clients, 0, LastPeriod);

	Cryptography::HashResult newClientHash;
	fillWithTestRandomBytes(newClientHash, getSessionRandomSeed() + 1);
	clients.push_back(newClientHash.clone());

	// new client is added at the same moment when the period moves forward by one
	const int32_t currentPeriod = LastPeriod + 1;
	Cryptography::IdentificationTagsUtils::processClientModificationRequests(clients, tagMap, LastPeriod, currentPeriod, 1, {});
	tagMap.updateTagMap(clients, LastPeriod, currentPeriod);

	for (int32_t periodIndex = LastPeriod; periodIndex <= currentPeriod + 1; ++periodIndex)
	{
		for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
		{
			const std::optional<Cryptography::IdentificationTagMap::TagPayload> payload = tagMap.consumeTag(
				Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(newClientHash, static_cast<uint32_t>(periodIndex), indexInPeriod)
			);

			ASSERT_TRUE(payload.has_value()) << "period " << periodIndex << ", index " << indexInPeriod;
			EXPECT_EQ(payload->clientIndex, 1u);
			EXPECT_EQ(payload->periodIndex, static_cast<uint32_t>(periodIndex));
			EXPECT_EQ(payload->keyIndexInPeriod, indexInPeriod);
		}
	}
}

TEST(IdentificationTags, TagMapPopulatedForTwoClients_RemoveOneClientTagsAndConsumeTags_OnlyTagsFromRemainingClientExist)
{
	constexpr size_t PeriodSize = 16;
	Cryptography::IdentificationTagMap tagMap{ PeriodSize };
	std::vector<Cryptography::HashResult> clients;
	Cryptography::HashResult clientHash1;
	fillWithTestRandomBytes(clientHash1, getSessionRandomSeed());
	clients.push_back(clientHash1.clone());
	Cryptography::HashResult clientHash2;
	fillWithTestRandomBytes(clientHash2, getSessionRandomSeed() + 1);
	clients.push_back(clientHash2.clone());
	tagMap.updateTagMap(clients, 0, 400);

	tagMap.removeClientTags(0);

	for (uint32_t periodIndex = 399; periodIndex <= 401; ++periodIndex)
	{
		for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
		{
			auto value1 = tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash1, periodIndex, indexInPeriod));
			EXPECT_FALSE(value1.has_value());

			auto value2 = tagMap.consumeTag(Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash2, periodIndex, indexInPeriod));
			ASSERT_TRUE(value2.has_value());
			EXPECT_EQ(value2->clientIndex, static_cast<uint32_t>(1));
			EXPECT_EQ(value2->periodIndex, periodIndex);
			EXPECT_EQ(value2->keyIndexInPeriod, indexInPeriod);
		}
	}
}

TEST(IdentificationTags, HandshakeHash_PopulateIdentificationHashes_HashesMatchReferenceValues)
{
	constexpr std::string_view nsdIdTagSalt = "nsd identification tag salt v1";
	constexpr std::string_view encryptedRequestIdTagSalt = "encrypted request identification tag salt v1";

	Cryptography::HashResult handshakeHash;
	vectorToArray(hexToBytes("97f087d31d0e863e9e8eae308be7c8460118f11aceb435091d179c7039a2d5fc679c432f0ee39af9f0e0240575b8632394a7206305ab2c199b80e0ddb14eb924"), handshakeHash.raw);

	assertSpansEqual(hexToBytes("fb13ea50c7fee19e4c8bdc8fe1c4d899879d658d9b41e43e22123b563eea5091adf191ab28f2ab5b727327c7459241ec516cbb7e6971712e2d98efe25022a2a7"), Cryptography::IdentificationTagsUtils::generateIdentificationHash(handshakeHash, std::as_bytes(std::span(nsdIdTagSalt))));
	assertSpansEqual(hexToBytes("7383cb2e5382aaaf355e8efef01d4d98dcb914e2f20b93c0aa999041ffe848964a0d4d9bd3498e981288e550409bf9f43e06f58293a1b41d9f54f6de71988d92"), Cryptography::IdentificationTagsUtils::generateIdentificationHash(handshakeHash, std::as_bytes(std::span(encryptedRequestIdTagSalt))));
	// domain separation: different salt strings must produce different hashes
	EXPECT_NE(
		Cryptography::IdentificationTagsUtils::generateIdentificationHash(handshakeHash, std::as_bytes(std::span(nsdIdTagSalt))),
		Cryptography::IdentificationTagsUtils::generateIdentificationHash(handshakeHash, std::as_bytes(std::span(encryptedRequestIdTagSalt)))
	);
}

TEST(IdentificationTags, HandshakeHash_GenerateSingleTagForPeriod_TagsMatchRustReferenceValues)
{
	Cryptography::HashResult identificationHash;
	vectorToArray(hexToBytes("050eca46d4b39a92899fdef2c47b53a10f148e0421aa30d4a1de0ac073b5f4313949f389a2614a200c7edc73f47810d2e8b36e928bba2d4a758791f7e07fbcd8"), identificationHash.raw);
	EXPECT_EQ(uint64_t(0x366D3E119EF95E5A), Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(identificationHash, 10, 100));
	EXPECT_EQ(uint64_t(0x8914424BEF1ACBB0), Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(identificationHash, 11, 100));
	EXPECT_EQ(uint64_t(0x7A941E7EBAAA6531), Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(identificationHash, 11, 101));
	EXPECT_EQ(uint64_t(0x18DA05AB3A7096F9), Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(identificationHash, 10, 101));
}

TEST(IdentificationTags, ApplyPendingRemovals_NoClientsToRemove_ChangesNothing)
{
	constexpr size_t PeriodSize = 16;
	constexpr uint32_t Period = 700;
	Cryptography::IdentificationTagMap tagMap{ PeriodSize };
	const std::array<uint32_t, 3> noConsumedTagIndexes = { 0, 0, 0 };

	Cryptography::HashResult clientHash;
	fillWithTestRandomBytes(clientHash, getSessionRandomSeed());
	tagMap.appendOneClientTagsForPeriods(clientHash, 0, Period, Period + 2, noConsumedTagIndexes);

	std::vector<Cryptography::HashResult> clientHashes;
	clientHashes.push_back(clientHash.clone());
	std::vector<uint32_t> clientIds = { 42 };

	std::vector<size_t> clientsToRemove;
	std::vector<Cryptography::CipherKey> clientEncryptionKeys(clientHashes.size());
	std::vector<uint16_t> clientPorts(1, 0);
	Cryptography::IdentificationTagsUtils::applyPendingRemovals(clientHashes, clientEncryptionKeys, clientIds, clientPorts, tagMap, std::move(clientsToRemove));

	ASSERT_EQ(clientHashes.size(), size_t{ 1 });
	ASSERT_EQ(clientEncryptionKeys.size(), size_t{ 1 });
	ASSERT_EQ(clientIds.size(), size_t{ 1 });
	EXPECT_EQ(clientIds[0], 42u);
	EXPECT_TRUE(clientsToRemove.empty());

	const std::optional<Cryptography::IdentificationTagMap::TagPayload> payload = tagMap.consumeTag(
		Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, Period, 0)
	);
	ASSERT_TRUE(payload.has_value());
	EXPECT_EQ(payload->clientIndex, 0u);
}

TEST(IdentificationTags, ApplyPendingRemovals_RemoveMiddleClient_CompactsDataAndRemapsTagIndexes)
{
	constexpr size_t PeriodSize = 16;
	constexpr uint32_t FirstPeriod = 800;
	Cryptography::IdentificationTagMap tagMap{ PeriodSize };
	const std::array<uint32_t, 3> noConsumedTagIndexes = { 0, 0, 0 };

	std::vector<Cryptography::HashResult> clientHashes;
	std::vector<uint32_t> clientIds;
	for (uint32_t clientIdx = 0; clientIdx < 3; ++clientIdx)
	{
		Cryptography::HashResult clientHash;
		fillWithTestRandomBytes(clientHash, getSessionRandomSeed() + clientIdx);
		tagMap.appendOneClientTagsForPeriods(clientHash, clientIdx, FirstPeriod, FirstPeriod + 2, noConsumedTagIndexes);
		clientHashes.push_back(clientHash.clone());
		clientIds.push_back(10 * (clientIdx + 1));
	}

	const Cryptography::HashResult firstClientHash = clientHashes[0].clone();
	const Cryptography::HashResult removedClientHash = clientHashes[1].clone();
	const Cryptography::HashResult lastClientHash = clientHashes[2].clone();

	// this is what the production code does before compacting the vectors
	tagMap.removeClientTags(1);

	std::vector<size_t> clientsToRemove = { 1 };
	std::vector<Cryptography::CipherKey> clientEncryptionKeys(clientHashes.size());
	std::vector<uint16_t> clientPorts(3, 0);
	Cryptography::IdentificationTagsUtils::applyPendingRemovals(clientHashes, clientEncryptionKeys, clientIds, clientPorts, tagMap, std::move(clientsToRemove));

	ASSERT_EQ(clientHashes.size(), size_t{ 2 });
	ASSERT_EQ(clientEncryptionKeys.size(), size_t{ 2 });
	ASSERT_EQ(clientIds.size(), size_t{ 2 });
	EXPECT_EQ(clientIds[0], 10u);
	EXPECT_EQ(clientIds[1], 30u);
	EXPECT_TRUE(clientsToRemove.empty());

	for (uint32_t periodIndex = FirstPeriod; periodIndex <= FirstPeriod + 2; ++periodIndex)
	{
		for (uint32_t indexInPeriod = 0; indexInPeriod < PeriodSize; ++indexInPeriod)
		{
			const std::optional<Cryptography::IdentificationTagMap::TagPayload> firstPayload = tagMap.consumeTag(
				Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(firstClientHash, periodIndex, indexInPeriod)
			);
			ASSERT_TRUE(firstPayload.has_value());
			EXPECT_EQ(firstPayload->clientIndex, 0u);

			const std::optional<Cryptography::IdentificationTagMap::TagPayload> lastPayload = tagMap.consumeTag(
				Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(lastClientHash, periodIndex, indexInPeriod)
			);
			ASSERT_TRUE(lastPayload.has_value());
			EXPECT_EQ(lastPayload->clientIndex, 1u);

			const std::optional<Cryptography::IdentificationTagMap::TagPayload> removedPayload = tagMap.consumeTag(
				Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(removedClientHash, periodIndex, indexInPeriod)
			);
			EXPECT_FALSE(removedPayload.has_value());
		}
	}
}

TEST(IdentificationTags, ApplyPendingRemovals_RemoveMultipleUnorderedClients_RemapsRemainingClients)
{
	constexpr size_t PeriodSize = 16;
	constexpr uint32_t Period = 900;
	Cryptography::IdentificationTagMap tagMap{ PeriodSize };
	const std::array<uint32_t, 3> noConsumedTagIndexes = { 0, 0, 0 };

	std::vector<Cryptography::HashResult> clientHashes;
	std::vector<uint32_t> clientIds;
	for (uint32_t clientIdx = 0; clientIdx < 4; ++clientIdx)
	{
		Cryptography::HashResult clientHash;
		fillWithTestRandomBytes(clientHash, getSessionRandomSeed() + clientIdx);
		tagMap.appendOneClientTagsForPeriods(clientHash, clientIdx, Period, Period + 2, noConsumedTagIndexes);
		clientHashes.push_back(clientHash.clone());
		clientIds.push_back(clientIdx);
	}

	const Cryptography::HashResult secondClientHash = clientHashes[1].clone();
	const Cryptography::HashResult fourthClientHash = clientHashes[3].clone();

	tagMap.removeClientTags(0);
	tagMap.removeClientTags(2);

	// the list is intentionally not sorted, the function has to sort it itself
	std::vector<size_t> clientsToRemove = { 2, 0 };
	std::vector<Cryptography::CipherKey> clientEncryptionKeys(clientHashes.size());
	std::vector<uint16_t> clientPorts(4, 0);
	Cryptography::IdentificationTagsUtils::applyPendingRemovals(clientHashes, clientEncryptionKeys, clientIds, clientPorts, tagMap, std::move(clientsToRemove));

	ASSERT_EQ(clientHashes.size(), size_t{ 2 });
	ASSERT_EQ(clientEncryptionKeys.size(), size_t{ 2 });
	ASSERT_EQ(clientIds.size(), size_t{ 2 });
	EXPECT_EQ(clientIds[0], 1u);
	EXPECT_EQ(clientIds[1], 3u);
	EXPECT_TRUE(clientsToRemove.empty());

	const std::optional<Cryptography::IdentificationTagMap::TagPayload> secondPayload = tagMap.consumeTag(
		Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(secondClientHash, Period, 0)
	);
	ASSERT_TRUE(secondPayload.has_value());
	EXPECT_EQ(secondPayload->clientIndex, 0u);

	const std::optional<Cryptography::IdentificationTagMap::TagPayload> fourthPayload = tagMap.consumeTag(
		Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(fourthClientHash, Period, 0)
	);
	ASSERT_TRUE(fourthPayload.has_value());
	EXPECT_EQ(fourthPayload->clientIndex, 1u);
}

TEST(IdentificationTags, AppendOneClientTags_WhenFirstUnconsumedIndexAtPeriodLimit_GeneratesSlidingWindowTags)
{
	constexpr uint32_t TagsPerPeriod = 256;
	constexpr uint32_t FirstPeriod = 900;
	Cryptography::IdentificationTagMap tagMap{ TagsPerPeriod };
	Cryptography::HashResult clientHash;
	fillWithTestRandomBytes(clientHash, getSessionRandomSeed());

	// clients keep increasing their tag indices within a period, so once the consumed
	// index reaches the period limit, the server has to generate a window ahead of it
	const std::array<uint32_t, 3> firstUnconsumedIndexes = { 0, TagsPerPeriod, 0 };
	tagMap.appendOneClientTagsForPeriods(clientHash, 0, FirstPeriod, FirstPeriod + 2, firstUnconsumedIndexes);

	const auto generateTag = [&clientHash](uint32_t indexInPeriod) {
		return Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, FirstPeriod + 1, indexInPeriod);
	};

	EXPECT_FALSE(tagMap.consumeTag(generateTag(TagsPerPeriod - 1)).has_value());
	for (uint32_t indexInPeriod = TagsPerPeriod; indexInPeriod < TagsPerPeriod * 2; ++indexInPeriod)
	{
		const std::optional<Cryptography::IdentificationTagMap::TagPayload> payload = tagMap.consumeTag(generateTag(indexInPeriod));
		ASSERT_TRUE(payload.has_value()) << "server has no tag for index " << indexInPeriod << " in an exhausted period";
		EXPECT_EQ(payload->clientIndex, 0u);
		EXPECT_EQ(payload->periodIndex, uint32_t(FirstPeriod + 1));
		EXPECT_EQ(payload->keyIndexInPeriod, indexInPeriod);
	}
	EXPECT_FALSE(tagMap.consumeTag(generateTag(TagsPerPeriod * 2)).has_value());
}

TEST(IdentificationTags, IsValidTagsPerPeriod_ValidatesBoundsAndDivisibility)
{
	constexpr size_t kTagsPerHashBlock = Cryptography::IdentificationTagMap::kTagsPerHashBlock;
	constexpr size_t kMaxTagsPerPeriod = Cryptography::IdentificationTagMap::kMaxTagsPerPeriod;

	EXPECT_TRUE(Cryptography::IdentificationTagMap::isValidTagsPerPeriod(kTagsPerHashBlock));
	EXPECT_TRUE(Cryptography::IdentificationTagMap::isValidTagsPerPeriod(kTagsPerHashBlock * 2));
	EXPECT_TRUE(Cryptography::IdentificationTagMap::isValidTagsPerPeriod(1024));
	EXPECT_TRUE(Cryptography::IdentificationTagMap::isValidTagsPerPeriod(kMaxTagsPerPeriod));

	EXPECT_FALSE(Cryptography::IdentificationTagMap::isValidTagsPerPeriod(0));
	EXPECT_FALSE(Cryptography::IdentificationTagMap::isValidTagsPerPeriod(1));
	EXPECT_FALSE(Cryptography::IdentificationTagMap::isValidTagsPerPeriod(7));
	EXPECT_FALSE(Cryptography::IdentificationTagMap::isValidTagsPerPeriod(1025));
	EXPECT_FALSE(Cryptography::IdentificationTagMap::isValidTagsPerPeriod(kMaxTagsPerPeriod + kTagsPerHashBlock));
	EXPECT_FALSE(Cryptography::IdentificationTagMap::isValidTagsPerPeriod(kMaxTagsPerPeriod + 1));
}

TEST(IdentificationTags, AppendOneClientTags_CustomWindow1024_GeneratesAndConsumesExpectedTags)
{
	constexpr size_t TagsPerPeriod = 1024;
	constexpr uint32_t FirstPeriod = 900;
	Cryptography::IdentificationTagMap tagMap{ TagsPerPeriod };
	Cryptography::HashResult clientHash;
	fillWithTestRandomBytes(clientHash, getSessionRandomSeed());

	const std::array<uint32_t, 1> firstUnconsumedIndexes{ 0 };
	tagMap.appendOneClientTagsForPeriods(clientHash, 0, FirstPeriod, FirstPeriod, firstUnconsumedIndexes);

	const std::optional<Cryptography::IdentificationTagMap::TagPayload> firstPayload = tagMap.consumeTag(
		Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, FirstPeriod, 0)
	);
	ASSERT_TRUE(firstPayload.has_value());
	EXPECT_EQ(firstPayload->clientIndex, 0u);
	EXPECT_EQ(firstPayload->periodIndex, FirstPeriod);
	EXPECT_EQ(firstPayload->keyIndexInPeriod, 0u);

	const std::optional<Cryptography::IdentificationTagMap::TagPayload> lastPayload = tagMap.consumeTag(
		Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, FirstPeriod, static_cast<uint32_t>(TagsPerPeriod) - 1)
	);
	ASSERT_TRUE(lastPayload.has_value());
	EXPECT_EQ(lastPayload->clientIndex, 0u);
	EXPECT_EQ(lastPayload->periodIndex, FirstPeriod);
	EXPECT_EQ(lastPayload->keyIndexInPeriod, TagsPerPeriod - 1);

	const std::optional<Cryptography::IdentificationTagMap::TagPayload> beyondWindowPayload = tagMap.consumeTag(
		Cryptography::IdentificationTagsUtils::generateSingleIdentificationTag(clientHash, FirstPeriod, static_cast<uint32_t>(TagsPerPeriod))
	);
	EXPECT_FALSE(beyondWindowPayload.has_value());
}

TEST(IdentificationTags, GetCurrentDayIndex_ReturnsCurrentDaysSinceEpoch)
{
	const auto currentDayIndex = [] {
		return static_cast<int32_t>(std::chrono::duration_cast<std::chrono::days>(std::chrono::system_clock::now().time_since_epoch()).count());
	};

	const int32_t before = currentDayIndex();
	const int32_t result = Cryptography::IdentificationTagsUtils::getCurrentDayIndex();
	const int32_t after = currentDayIndex();

	EXPECT_GE(result, before);
	EXPECT_LE(result, after);
}
