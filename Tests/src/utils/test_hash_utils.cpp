// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <array>
#include <cstdint>

#include <gtest/gtest.h>

#include "common_shared/hash_utils.h"

TEST(HashUtils, EmptyIntegralSpan_HashSpan_ReturnsZero)
{
	EXPECT_EQ(Hash::hashSpan(std::span<const uint8_t>{}), 0u);
	EXPECT_EQ(Hash::hashSpan(std::span<const uint64_t>{}), 0u);
}

TEST(HashUtils, EmptyByteSpan_HashSpan_ReturnsZero)
{
	EXPECT_EQ(Hash::hashSpan(std::span<const std::byte>{}), 0u);
}

TEST(HashUtils, SameIntegralData_HashSpan_ReturnsSameHash)
{
	const std::array<uint16_t, 4> data = { 1, 2, 3, 4 };

	EXPECT_EQ(Hash::hashSpan<uint16_t>(data), Hash::hashSpan<uint16_t>(data));
}

TEST(HashUtils, SameByteData_HashSpan_ReturnsSameHash)
{
	const std::array<std::byte, 4> data = { std::byte{ 1 }, std::byte{ 2 }, std::byte{ 3 }, std::byte{ 4 } };

	EXPECT_EQ(Hash::hashSpan(std::span<const std::byte>(data)), Hash::hashSpan(std::span<const std::byte>(data)));
}

TEST(HashUtils, DifferentIntegralData_HashSpan_ReturnsDifferentHash)
{
	const std::array<uint16_t, 4> data1 = { 1, 2, 3, 4 };
	const std::array<uint16_t, 4> data2 = { 1, 2, 3, 5 };

	EXPECT_NE(Hash::hashSpan<uint16_t>(data1), Hash::hashSpan<uint16_t>(data2));
}

TEST(HashUtils, DifferentByteData_HashSpan_ReturnsDifferentHash)
{
	const std::array<std::byte, 4> data1 = { std::byte{ 1 }, std::byte{ 2 }, std::byte{ 3 }, std::byte{ 4 } };
	const std::array<std::byte, 4> data2 = { std::byte{ 1 }, std::byte{ 2 }, std::byte{ 3 }, std::byte{ 5 } };

	EXPECT_NE(Hash::hashSpan(std::span<const std::byte>(data1)), Hash::hashSpan(std::span<const std::byte>(data2)));
}

TEST(HashUtils, SamePrefixWithDifferentLength_HashSpan_ReturnsDifferentHash)
{
	const std::array<uint16_t, 4> data1 = { 1, 2, 3, 4 };
	const std::array<uint16_t, 3> data2 = { 1, 2, 3 };

	EXPECT_NE(Hash::hashSpan<uint16_t>(data1), Hash::hashSpan<uint16_t>(data2));
}

TEST(HashUtils, DataInDifferentOrder_HashSpan_ReturnsDifferentHash)
{
	const std::array<uint16_t, 4> data1 = { 1, 2, 3, 4 };
	const std::array<uint16_t, 4> data2 = { 4, 3, 2, 1 };

	EXPECT_NE(Hash::hashSpan<uint16_t>(data1), Hash::hashSpan<uint16_t>(data2));
}
