// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "common_shared/nsd/hidden_nsd/hidden_nsd_server.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <format>
#include <vector>

#include "common_shared/cryptography/primitives/cipher_functions.h"
#include "common_shared/debug/assert.h"
#include "common_shared/network/utils.h"
#include "common_shared/nsd/nsd_utils_internal.h"
#include "common_shared/nsd/service_finder_config.h"
#include "common_shared/serialization/number_serialization.h"

namespace HiddenNsdServer
{
	using TagMap = Cryptography::IdentificationTagMap;

	struct ThrottledIp
	{
		std::array<std::byte, 17> binaryIp;
		std::chrono::steady_clock::time_point throttleEnd;
	};

	[[nodiscard]] static Cryptography::EncryptResult composeAnswer(const TagMap::TagPayload& tagPayload, const ClientEncryptionKeys& clientEncryptionKeys, std::span<const std::byte> plaintext, std::span<std::byte> outCiphertext) noexcept
	{
		if (tagPayload.clientIndex >= clientEncryptionKeys.size())
		{
			reportDebugError("Logical error: incorrect client index for nsd client encryption keys");
			return Cryptography::EncryptResult::NoEncryptionKey;
		}
		// date and tag index make an unique nonce, since we use them only once
		Cryptography::Nonce nonce = (static_cast<uint64_t>(tagPayload.periodIndex) << (8 * 4)) + tagPayload.keyIndexInPeriod;
		return Cryptography::encrypt_chacha20poly1305(clientEncryptionKeys[tagPayload.clientIndex], nonce, {}, plaintext, outCiphertext);
	}

	[[nodiscard]] static std::array<std::byte, 17> readBinaryIp(const sockaddr_storage& clientAddr, socklen_t addrLen) noexcept
	{
		std::array<std::byte, 17> result{};

		if (clientAddr.ss_family == AF_INET)
		{
			if (addrLen >= static_cast<socklen_t>(sizeof(sockaddr_in)))
			{
				result[0] = std::byte(1);
				const auto* ipv4 = reinterpret_cast<const sockaddr_in*>(&clientAddr);
				std::memcpy(&result[1], &ipv4->sin_addr, 4);
			}
		}
		else if (clientAddr.ss_family == AF_INET6)
		{
			if (addrLen >= static_cast<socklen_t>(sizeof(sockaddr_in6)))
			{
				result[0] = std::byte(2);
				const auto* ipv6 = reinterpret_cast<const sockaddr_in6*>(&clientAddr);
				std::memcpy(&result[1], &ipv6->sin6_addr, 16);
			}
		}
		return result;
	}

	[[nodiscard]] static bool isIpThrottledCheckAndUpdate(const std::array<std::byte, 17>& ip, std::vector<ThrottledIp>& throttledIps, const std::chrono::steady_clock::time_point& timeNow) noexcept
	{
		bool isThrottled = false;
		size_t writeIdx = 0;
		for (size_t readIdx = 0; readIdx < throttledIps.size(); ++readIdx)
		{
			if (!isThrottled && throttledIps[readIdx].binaryIp == ip && timeNow < throttledIps[readIdx].throttleEnd)
			{
				isThrottled = true;
			}

			if (timeNow >= throttledIps[readIdx].throttleEnd)
			{
				continue;
			}

			if (readIdx != writeIdx)
			{
				throttledIps[writeIdx] = throttledIps[readIdx];
			}
			++writeIdx;
		}

		throttledIps.resize(writeIdx);

		return isThrottled;
	}

	static void updateClientAndPeriodData(int32_t& lastPeriodIndex, const UpdateHashesFn& updateHashesFn, ClientHashes& clientHashes, std::vector<Cryptography::CipherKey>& encryptionKeys, ClientPorts& clientPorts, ClientHashIds& clientIds, TagMap& tagMap, std::vector<size_t>& clientsToRemove) noexcept
	{
		// we never move back in time, if the clocks drift back we keep the last used period
		// periods are also measured in days or at least hours, so 32bit overflow is not
		// something we should be concerned about
		const int32_t currentPeriodIndex = std::max(NsdUtils::getCurrentTagRotationPeriod(), lastPeriodIndex);

		size_t numAddedClients = 0;
		updateHashesFn(clientHashes, encryptionKeys, clientPorts, clientIds, numAddedClients, clientsToRemove);
		Cryptography::IdentificationTagsUtils::processClientModificationRequests(clientHashes, tagMap, lastPeriodIndex, currentPeriodIndex, numAddedClients, clientsToRemove);

		if (currentPeriodIndex > lastPeriodIndex)
		{
			Cryptography::IdentificationTagsUtils::applyPendingRemovals(clientHashes, encryptionKeys, clientIds, clientPorts, tagMap, std::move(clientsToRemove));
			tagMap.updateTagMap(clientHashes, lastPeriodIndex, currentPeriodIndex);
			lastPeriodIndex = currentPeriodIndex;
		}
	}

	ListenResult listen(
		const Network::RawSocket socket,
		const Network::AddressType addressType,
		const char* interfaceAddressStr,
		const uint16_t port,
		std::span<const std::byte> extraData,
		const InitHashesAndTagsFn& initHashesAndTagsFn,
		const UpdateHashesFn& updateHashesFn,
		const OnTagConsumedFn& onTagConsumedFn,
		const size_t tagsPerPeriod
	) noexcept
	{
		if (!Cryptography::IdentificationTagMap::isValidTagsPerPeriod(tagsPerPeriod))
		{
			return SetupError{ std::format("Invalid tagsPerPeriod {}, expected a positive multiple of {} and at most {}.", tagsPerPeriod, Cryptography::IdentificationTagMap::kTagsPerHashBlock, Cryptography::IdentificationTagMap::kMaxTagsPerPeriod) };
		}

		if (auto error = NsdInternalUtils::bindNsdServerSocket(socket, interfaceAddressStr, addressType, port); error.has_value())
		{
			return SetupError{ *error };
		}

		const size_t responsePlaintextSize = 1 + 2 + 2 + extraData.size() + 2;
		if (responsePlaintextSize > std::numeric_limits<uint16_t>::max())
		{
			reportDebugError("Response size for NSD server is too big: {}", responsePlaintextSize);
			return SetupError{ std::format("Response size is too big, maximum size is 65535 bytes, the data size was {} bytes instead.", responsePlaintextSize) };
		}

		std::vector<std::byte> responsePlaintext;
		responsePlaintext.reserve(responsePlaintextSize);
		Serialization::appendByte(responsePlaintext, std::byte(0x01)); // protocol version
		Serialization::appendUint16(responsePlaintext, static_cast<uint16_t>(extraData.size())); // size of extra data
		Serialization::appendUint16(responsePlaintext, 0); // port, patched per-client before each answer
		std::ranges::copy(extraData, std::back_inserter(responsePlaintext)); // extra data
		Serialization::appendUint16(responsePlaintext, NsdInternalUtils::checksum16v1(std::span(responsePlaintext.begin() + 3, responsePlaintext.end()))); // checksum

		if (responsePlaintext.size() != responsePlaintextSize)
		{
			return SetupError{ std::format("The actual size of responsePlaintext is {} bytes, expected {} bytes.", responsePlaintext.size(), responsePlaintextSize) };
		}

		int32_t lastPeriodIndex = NsdUtils::getCurrentTagRotationPeriod();

		ClientHashes clientHashes;
		ClientEncryptionKeys encryptionKeys;
		ClientPorts clientPorts;
		std::vector<uint32_t> clientIds;
		TagMap tagMap{ tagsPerPeriod };
		initHashesAndTagsFn(lastPeriodIndex, clientHashes, encryptionKeys, clientPorts, clientIds, tagMap);
		// store these between iterations, and apply at the end of each period
		std::vector<size_t> clientsToRemove;

		const int expectedPacketSize = 8;

		std::vector<ThrottledIp> throttledIps;

		constexpr size_t BUFFER_SIZE = 1024;
		assertFatalRelease(BUFFER_SIZE >= responsePlaintextSize + Cryptography::CipherAuthDataSize, "NSD buffer is too small to fit the answer");
		std::array<std::byte, BUFFER_SIZE> buf;
		NsdInternalUtils::NetworkAddressKey clientAddr;
		while (true)
		{
			clientAddr.addrLen = sizeof(clientAddr.addr);
			const int messageLength = NsdInternalUtils::receiveNsdRequest(socket, buf, clientAddr);
			if (messageLength == -1)
			{
				return SocketClosed{};
			}

			// encountered non-fatal error
			if (messageLength == 0)
			{
				continue;
			}

			if (messageLength % expectedPacketSize != 0)
			{
				continue;
			}

			const std::chrono::steady_clock::time_point timeNow = std::chrono::steady_clock::now();
			const std::array<std::byte, 17> binaryIp = readBinaryIp(clientAddr.addr, clientAddr.addrLen);
			if (isIpThrottledCheckAndUpdate(binaryIp, throttledIps, timeNow))
			{
				continue;
			}

			updateClientAndPeriodData(lastPeriodIndex, updateHashesFn, clientHashes, encryptionKeys, clientPorts, clientIds, tagMap, clientsToRemove);

			bool hadMatch = false;
			for (size_t i = 0; i < static_cast<size_t>(messageLength); i += expectedPacketSize)
			{
				const uint64_t tag = Serialization::readUint64(std::as_bytes(std::span(buf)).subspan(i, expectedPacketSize));

				std::optional<TagMap::TagPayload> tagPayload = tagMap.consumeTag(tag);

				if (tagPayload.has_value())
				{
					onTagConsumedFn(*tagPayload);

					hadMatch = true;

					// patch the advertised port of this client into the plaintext answer,
					// the port field lives at offsets 3-4 and the checksum covers everything from offset 3 on
					if (tagPayload->clientIndex < clientPorts.size())
					{
						const uint16_t clientPort = clientPorts[tagPayload->clientIndex];
						responsePlaintext[3] = static_cast<std::byte>((clientPort >> 8) & 0xff);
						responsePlaintext[4] = static_cast<std::byte>(clientPort & 0xff);
						const std::span<const std::byte> checksummedData(responsePlaintext.begin() + 3, responsePlaintext.end() - 2);
						Serialization::writeUint16(responsePlaintext[responsePlaintext.size() - 2], responsePlaintext[responsePlaintext.size() - 1], NsdInternalUtils::checksum16v1(checksummedData));
					}
					else
					{
						reportDebugError("Logical error: client index {} has no advertised port, {} ports were provided", tagPayload->clientIndex, clientPorts.size());
					}

					if (Cryptography::EncryptResult result = composeAnswer(*tagPayload, encryptionKeys, responsePlaintext, std::span(buf).subspan(0, responsePlaintextSize + Cryptography::CipherAuthDataSize)); result != Cryptography::EncryptResult::Success)
					{
						break;
					}

					if (const int sentSize = NsdInternalUtils::sendNsdAnswer(socket, std::span(buf).subspan(0, responsePlaintextSize + Cryptography::CipherAuthDataSize), clientAddr); sentSize == -1)
					{
						return SocketError{ std::format("Failed to send response to UDP socket, error code {}.", Network::getLastSocketError()) };
					}

					break;
				}
			}

			if (!hadMatch)
			{
				// reduce the potential load on the server and the guessing speed
				throttledIps.emplace_back(binaryIp, timeNow + std::chrono::milliseconds(800));
			}
		}
	}
} // namespace HiddenNsdServer
