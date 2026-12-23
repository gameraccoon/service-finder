// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "common_shared/cryptography/types/cipher_types.h"
#include "common_shared/cryptography/types/hash_types.h"
#include "common_shared/network/utils.h"
#include "common_shared/nsd/nsd_utils.h"

namespace HiddenNsdClient
{
	using ListenResult = std::optional<std::string>;

	struct NsdServerData
	{
		Cryptography::HashResult hash;
		Cryptography::CipherKey encryptionKey;
		int keyIndexInPeriod;
	};

	ListenResult processServiceDiscoveryThread(
		Network::AddressType addressType,
		uint16_t broadcastPort,
		float timeBetweenBroadcastsSec,
		int numberOfBroadcasts,
		float extraWaitTimeAfterLastBroadcastSec,
		int32_t periodIndex,
		const std::vector<NsdServerData>& serverData,
		const NsdUtils::DiscoveryResultFunction& resultFunction
	);
} // namespace HiddenNsdClient
