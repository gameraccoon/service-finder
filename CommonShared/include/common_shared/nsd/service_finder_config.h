// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include <cstddef>
#include <cstdint>

namespace ServiceFinder
{
	constexpr uint16_t kDiscoveryPort = 5355;
	constexpr float kBroadcastIntervalSec = 1.0f;

	// HiddenNsd uses unlinkable identification tags instead of a plaintext service id.
	constexpr size_t kTagsPerPeriod = 256;
	constexpr int kBroadcastCount = 4;
	constexpr float kExtraWaitTimeAfterLastBroadcastSec = 2.0f;
	constexpr size_t kClientTagCount = 8;
} // namespace ServiceFinder
