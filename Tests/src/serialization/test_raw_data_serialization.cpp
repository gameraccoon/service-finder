// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <array>

#include "tests/assert_helper.h"
#include <gtest/gtest.h>

#include "common_shared/serialization/raw_data_serialization.h"

TEST(RawDataSerialization, Data_WriteShortData_WritesSizeAndData)
{
	std::array<std::byte, 8> buffer{};
	const std::array<std::byte, 3> data = { std::byte{ 0x11 }, std::byte{ 0x22 }, std::byte{ 0x33 } };
	size_t bytesWritten = 0;

	ASSERT_FALSE(Serialization::writeShortData(buffer, data, bytesWritten).has_value());
	EXPECT_EQ(bytesWritten, size_t{ 4 });
	EXPECT_EQ(buffer[0], std::byte{ 3 });
	EXPECT_EQ(buffer[1], std::byte{ 0x11 });
	EXPECT_EQ(buffer[2], std::byte{ 0x22 });
	EXPECT_EQ(buffer[3], std::byte{ 0x33 });
	EXPECT_EQ(buffer[4], std::byte{ 0 });
}

TEST(RawDataSerialization, EmptyData_WriteShortData_WritesZeroSize)
{
	std::array<std::byte, 4> buffer{};
	size_t bytesWritten = 0;

	ASSERT_FALSE(Serialization::writeShortData(buffer, {}, bytesWritten).has_value());
	EXPECT_EQ(bytesWritten, size_t{ 1 });
	EXPECT_EQ(buffer[0], std::byte{ 0 });
}

TEST(RawDataSerialization, DataOfMaximumSize_WriteShortData_WritesAllBytes)
{
	std::array<std::byte, 256> buffer{};
	std::array<std::byte, 255> data;
	data.fill(std::byte{ 0xAB });
	size_t bytesWritten = 0;

	ASSERT_FALSE(Serialization::writeShortData(buffer, data, bytesWritten).has_value());
	EXPECT_EQ(bytesWritten, size_t{ 256 });
	EXPECT_EQ(buffer[0], std::byte{ 255 });
	for (size_t i = 1; i < buffer.size(); ++i)
	{
		EXPECT_EQ(buffer[i], std::byte{ 0xAB });
	}
}

TEST(RawDataSerialization, DataTooBigForSizeByte_WriteShortData_Fails)
{
	AssertHelper::ScopedAssertDisabler d{};
	std::array<std::byte, 300> buffer{};
	std::array<std::byte, 256> data{};
	size_t bytesWritten = 0;

	EXPECT_TRUE(Serialization::writeShortData(buffer, data, bytesWritten).has_value());
	EXPECT_EQ(bytesWritten, size_t{ 0 });
}

TEST(RawDataSerialization, SmallBuffer_WriteShortData_Fails)
{
	AssertHelper::ScopedAssertDisabler d{};
	std::array<std::byte, 4> buffer{};
	std::array<std::byte, 4> data{};
	size_t bytesWritten = 0;

	EXPECT_TRUE(Serialization::writeShortData(buffer, data, bytesWritten).has_value());
	EXPECT_EQ(bytesWritten, size_t{ 0 });
}

TEST(RawDataSerialization, Data_ReadShortDataDynamic_ReadsOnlyDeclaredBytes)
{
	std::array<std::byte, 5> buffer = { std::byte{ 3 }, std::byte{ 0x11 }, std::byte{ 0x22 }, std::byte{ 0x33 }, std::byte{ 0x44 } };
	std::vector<std::byte> outData = { std::byte{ 0xEE } };

	ASSERT_FALSE(Serialization::readShortDataDynamic(buffer, outData, 100).has_value());
	EXPECT_EQ(outData, std::vector<std::byte>({ std::byte{ 0x11 }, std::byte{ 0x22 }, std::byte{ 0x33 } }));
}

TEST(RawDataSerialization, EmptyBuffer_ReadShortDataDynamic_Fails)
{
	AssertHelper::ScopedAssertDisabler d{};
	std::vector<std::byte> outData = { std::byte{ 0xEE } };

	EXPECT_TRUE(Serialization::readShortDataDynamic({}, outData, 100).has_value());
	EXPECT_EQ(outData, std::vector<std::byte>({ std::byte{ 0xEE } }));
}

TEST(RawDataSerialization, ZeroSizeData_ReadShortDataDynamic_ReadsEmptyData)
{
	std::array<std::byte, 1> buffer = { std::byte{ 0 } };
	std::vector<std::byte> outData = { std::byte{ 0xEE } };

	ASSERT_FALSE(Serialization::readShortDataDynamic(buffer, outData, 100).has_value());
	EXPECT_TRUE(outData.empty());
}

TEST(RawDataSerialization, BufferSmallerThanSize_ReadShortDataDynamic_Fails)
{
	AssertHelper::ScopedAssertDisabler d{};
	std::array<std::byte, 3> buffer = { std::byte{ 5 }, std::byte{ 0x11 }, std::byte{ 0x22 } };
	std::vector<std::byte> outData;

	EXPECT_TRUE(Serialization::readShortDataDynamic(buffer, outData, 100).has_value());
	EXPECT_TRUE(outData.empty());
}

TEST(RawDataSerialization, DataLongerThanLimit_ReadShortDataDynamic_Fails)
{
	AssertHelper::ScopedAssertDisabler d{};
	std::array<std::byte, 4> buffer = { std::byte{ 3 }, std::byte{ 0x11 }, std::byte{ 0x22 }, std::byte{ 0x33 } };
	std::vector<std::byte> outData;

	EXPECT_TRUE(Serialization::readShortDataDynamic(buffer, outData, 2).has_value());
	EXPECT_TRUE(outData.empty());
}

TEST(RawDataSerialization, Data_WriteDataFixedSizeWithOffset_WritesAtOffset)
{
	std::array<std::byte, 8> buffer{};
	const std::array<std::byte, 2> data = { std::byte{ 0x11 }, std::byte{ 0x22 } };

	ASSERT_FALSE(Serialization::writeDataFixedSize(buffer, data, 3).has_value());
	EXPECT_EQ(buffer[0], std::byte{ 0 });
	EXPECT_EQ(buffer[1], std::byte{ 0 });
	EXPECT_EQ(buffer[2], std::byte{ 0 });
	EXPECT_EQ(buffer[3], std::byte{ 0x11 });
	EXPECT_EQ(buffer[4], std::byte{ 0x22 });
	EXPECT_EQ(buffer[5], std::byte{ 0 });
}

TEST(RawDataSerialization, DataTooBigOrOffsetTooBig_WriteDataFixedSize_Fails)
{
	AssertHelper::ScopedAssertDisabler d{};
	std::array<std::byte, 4> buffer{};
	const std::array<std::byte, 3> data = { std::byte{ 0x11 }, std::byte{ 0x22 }, std::byte{ 0x33 } };

	EXPECT_TRUE(Serialization::writeDataFixedSize(buffer, data, 2).has_value());
	EXPECT_TRUE(Serialization::writeDataFixedSize(buffer, {}, 4).has_value());
	EXPECT_TRUE(Serialization::writeDataFixedSize(buffer, data, 5).has_value());
}

TEST(RawDataSerialization, EmptyData_WriteDataFixedSizeAtValidOffset_Succeeds)
{
	std::array<std::byte, 2> buffer{};

	EXPECT_FALSE(Serialization::writeDataFixedSize(buffer, {}, 1).has_value());
	EXPECT_EQ(buffer[0], std::byte{ 0 });
	EXPECT_EQ(buffer[1], std::byte{ 0 });
}

TEST(RawDataSerialization, Data_ReadDataFixedSize_ReadsPrefix)
{
	const std::array<std::byte, 4> buffer = { std::byte{ 0x11 }, std::byte{ 0x22 }, std::byte{ 0x33 }, std::byte{ 0x44 } };
	std::array<std::byte, 2> outData{};

	ASSERT_FALSE(Serialization::readDataFixedSize(buffer, outData).has_value());
	EXPECT_EQ(outData, (std::array<std::byte, 2>{ std::byte{ 0x11 }, std::byte{ 0x22 } }));
}

TEST(RawDataSerialization, EmptyOutput_ReadDataFixedSize_Succeeds)
{
	const std::array<std::byte, 2> buffer = { std::byte{ 0x11 }, std::byte{ 0x22 } };

	EXPECT_FALSE(Serialization::readDataFixedSize(buffer, {}).has_value());
}

TEST(RawDataSerialization, BufferSmallerThanOutput_ReadDataFixedSize_Fails)
{
	AssertHelper::ScopedAssertDisabler d{};
	const std::array<std::byte, 2> buffer = { std::byte{ 0x11 }, std::byte{ 0x22 } };
	std::array<std::byte, 3> outData{};

	EXPECT_TRUE(Serialization::readDataFixedSize(buffer, outData).has_value());
	EXPECT_EQ(outData, (std::array<std::byte, 3>{}));
}
