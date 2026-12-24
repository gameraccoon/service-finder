// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <variant>

#include "common_shared/cryptography/types/hash_types.h"
#include "common_shared/cryptography/utils/identification_tags.h"
#include "common_shared/network/utils.h"
#include "common_shared/nsd/service_finder_config.h"

namespace HiddenNsdServer
{
	using ClientHashes = std::vector<Cryptography::HashResult>;
	using ClientEncryptionKeys = std::vector<Cryptography::CipherKey>;
	using ClientHashIds = std::vector<uint32_t>;
	using ClientPorts = std::vector<uint16_t>;

	using InitHashesAndTagsFn = std::function<void(int32_t lastPeriodIndex, ClientHashes& outClientHashes, ClientEncryptionKeys& outEncryptionKeys, ClientPorts& outClientPorts, ClientHashIds& outHashesIds, Cryptography::IdentificationTagMap& outTagMap)>;
	using UpdateHashesFn = std::function<void(ClientHashes& clientHashes, ClientEncryptionKeys& encryptionKeys, ClientPorts& clientPorts, ClientHashIds& hashesIds, size_t& outNumAddedClients, std::vector<size_t>& inOutClientsToRemove)>;
	using OnTagConsumedFn = std::function<void(const Cryptography::IdentificationTagMap::TagPayload&)>;

	struct SetupError
	{
		std::string error;
	};

	struct SocketError
	{
		std::string error;
	};

	struct SocketClosed
	{
	};

	using ListenResult = std::variant<SetupError, SocketError, SocketClosed>;

	ListenResult listen(
		Network::RawSocket socket,
		Network::AddressType addressType,
		const char* interfaceAddressStr,
		uint16_t port,
		std::span<const std::byte> extraData,
		const InitHashesAndTagsFn& initHashesAndTagsFn,
		const UpdateHashesFn& updateHashesFn,
		const OnTagConsumedFn& onTagConsumedFn,
		size_t tagsPerPeriod = ServiceFinder::kTagsPerPeriod
	) noexcept;
} // namespace HiddenNsdServer
