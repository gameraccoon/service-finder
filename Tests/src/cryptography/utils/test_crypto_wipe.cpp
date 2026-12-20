// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <array>
#include <span>

#include <gtest/gtest.h>

#include "common_shared/cryptography/utils/crypto_wipe.h"

TEST(CryptographyCryptoWipe, RawMemoryWithData_CryptoWipeMemory_DataIsZeroed)
{
	std::array<std::byte, 4> rawData = { std::byte{ 1 }, std::byte{ 2 }, std::byte{ 3 }, std::byte{ 4 } };

	Cryptography::cryptoWipeRawMemory(rawData.data(), rawData.size());

	for (const std::byte value : rawData)
	{
		EXPECT_EQ(value, std::byte{ 0 });
	}
}

TEST(CryptographyCryptoWipe, SpanZeroSize_CryptoWipeMemory_DoesNotChangeData)
{
	std::array<std::byte, 2> rawData = { std::byte{ 1 }, std::byte{ 2 } };

	Cryptography::cryptoWipeRawMemory(rawData.data(), 0);

	EXPECT_EQ(rawData[0], std::byte{ 1 });
	EXPECT_EQ(rawData[1], std::byte{ 2 });
}

TEST(CryptographyCryptoWipe, RawMemoryWithData_CryptoWipeSubspan_OnlySubSpanIsZeroed)
{
	std::array<std::byte, 4> rawData = { std::byte{ 1 }, std::byte{ 2 }, std::byte{ 3 }, std::byte{ 4 } };

	Cryptography::cryptoWipeRawData(std::span<std::byte>(rawData).subspan(1, 2));

	EXPECT_EQ(rawData[0], std::byte{ 1 });
	EXPECT_EQ(rawData[1], std::byte{ 0 });
	EXPECT_EQ(rawData[2], std::byte{ 0 });
	EXPECT_EQ(rawData[3], std::byte{ 4 });
}

TEST(CryptographyCryptoWipe, EmptyRawData_CryptoWipeRawData_DoesNotCrash)
{
	Cryptography::cryptoWipeRawData({});
}
