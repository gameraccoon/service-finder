// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <algorithm>
#include <array>
#include <cstring>
#include <string>
#include <vector>

#include "tests/assert_helper.h"
#include "tests/helper_utils.h"
#include <gtest/gtest.h>

#include "common_shared/cryptography/noise/cipher_utils.h"
#include "common_shared/cryptography/utils/random.h"
#include "common_shared/network/raw_sockets.h"
#include "common_shared/network/utils.h"

class NetworkUtilsTest : public testing::Test
{
protected:
	void TearDown() override
	{
		Network::gSendTestMock = nullptr;
		Network::gRecvTestMock = nullptr;
		Network::gTestDisableRealSockets = false;
	}
};

TEST_F(NetworkUtilsTest, NullAddress_ParseAddress_ReturnsError)
{
	const std::variant<Network::NetworkAddress, std::string> result = Network::parseAddress(nullptr, 0);

	ASSERT_TRUE(std::holds_alternative<std::string>(result));
	EXPECT_FALSE(std::get<std::string>(result).empty());
}

TEST_F(NetworkUtilsTest, Ipv4Address_ParseAddress_ReturnsAddress)
{
	sockaddr_in address{};
	address.sin_family = AF_INET;
	address.sin_port = htons(8080);
	ASSERT_EQ(inet_pton(AF_INET, "127.0.0.1", &address.sin_addr), 1);

	const std::variant<Network::NetworkAddress, std::string> result = Network::parseAddress(&address, sizeof(address));

	ASSERT_TRUE(std::holds_alternative<Network::NetworkAddress>(result));
	const Network::NetworkAddress& parsedAddress = std::get<Network::NetworkAddress>(result);
	EXPECT_EQ(parsedAddress.ip, "127.0.0.1");
	EXPECT_EQ(parsedAddress.port, 8080);
	EXPECT_EQ(parsedAddress.addressType, Network::AddressType::IpV4);
}

TEST_F(NetworkUtilsTest, Ipv6Address_ParseAddress_ReturnsAddress)
{
	sockaddr_in6 address{};
	address.sin6_family = AF_INET6;
	address.sin6_port = htons(9090);
	ASSERT_EQ(inet_pton(AF_INET6, "::1", &address.sin6_addr), 1);

	const std::variant<Network::NetworkAddress, std::string> result = Network::parseAddress(&address, sizeof(address));

	ASSERT_TRUE(std::holds_alternative<Network::NetworkAddress>(result));
	const Network::NetworkAddress& parsedAddress = std::get<Network::NetworkAddress>(result);
	EXPECT_EQ(parsedAddress.ip, "::1");
	EXPECT_EQ(parsedAddress.port, 9090);
	EXPECT_EQ(parsedAddress.addressType, Network::AddressType::IpV6);
}

TEST_F(NetworkUtilsTest, MockAcceptsData_Send_ReturnsNoError)
{
	constexpr Network::RawSocket socket = 42;
	const std::array<std::byte, 3> data = { std::byte{ 1 }, std::byte{ 2 }, std::byte{ 3 } };
	Network::RawSocket sentSocket = 0;
	std::vector<std::byte> sentData;

	Network::gSendTestMock = [&sentSocket, &sentData](Network::RawSocket mockSocket, const char* buffer, int dataSize, int /*flags*/) -> int {
		sentSocket = mockSocket;
		sentData.assign(reinterpret_cast<const std::byte*>(buffer), reinterpret_cast<const std::byte*>(buffer) + dataSize);
		return dataSize;
	};

	const std::optional<std::string> result = Network::send(socket, data);

	EXPECT_FALSE(result.has_value());
	EXPECT_EQ(sentSocket, socket);
	EXPECT_EQ(sentData, std::vector<std::byte>(data.begin(), data.end()));
}

TEST_F(NetworkUtilsTest, MockSendsDataInParts_Send_SendsAllAndReturnsNoError)
{
	constexpr Network::RawSocket socket = 42;
	const std::array<std::byte, 5> data = { std::byte{ 1 }, std::byte{ 2 }, std::byte{ 3 }, std::byte{ 4 }, std::byte{ 5 } };
	std::vector<std::byte> sentData;

	Network::gSendTestMock = [&sentData](Network::RawSocket /*mockSocket*/, const char* buffer, int dataSize, int /*flags*/) -> int {
		// simulate a socket that accepts at most two bytes at a time
		const int bytesToSend = std::min(dataSize, 2);
		sentData.insert(sentData.end(), reinterpret_cast<const std::byte*>(buffer), reinterpret_cast<const std::byte*>(buffer) + bytesToSend);
		return bytesToSend;
	};

	const std::optional<std::string> result = Network::send(socket, data);

	EXPECT_FALSE(result.has_value());
	EXPECT_EQ(sentData, std::vector<std::byte>(data.begin(), data.end()));
}

TEST_F(NetworkUtilsTest, MockFails_Send_ReturnsError)
{
	Network::gSendTestMock = [](Network::RawSocket /*socket*/, const char* /*buffer*/, int /*dataSize*/, int /*flags*/) -> int {
		return -1;
	};

	const std::array<std::byte, 1> data = { std::byte{ 1 } };
	const std::optional<std::string> result = Network::send(1, data);

	ASSERT_TRUE(result.has_value());
	EXPECT_FALSE(result->empty());
}

TEST_F(NetworkUtilsTest, MockSendsZeroBytes_Send_ReturnsError)
{
	AssertHelper::ScopedAssertDisabler d{};
	Network::gSendTestMock = [](Network::RawSocket /*socket*/, const char* /*buffer*/, int /*dataSize*/, int /*flags*/) -> int {
		return 0;
	};

	const std::array<std::byte, 1> data = { std::byte{ 1 } };
	const std::optional<std::string> result = Network::send(1, data);

	ASSERT_TRUE(result.has_value());
	EXPECT_FALSE(result->empty());
}

TEST_F(NetworkUtilsTest, Recv_RequestedBytesReceived_ReturnsNoError)
{
	std::array<std::byte, 4> buffer{};
	Network::gRecvTestMock = [](Network::RawSocket /*socket*/, char* mockBuffer, int dataSize, int /*flags*/) -> int {
		for (int i = 0; i < dataSize; ++i)
		{
			mockBuffer[i] = static_cast<char>(i + 1);
		}
		return dataSize;
	};

	size_t receivedBytes = 0;
	const std::optional<std::string> result = Network::recv(1, buffer, 2, receivedBytes);

	EXPECT_FALSE(result.has_value());
	EXPECT_EQ(receivedBytes, size_t{ 2 });
	EXPECT_EQ(buffer[0], std::byte{ 1 });
	EXPECT_EQ(buffer[1], std::byte{ 2 });
	EXPECT_EQ(buffer[2], std::byte{ 0 });
}

TEST_F(NetworkUtilsTest, ReadOnceUpToBufferSize_Recv_ReturnsReceivedData)
{
	std::array<std::byte, 4> buffer{};
	Network::gRecvTestMock = [](Network::RawSocket /*socket*/, char* mockBuffer, int /*dataSize*/, int /*flags*/) -> int {
		mockBuffer[0] = 0x11;
		mockBuffer[1] = 0x22;
		return 2;
	};

	size_t receivedBytes = 0;
	const std::optional<std::string> result = Network::recv(1, buffer, -1, receivedBytes);

	EXPECT_FALSE(result.has_value());
	EXPECT_EQ(receivedBytes, size_t{ 2 });
	EXPECT_EQ(buffer[0], std::byte{ 0x11 });
	EXPECT_EQ(buffer[1], std::byte{ 0x22 });
}

TEST_F(NetworkUtilsTest, InvalidBytesToRead_Recv_ReturnsError)
{
	std::array<std::byte, 4> buffer{};
	size_t receivedBytes = 123;

	EXPECT_TRUE(Network::recv(1, buffer, 0, receivedBytes).has_value());
	EXPECT_TRUE(Network::recv(1, buffer, -2, receivedBytes).has_value());
	EXPECT_TRUE(Network::recv(1, buffer, 5, receivedBytes).has_value());
}

TEST_F(NetworkUtilsTest, Recv_MockFails_ReturnsError)
{
	std::array<std::byte, 4> buffer{};
	Network::gRecvTestMock = [](Network::RawSocket /*socket*/, char* /*buffer*/, int /*dataSize*/, int /*flags*/) -> int {
		return -1;
	};

	size_t receivedBytes = 0;
	const std::optional<std::string> result = Network::recv(1, buffer, 2, receivedBytes);

	ASSERT_TRUE(result.has_value());
	EXPECT_FALSE(result->empty());
}

TEST_F(NetworkUtilsTest, MockSendsZeroBytes_Recv_ReturnsError)
{
	std::array<std::byte, 4> buffer{};
	Network::gRecvTestMock = [](Network::RawSocket /*socket*/, char* /*buffer*/, int /*dataSize*/, int /*flags*/) -> int {
		return 0;
	};

	size_t receivedBytes = 0;
	const std::optional<std::string> result = Network::recv(1, buffer, 2, receivedBytes);

	ASSERT_TRUE(result.has_value());
	EXPECT_FALSE(result->empty());
}

TEST_F(NetworkUtilsTest, MoreBytesThanRequested_Recv_ReturnsError)
{
	std::array<std::byte, 4> buffer{};
	Network::gRecvTestMock = [](Network::RawSocket /*socket*/, char* /*buffer*/, int dataSize, int /*flags*/) -> int {
		return dataSize + 1;
	};

	size_t receivedBytes = 0;
	const std::optional<std::string> result = Network::recv(1, buffer, 2, receivedBytes);

	ASSERT_TRUE(result.has_value());
	EXPECT_FALSE(result->empty());
}

TEST_F(NetworkUtilsTest, SendEncrypted_EncryptsDataAndIncrementsNonce)
{
	constexpr Network::RawSocket socket = 7;
	std::array<std::byte, Cryptography::CipherKeySize> key = {};
	Cryptography::fillWithRandomBytes(key);

	Noise::CipherStateSending sendingState;
	sendingState.cipherKey.raw = key;
	Noise::CipherStateReceiving receivingState;
	receivingState.cipherKey.raw = key;

	const std::vector<std::byte> plaintext = strToBytes("hello encrypted world");
	std::vector<std::byte> buffer(plaintext.size() + Cryptography::CipherAuthDataSize);
	std::copy(plaintext.begin(), plaintext.end(), buffer.begin());

	std::vector<std::byte> sentData;
	Network::gSendTestMock = [&sentData](Network::RawSocket /*socket*/, const char* mockBuffer, int dataSize, int /*flags*/) -> int {
		sentData.assign(reinterpret_cast<const std::byte*>(mockBuffer), reinterpret_cast<const std::byte*>(mockBuffer) + dataSize);
		return dataSize;
	};

	const std::optional<std::string> result = Network::sendEncrypted(socket, buffer, plaintext.size(), sendingState);

	EXPECT_FALSE(result.has_value());
	EXPECT_EQ(sendingState.nonce, uint64_t{ 1 });
	ASSERT_EQ(sentData.size(), plaintext.size() + Cryptography::CipherAuthDataSize);

	std::vector<std::byte> decrypted = sentData;
	ASSERT_EQ(Noise::Utils::decryptTransportMessageInplace(receivingState, decrypted), Cryptography::DecryptResult::Success);
	EXPECT_EQ(receivingState.nonce, uint64_t{ 1 });
	EXPECT_EQ(std::vector<std::byte>(decrypted.begin(), decrypted.begin() + static_cast<std::ptrdiff_t>(plaintext.size())), plaintext);
}

TEST_F(NetworkUtilsTest, BufferTooSmall_SendEncrypted_ReturnsErrorAndDoesNotSend)
{
	std::vector<std::byte> buffer(Cryptography::CipherAuthDataSize);
	bool wasSendCalled = false;
	Network::gSendTestMock = [&wasSendCalled](Network::RawSocket /*socket*/, const char* /*buffer*/, int dataSize, int /*flags*/) -> int {
		wasSendCalled = true;
		return dataSize;
	};

	Noise::CipherStateSending sendingState;
	AssertHelper::ScopedAssertDisabler d{};
	const std::optional<std::string> result = Network::sendEncrypted(1, buffer, 1, sendingState);

	ASSERT_TRUE(result.has_value());
	EXPECT_FALSE(result->empty());
	EXPECT_FALSE(wasSendCalled);
}

TEST_F(NetworkUtilsTest, ZeroBytes_SendEncrypted_ReturnsErrorAndDoesNotSend)
{
	std::array<std::byte, Cryptography::CipherAuthDataSize> buffer = {};
	bool wasSendCalled = false;
	Network::gSendTestMock = [&wasSendCalled](Network::RawSocket /*socket*/, const char* /*buffer*/, int dataSize, int /*flags*/) -> int {
		wasSendCalled = true;
		return dataSize;
	};

	Noise::CipherStateSending sendingState;
	AssertHelper::ScopedAssertDisabler d{};
	const std::optional<std::string> result = Network::sendEncrypted(1, buffer, 0, sendingState);

	ASSERT_TRUE(result.has_value());
	EXPECT_FALSE(result->empty());
	EXPECT_FALSE(wasSendCalled);
}

TEST_F(NetworkUtilsTest, Data_RecvEncrypted_DecryptsDataAndIncrementsNonce)
{
	constexpr Network::RawSocket socket = 8;
	std::array<std::byte, Cryptography::CipherKeySize> key = {};
	Cryptography::fillWithRandomBytes(key);

	Noise::CipherStateSending sendingState;
	sendingState.cipherKey.raw = key;
	Noise::CipherStateReceiving receivingState;
	receivingState.cipherKey.raw = key;

	const std::vector<std::byte> plaintext = strToBytes("hello decrypted world");
	std::vector<std::byte> ciphertext(plaintext.size() + Cryptography::CipherAuthDataSize);
	std::copy(plaintext.begin(), plaintext.end(), ciphertext.begin());
	ASSERT_EQ(Noise::Utils::encryptTransportMessageInplace(sendingState, ciphertext), Cryptography::EncryptResult::Success);

	Network::gRecvTestMock = [&ciphertext](Network::RawSocket /*socket*/, char* mockBuffer, int dataSize, int /*flags*/) -> int {
		EXPECT_EQ(static_cast<size_t>(dataSize), ciphertext.size());
		std::copy(ciphertext.begin(), ciphertext.end(), reinterpret_cast<std::byte*>(mockBuffer));
		return dataSize;
	};

	std::vector<std::byte> buffer(ciphertext.size());
	size_t receivedBytes = 0;
	const std::optional<std::string> result = Network::recvEncrypted(socket, buffer, receivedBytes, receivingState);

	EXPECT_FALSE(result.has_value());
	EXPECT_EQ(receivingState.nonce, uint64_t{ 1 });
	ASSERT_EQ(receivedBytes, plaintext.size());
	EXPECT_EQ(std::vector<std::byte>(buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(receivedBytes)), plaintext);
}

TEST_F(NetworkUtilsTest, BufferTooSmall_RecvEncrypted_ReturnsErrorWithoutReading)
{
	bool wasRecvCalled = false;
	Network::gRecvTestMock = [&wasRecvCalled](Network::RawSocket /*socket*/, char* /*buffer*/, int dataSize, int /*flags*/) -> int {
		wasRecvCalled = true;
		return dataSize;
	};

	Noise::CipherStateReceiving receivingState;
	std::array<std::byte, Cryptography::CipherAuthDataSize> buffer = {};
	size_t receivedBytes = 0;
	const std::optional<std::string> result = Network::recvEncrypted(1, buffer, receivedBytes, receivingState);

	ASSERT_TRUE(result.has_value());
	EXPECT_FALSE(result->empty());
	EXPECT_FALSE(wasRecvCalled);
}

TEST_F(NetworkUtilsTest, CorruptedData_RecvEncrypted_ReturnsError)
{
	std::array<std::byte, Cryptography::CipherKeySize> key = {};
	Cryptography::fillWithRandomBytes(key);

	Noise::CipherStateSending sendingState;
	sendingState.cipherKey.raw = key;
	Noise::CipherStateReceiving receivingState;
	receivingState.cipherKey.raw = key;

	const std::vector<std::byte> plaintext = strToBytes("corrupt me");
	std::vector<std::byte> ciphertext(plaintext.size() + Cryptography::CipherAuthDataSize);
	std::copy(plaintext.begin(), plaintext.end(), ciphertext.begin());
	ASSERT_EQ(Noise::Utils::encryptTransportMessageInplace(sendingState, ciphertext), Cryptography::EncryptResult::Success);
	ciphertext.back() ^= std::byte{ 0xFF };

	Network::gRecvTestMock = [&ciphertext](Network::RawSocket /*socket*/, char* mockBuffer, int dataSize, int /*flags*/) -> int {
		std::copy(ciphertext.begin(), ciphertext.end(), reinterpret_cast<std::byte*>(mockBuffer));
		return dataSize;
	};

	std::vector<std::byte> buffer(ciphertext.size());
	size_t receivedBytes = 0;
	const std::optional<std::string> result = Network::recvEncrypted(1, buffer, receivedBytes, receivingState);

	ASSERT_TRUE(result.has_value());
	EXPECT_FALSE(result->empty());
}
