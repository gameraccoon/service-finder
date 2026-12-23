// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "tests/assert_helper.h"
#include "tests/helper_utils.h"
#include <gtest/gtest.h>

#include "common_shared/serialization/serialization_helpers.h"

TEST(SerializationHelpers, SerializeDeserializeDifferentTypes)
{
	std::array<std::byte, 1024> buffer{};

	{
		Serialization::GenericSerializationWrapper serializer{ buffer };
		EXPECT_TRUE(serializer.writeByte(std::byte(0x25), "test byte"));
		EXPECT_TRUE(serializer.writeUint32(100500, "test uint32"));
		EXPECT_TRUE(serializer.writeUint64(std::numeric_limits<uint64_t>::max(), "test uint64"));
		EXPECT_TRUE(serializer.writeShortString("blablabla", "test short string"));
		EXPECT_TRUE(serializer.writeFixedData(vectorToArray<12>(hexToBytes("abc012678456987654321098")), "test fixed data"));
	}

	{
		Serialization::GenericDeserializationWrapper deserializer{ buffer };
		std::byte resultByte{};
		EXPECT_TRUE(deserializer.readByte(resultByte, "test byte"));
		EXPECT_EQ(resultByte, std::byte(0x25));
		uint32_t resultUint32{};
		EXPECT_TRUE(deserializer.readUint32(resultUint32, "test uint32"));
		EXPECT_EQ(resultUint32, static_cast<uint32_t>(100500));
		uint64_t resultUint64{};
		EXPECT_TRUE(deserializer.readUint64(resultUint64, "test uint64"));
		EXPECT_EQ(resultUint64, std::numeric_limits<uint64_t>::max());
		std::string resultShortString{};
		EXPECT_TRUE(deserializer.readShortString(resultShortString, "test short string"));
		EXPECT_EQ(resultShortString, "blablabla");
		std::array<std::byte, 12> resultFixedData{};
		EXPECT_TRUE(deserializer.readFixedData(resultFixedData, "test fixed data"));
		EXPECT_EQ(resultFixedData, vectorToArray<12>(hexToBytes("abc012678456987654321098")));
	}
}

TEST(SerializationHelpers, SerializeAndSkipDifferentTypes)
{
	std::array<std::byte, 1024> buffer{};

	{
		Serialization::GenericSerializationWrapper serializer{ buffer };
		EXPECT_TRUE(serializer.writeByte(std::byte(0x25), "test byte"));
		EXPECT_TRUE(serializer.writeUint32(100500, "test uint32"));
		EXPECT_TRUE(serializer.writeUint64(std::numeric_limits<uint64_t>::max(), "test uint64"));
		EXPECT_TRUE(serializer.writeShortString("blablabla", "test short string"));
		EXPECT_TRUE(serializer.writeFixedData(vectorToArray<12>(hexToBytes("abc012678456987654321098")), "test fixed data"));
	}

	{
		Serialization::GenericDeserializationWrapper deserializer{ buffer };
		EXPECT_TRUE(deserializer.skipBytes(1 + 4 + 8));
		EXPECT_TRUE(deserializer.skipShortString("test skip short string"));
		std::array<std::byte, 12> resultFixedData{};
		EXPECT_TRUE(deserializer.readFixedData(resultFixedData, "test fixed data"));
		EXPECT_EQ(resultFixedData, vectorToArray<12>(hexToBytes("abc012678456987654321098")));
	}
}

TEST(SerializationHelpers, GenericSerializationWrapper_WriteToBufferWithNoSpace_Fails)
{
	std::array<std::byte, 32> buffer{};

	// make sure there is some space after the allowed buffer left so we can check for writing out of bounds
	Serialization::GenericSerializationWrapper serializer{ std::span(buffer).subspan(0, 16) };
	// write data until the end of the buffer
	ASSERT_TRUE(serializer.writeFixedData(vectorToArray<16>(hexToBytes("1234567890ABCDEF1234567890ABCDEF")), "fill data"));

	AssertHelper::ScopedAssertDisabler d{};
	EXPECT_FALSE(serializer.writeByte(std::byte(0x25), "test byte"));
	EXPECT_FALSE(serializer.writeUint32(100500, "test uint32"));
	EXPECT_FALSE(serializer.writeUint64(std::numeric_limits<uint64_t>::max(), "test uint64"));
	EXPECT_FALSE(serializer.writeShortString("blablabla", "test short string"));
	EXPECT_FALSE(serializer.writeFixedData(vectorToArray<12>(hexToBytes("abc012678456987654321098")), "test fixed data"));

	EXPECT_EQ(buffer, vectorToArray<32>(hexToBytes("1234567890ABCDEF1234567890ABCDEF00000000000000000000000000000000")));
}

TEST(SerializationHelpers, GenericDeserializationWrapper_ReadFromBufferWithNoSpace_Fails)
{
	std::array<std::byte, 32> buffer{};

	Serialization::GenericDeserializationWrapper deserializer{ std::span(buffer).subspan(0, 16) };

	// write data until the end of the buffer
	std::array<std::byte, 16> firstBytes;
	ASSERT_TRUE(deserializer.readFixedData(firstBytes, "fill data"));
	ASSERT_EQ(firstBytes, vectorToArray<16>(hexToBytes("00000000000000000000000000000000")));

	AssertHelper::ScopedAssertDisabler d{};
	std::byte resultByte{};
	EXPECT_FALSE(deserializer.readByte(resultByte, "test byte"));
	uint32_t resultUint32{};
	EXPECT_FALSE(deserializer.readUint32(resultUint32, "test uint32"));
	uint64_t resultUint64{};
	EXPECT_FALSE(deserializer.readUint64(resultUint64, "test uint64"));
	std::string resultShortString{};
	EXPECT_FALSE(deserializer.readShortString(resultShortString, "test short string"));
	std::array<std::byte, 12> resultFixedData{};
	EXPECT_FALSE(deserializer.readFixedData(resultFixedData, "test fixed data"));

	EXPECT_FALSE(deserializer.skipBytes(1));
	EXPECT_FALSE(deserializer.skipShortString("test skip short string"));

	EXPECT_EQ(buffer, vectorToArray<32>(hexToBytes("0000000000000000000000000000000000000000000000000000000000000000")));
}

TEST(SerializationHelpers, ByteAndUint8Roundtrip_TracksReadAndWrittenBytes)
{
	std::array<std::byte, 8> buffer{};

	{
		Serialization::GenericSerializationWrapper serializer{ buffer };
		EXPECT_TRUE(serializer.writeUint8(0xAB, "test uint8"));
		EXPECT_TRUE(serializer.writeByte(std::byte{ 0xCD }, "test byte"));
		EXPECT_EQ(serializer.getBytesWritten(), size_t{ 2 });
	}

	{
		Serialization::GenericDeserializationWrapper deserializer{ buffer };
		uint8_t resultUint8 = 0;
		EXPECT_TRUE(deserializer.readUint8(resultUint8, "test uint8"));
		EXPECT_EQ(resultUint8, uint8_t{ 0xAB });
		EXPECT_EQ(deserializer.getBytesRead(), size_t{ 1 });
		std::byte resultByte{};
		EXPECT_TRUE(deserializer.readByte(resultByte, "test byte"));
		EXPECT_EQ(resultByte, std::byte{ 0xCD });
		EXPECT_EQ(deserializer.getBytesRead(), size_t{ 2 });
	}
}

TEST(SerializationHelpers, Uint16Roundtrip_TracksReadAndWrittenBytes)
{
	std::array<std::byte, 8> buffer{};

	{
		Serialization::GenericSerializationWrapper serializer{ buffer };
		EXPECT_TRUE(serializer.writeUint16(0, "test uint16 zero"));
		EXPECT_TRUE(serializer.writeUint16(0xFFFF, "test uint16 max"));
		EXPECT_TRUE(serializer.writeUint16(0x1234, "test uint16 middle"));
		EXPECT_EQ(serializer.getBytesWritten(), size_t{ 6 });
	}

	{
		Serialization::GenericDeserializationWrapper deserializer{ buffer };
		uint16_t resultUint16{};
		EXPECT_TRUE(deserializer.readUint16(resultUint16, "test uint16 zero"));
		EXPECT_EQ(resultUint16, uint16_t{ 0 });
		EXPECT_EQ(deserializer.getBytesRead(), size_t{ 2 });
		EXPECT_TRUE(deserializer.readUint16(resultUint16, "test uint16 max"));
		EXPECT_EQ(resultUint16, uint16_t{ 0xFFFF });
		EXPECT_EQ(deserializer.getBytesRead(), size_t{ 4 });
		EXPECT_TRUE(deserializer.readUint16(resultUint16, "test uint16 middle"));
		EXPECT_EQ(resultUint16, uint16_t{ 0x1234 });
		EXPECT_EQ(deserializer.getBytesRead(), size_t{ 6 });
	}
}

TEST(SerializationHelpers, Uint16WriteWithOnlyOneByteLeft_Fails)
{
	std::array<std::byte, 32> buffer{};

	// make sure there is some space after the allowed buffer left so we can check for writing out of bounds
	Serialization::GenericSerializationWrapper serializer{ std::span(buffer).subspan(0, 16) };
	// write data until the end of the buffer
	ASSERT_TRUE(serializer.writeFixedData(vectorToArray<15>(hexToBytes("1234567890ABCDEF1234567890ABCD")), "fill data"));
	// write one more byte so only 1 byte is left in the allowed buffer
	ASSERT_TRUE(serializer.writeByte(std::byte(0x25), "fill byte"));

	AssertHelper::ScopedAssertDisabler d{};
	EXPECT_FALSE(serializer.writeUint16(0xFFFF, "test uint16"));
	EXPECT_EQ(serializer.getBytesWritten(), size_t{ 16 });

	// 15 bytes of fill data, 1 byte of fill byte, then 16 bytes left in the buffer
	std::string expectedHex = "1234567890ABCDEF1234567890ABCD25";
	expectedHex += std::string(32, '0');
	EXPECT_EQ(buffer, vectorToArray<32>(hexToBytes(expectedHex)));
}

TEST(SerializationHelpers, Uint16ReadFromBufferWithOnlyOneByteLeft_Fails)
{
	std::array<std::byte, 32> buffer{};

	Serialization::GenericDeserializationWrapper deserializer{ std::span(buffer).subspan(0, 16) };

	// write data until the end of the buffer
	std::array<std::byte, 15> firstBytes;
	ASSERT_TRUE(deserializer.readFixedData(firstBytes, "fill data"));
	// read one more byte so only 1 byte is left in the allowed buffer
	std::byte fillByte{};
	ASSERT_TRUE(deserializer.readByte(fillByte, "fill byte"));

	AssertHelper::ScopedAssertDisabler d{};
	uint16_t resultUint16{};
	EXPECT_FALSE(deserializer.readUint16(resultUint16, "test uint16"));
	EXPECT_EQ(deserializer.getBytesRead(), size_t{ 16 });
}

TEST(SerializationHelpers, GenericSerializationWrapper_SerializesVeryLongString_Fails)
{
	std::array<std::byte, 300> buffer{};
	Serialization::GenericSerializationWrapper serializer{ buffer };

	AssertHelper::ScopedAssertDisabler d{};
	EXPECT_FALSE(serializer.writeShortString(std::string(256, 'a'), "long string"));
	EXPECT_EQ(serializer.getBytesWritten(), size_t{ 0 });
}

TEST(SerializationHelpers, GenericDeserializationWrapper_ReadShortStringAboveLimit_Fails)
{
	const std::array<std::byte, 4> buffer = { std::byte{ 3 }, std::byte{ 'a' }, std::byte{ 'b' }, std::byte{ 'c' } };
	Serialization::GenericDeserializationWrapper deserializer{ buffer };

	AssertHelper::ScopedAssertDisabler d{};
	std::string resultString = "old";
	EXPECT_FALSE(deserializer.readShortString(resultString, "limited string", 2));
	EXPECT_EQ(resultString, "old");
}

TEST(SerializationHelpers, GenericDeserializationWrapper_SkipBytesToEndOfBuffer_Succeeds)
{
	const std::array<std::byte, 4> buffer = { std::byte{ 1 }, std::byte{ 2 }, std::byte{ 3 }, std::byte{ 4 } };
	Serialization::GenericDeserializationWrapper deserializer{ buffer };

	EXPECT_TRUE(deserializer.skipBytes(2));
	EXPECT_TRUE(deserializer.skipBytes(2));
	EXPECT_EQ(deserializer.getBytesRead(), buffer.size());
}

TEST(SerializationHelpers, GenericDeserializationWrapper_SkipZeroBytes_Succeeds)
{
	const std::array<std::byte, 4> buffer = { std::byte{ 1 }, std::byte{ 2 }, std::byte{ 3 }, std::byte{ 4 } };
	Serialization::GenericDeserializationWrapper deserializer{ buffer };

	EXPECT_TRUE(deserializer.skipBytes(0));
	EXPECT_EQ(deserializer.getBytesRead(), size_t{ 0 });
}

TEST(SerializationHelpers, GenericDeserializationWrapper_SkipEmptyString_Succeeds)
{
	const std::array<std::byte, 1> buffer = { std::byte{ 0 } };
	Serialization::GenericDeserializationWrapper deserializer{ buffer };

	EXPECT_TRUE(deserializer.skipShortString("empty string"));
	EXPECT_EQ(deserializer.getBytesRead(), buffer.size());
}

TEST(SerializationHelpers, GenericDeserializationWrapper_SkipStringAtEndOfBuffer_Succeeds)
{
	const std::array<std::byte, 3> buffer = { std::byte{ 2 }, std::byte{ 'a' }, std::byte{ 'b' } };
	Serialization::GenericDeserializationWrapper deserializer{ buffer };

	EXPECT_TRUE(deserializer.skipShortString("last string"));
	EXPECT_EQ(deserializer.getBytesRead(), buffer.size());
}
