// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <array>
#include <cstring>
#include <vector>

#include <gtest/gtest.h>

#include "common_shared/network/raw_sockets.h"
#include "common_shared/nsd/nsd_utils_internal.h"

namespace
{
	NsdInternalUtils::NetworkAddressKey makeIpv4Address(const char* ip, uint16_t port)
	{
		NsdInternalUtils::NetworkAddressKey key;
		sockaddr_in address{};
		address.sin_family = AF_INET;
		address.sin_port = htons(port);
		inet_pton(AF_INET, ip, &address.sin_addr);
		static_assert(sizeof(address) <= sizeof(key.addr), "sockaddr_storage is too small for sockaddr_in");
		std::memcpy(&key.addr, &address, sizeof(address));
		key.addrLen = sizeof(address);
		return key;
	}
} // namespace

TEST(NsdUtilsInternal, EmptyData_Checksum16v1_ReturnsZero)
{
	EXPECT_EQ(NsdInternalUtils::checksum16v1({}), 0u);
}

TEST(NsdUtilsInternal, SingleByte_Checksum16v1_ReturnsByteValue)
{
	const std::array<std::byte, 1> data = { std::byte{ 0x12 } };

	EXPECT_EQ(NsdInternalUtils::checksum16v1(data), 0x0012u);
}

TEST(NsdUtilsInternal, TwoBytes_Checksum16v1_CombinesLittleEndian)
{
	const std::array<std::byte, 2> data = { std::byte{ 0x01 }, std::byte{ 0x02 } };

	EXPECT_EQ(NsdInternalUtils::checksum16v1(data), 0x0201u);
}

TEST(NsdUtilsInternal, MultipleBytes_Checksum16v1_UsesAlternatingShift)
{
	const std::array<std::byte, 4> data = { std::byte{ 0x01 }, std::byte{ 0x02 }, std::byte{ 0x03 }, std::byte{ 0x04 } };

	// 0x0001 ^ 0x0200 ^ 0x0003 ^ 0x0400
	EXPECT_EQ(NsdInternalUtils::checksum16v1(data), 0x0602u);
}

TEST(NsdUtilsInternal, SameBytesDifferentOrder_Checksum16v1_DifferentChecksum)
{
	const std::array<std::byte, 2> data1 = { std::byte{ 0x01 }, std::byte{ 0x02 } };
	const std::array<std::byte, 2> data2 = { std::byte{ 0x02 }, std::byte{ 0x01 } };

	EXPECT_NE(NsdInternalUtils::checksum16v1(data1), NsdInternalUtils::checksum16v1(data2));
}

TEST(NsdUtilsInternal, SameAddress_CompareNetworkAddressKeys_Equals)
{
	const NsdInternalUtils::NetworkAddressKey address1 = makeIpv4Address("10.101.1.2", 1234);
	const NsdInternalUtils::NetworkAddressKey address2 = makeIpv4Address("10.101.1.2", 1234);

	EXPECT_TRUE(address1 == address2);
}

TEST(NsdUtilsInternal, DifferentPort_CompareNetworkAddressKeys_NotEquals)
{
	const NsdInternalUtils::NetworkAddressKey address1 = makeIpv4Address("10.101.1.2", 1234);
	const NsdInternalUtils::NetworkAddressKey address2 = makeIpv4Address("10.101.1.2", 1235);

	EXPECT_FALSE(address1 == address2);
}

TEST(NsdUtilsInternal, DifferentAddressLength_CompareNetworkAddressKeys_NotEquals)
{
	const NsdInternalUtils::NetworkAddressKey address1 = makeIpv4Address("10.101.1.2", 1234);
	NsdInternalUtils::NetworkAddressKey address2 = makeIpv4Address("10.101.1.2", 1234);
	address2.addrLen = 0;

	EXPECT_FALSE(address1 == address2);
}

TEST(NsdUtilsInternal, NewServer_RegisterDiscoveredServer_ReportsAddedOnce)
{
	NsdInternalUtils::ClientDiscoveredServersData discoveredServersData;
	std::vector<NsdUtils::DiscoveryResult> results;
	const auto resultFunction = [&results](NsdUtils::DiscoveryResult&& result) {
		results.push_back(std::move(result));
	};

	const NsdInternalUtils::NetworkAddressKey address = makeIpv4Address("10.101.1.2", 1234);
	const std::vector<std::byte> extraData = { std::byte{ 0x11 }, std::byte{ 0x22 } };
	NsdInternalUtils::registerDiscoveredServer(discoveredServersData, address, extraData, 3456, resultFunction);

	ASSERT_EQ(results.size(), size_t{ 1 });
	EXPECT_EQ(results[0].state, NsdUtils::DiscoveryState::Added);
	EXPECT_EQ(results[0].address.ip, "10.101.1.2");
	EXPECT_EQ(results[0].address.port, 3456);
	EXPECT_EQ(results[0].address.addressType, Network::AddressType::IpV4);
	EXPECT_EQ(results[0].extraData, extraData);

	ASSERT_EQ(discoveredServersData.onlineServers.size(), size_t{ 1 });
	ASSERT_EQ(discoveredServersData.discoveryGenerations[0].size(), size_t{ 1 });

	// the same server within the same generation should not be reported again
	NsdInternalUtils::registerDiscoveredServer(discoveredServersData, address, extraData, 3456, resultFunction);

	EXPECT_EQ(results.size(), size_t{ 1 });
	EXPECT_EQ(discoveredServersData.onlineServers.size(), size_t{ 1 });
	EXPECT_EQ(discoveredServersData.discoveryGenerations[0].size(), size_t{ 1 });
}

TEST(NsdUtilsInternal, ServerMissingFromGenerations_RemoveOldDiscoveredServers_ReportsRemoved)
{
	NsdInternalUtils::ClientDiscoveredServersData discoveredServersData;
	std::vector<NsdUtils::DiscoveryResult> results;
	const auto resultFunction = [&results](NsdUtils::DiscoveryResult&& result) {
		results.push_back(std::move(result));
	};

	NsdInternalUtils::registerDiscoveredServer(
		discoveredServersData,
		makeIpv4Address("10.101.1.2", 1234),
		{},
		3456,
		resultFunction
	);
	ASSERT_EQ(results.size(), size_t{ 1 });

	// the server is present in the current generation, so it must not be removed yet
	NsdInternalUtils::removeOldDiscoveredServers(discoveredServersData, resultFunction);
	EXPECT_EQ(results.size(), size_t{ 1 });
	ASSERT_EQ(discoveredServersData.onlineServers.size(), size_t{ 1 });

	// after the current generation is rotated out, the server becomes stale
	NsdInternalUtils::removeOldDiscoveredServers(discoveredServersData, resultFunction);
	NsdInternalUtils::removeOldDiscoveredServers(discoveredServersData, resultFunction);

	ASSERT_EQ(results.size(), size_t{ 2 });
	EXPECT_EQ(results[1].state, NsdUtils::DiscoveryState::Removed);
	EXPECT_EQ(results[1].address.ip, "10.101.1.2");
	EXPECT_EQ(results[1].address.port, 1234);
	EXPECT_TRUE(results[1].extraData.empty());
	EXPECT_TRUE(discoveredServersData.onlineServers.empty());
}

TEST(NsdUtilsInternal, NoServers_RemoveOldDiscoveredServers_DoesNothing)
{
	NsdInternalUtils::ClientDiscoveredServersData discoveredServersData;
	size_t numResults = 0;
	const auto resultFunction = [&numResults](NsdUtils::DiscoveryResult&& /*result*/) {
		++numResults;
	};

	NsdInternalUtils::removeOldDiscoveredServers(discoveredServersData, resultFunction);

	EXPECT_EQ(numResults, size_t{ 0 });
	EXPECT_TRUE(discoveredServersData.onlineServers.empty());
	EXPECT_TRUE(discoveredServersData.serversToRemove.empty());
}
