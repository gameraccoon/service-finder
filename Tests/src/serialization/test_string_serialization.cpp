// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <string>

#include "tests/assert_helper.h"
#include "tests/helper_utils.h"
#include <gtest/gtest.h>

#include "common_shared/serialization/string_serialization.h"

TEST(StringSerialization, String_WriteShortString_WritesSizeAndCharacters)
{
	std::array<std::byte, 8> buffer{};
	size_t bytesWritten = 0;

	ASSERT_FALSE(Serialization::writeShortString(buffer, "hello", bytesWritten).has_value());
	EXPECT_EQ(bytesWritten, size_t{ 6 });
	EXPECT_EQ(buffer[0], std::byte{ 5 });
	EXPECT_EQ(buffer[1], std::byte{ 'h' });
	EXPECT_EQ(buffer[2], std::byte{ 'e' });
	EXPECT_EQ(buffer[3], std::byte{ 'l' });
	EXPECT_EQ(buffer[4], std::byte{ 'l' });
	EXPECT_EQ(buffer[5], std::byte{ 'o' });
	EXPECT_EQ(buffer[6], std::byte{ 0 });
}

TEST(StringSerialization, EmptyString_WriteShortString_WritesZeroSize)
{
	std::array<std::byte, 4> buffer{};
	size_t bytesWritten = 0;

	ASSERT_FALSE(Serialization::writeShortString(buffer, "", bytesWritten).has_value());
	EXPECT_EQ(bytesWritten, size_t{ 1 });
	EXPECT_EQ(buffer[0], std::byte{ 0 });
}

TEST(StringSerialization, StringOfMaximumLength_WriteShortString_WritesAllCharacters)
{
	std::array<std::byte, 256> buffer{};
	const std::string string(255, 'a');
	size_t bytesWritten = 0;

	ASSERT_FALSE(Serialization::writeShortString(buffer, string, bytesWritten).has_value());
	EXPECT_EQ(bytesWritten, size_t{ 256 });
	EXPECT_EQ(buffer[0], std::byte{ 255 });
	for (size_t i = 1; i < buffer.size(); ++i)
	{
		EXPECT_EQ(buffer[i], std::byte{ 'a' });
	}
}

TEST(StringSerialization, EmptyBuffer_WriteShortString_Fails)
{
	AssertHelper::ScopedAssertDisabler d{};
	size_t bytesWritten = 0;

	EXPECT_TRUE(Serialization::writeShortString({}, "hello", bytesWritten).has_value());
	EXPECT_EQ(bytesWritten, size_t{ 0 });
}

TEST(StringSerialization, VeryLongString_WriteShortString_Fails)
{
	AssertHelper::ScopedAssertDisabler d{};
	std::array<std::byte, 300> buffer{};
	const std::string string(256, 'a');
	size_t bytesWritten = 0;

	EXPECT_TRUE(Serialization::writeShortString(buffer, string, bytesWritten).has_value());
	EXPECT_EQ(bytesWritten, size_t{ 0 });
}

TEST(StringSerialization, VerySmallBuffer_WriteShortString_Fails)
{
	AssertHelper::ScopedAssertDisabler d{};
	std::array<std::byte, 5> buffer{};
	size_t bytesWritten = 0;

	EXPECT_TRUE(Serialization::writeShortString(buffer, "hello", bytesWritten).has_value());
	EXPECT_EQ(bytesWritten, size_t{ 0 });
}

TEST(StringSerialization, String_ReadShortString_ReadsOnlyDeclaredCharacters)
{
	const std::string buffer = std::string("\x03", 1) + "abcdef";
	std::string outString = "old";

	ASSERT_FALSE(Serialization::readShortString(strToSpan(buffer), outString, 100).has_value());
	EXPECT_EQ(outString, "abc");
}

TEST(StringSerialization, EmptyBuffer_ReadShortString_Fails)
{
	AssertHelper::ScopedAssertDisabler d{};
	std::string outString = "old";

	EXPECT_TRUE(Serialization::readShortString({}, outString, 100).has_value());
	EXPECT_EQ(outString, "old");
}

TEST(StringSerialization, BufferSmallerThanDeclaredLength_ReadShortString_Fails)
{
	AssertHelper::ScopedAssertDisabler d{};
	const std::string buffer = std::string("\x05", 1) + "ab";
	std::string outString = "old";

	EXPECT_TRUE(Serialization::readShortString(strToSpan(buffer), outString, 100).has_value());
	EXPECT_EQ(outString, "old");
}

TEST(StringSerialization, StringLongerThanLimit_ReadShortString_Fails)
{
	AssertHelper::ScopedAssertDisabler d{};
	const std::string buffer = std::string("\x03", 1) + "abc";
	std::string outString = "old";

	EXPECT_TRUE(Serialization::readShortString(strToSpan(buffer), outString, 2).has_value());
	EXPECT_EQ(outString, "old");
}

TEST(StringSerialization, EmptyStringAtZeroLimit_ReadShortString_Succeeds)
{
	const std::string buffer = std::string("\x00", 1) + "unused";
	std::string outString = "old";

	ASSERT_FALSE(Serialization::readShortString(strToSpan(buffer), outString, 0).has_value());
	EXPECT_TRUE(outString.empty());
}
