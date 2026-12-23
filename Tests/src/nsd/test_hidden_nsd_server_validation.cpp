// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <string>
#include <vector>

#include "nsd/nsd_mocks.h"
#include "tests/assert_helper.h"
#include <gtest/gtest.h>

#include "common_shared/network/utils.h"
#include "common_shared/nsd/hidden_nsd/hidden_nsd_server.h"

class HiddenNsdServerValidationTest : public testing::Test
{
protected:
	NsdTestMocks mocks;

	void SetUp() override
	{
		mocks.setUp();
	}

	void TearDown() override
	{
		mocks.tearDown();
	}
};

TEST_F(HiddenNsdServerValidationTest, TooBigExtraData_SetUpHiddenNsdListenServer_ReturnsSetupError)
{
	const Network::RawSocket socket = mocks.openListenServerSocket("10.101.1.2");
	const std::vector<std::byte> extraData(65531);

	auto initHashesAndTagsFn = [](int32_t /*lastPeriodIndex*/, HiddenNsdServer::ClientHashes& /*clientHashes*/, HiddenNsdServer::ClientEncryptionKeys& /*encryptionKeys*/, HiddenNsdServer::ClientPorts& /*clientPorts*/, HiddenNsdServer::ClientHashIds& /*clientHashIds*/, Cryptography::IdentificationTagMap& /*tagMap*/) {
	};
	auto updateHashesFn = [](HiddenNsdServer::ClientHashes& /*clientHashes*/, HiddenNsdServer::ClientEncryptionKeys& /*encryptionKeys*/, HiddenNsdServer::ClientPorts& /*clientPorts*/, HiddenNsdServer::ClientHashIds& /*clientHashIds*/, size_t& /*outNumAddedClients*/, std::vector<size_t>& /*inOutClientsToRemove*/) {
	};
	auto onTagConsumedFn = [](const Cryptography::IdentificationTagMap::TagPayload& /*tagPayload*/) {
	};

	AssertHelper::ScopedAssertDisabler assertDisabler{};
	const HiddenNsdServer::ListenResult result = HiddenNsdServer::listen(
		socket,
		Network::AddressType::IpV4,
		"0.0.0.0",
		5354,
		extraData,
		initHashesAndTagsFn,
		updateHashesFn,
		onTagConsumedFn
	);

	ASSERT_TRUE(std::holds_alternative<HiddenNsdServer::SetupError>(result));
	EXPECT_NE(std::get<HiddenNsdServer::SetupError>(result).error.find("too big"), std::string::npos);
}
