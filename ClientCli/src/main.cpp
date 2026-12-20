// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <format>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "common_shared/nsd/hidden_nsd/hidden_nsd_client.h"
#include "common_shared/nsd/hidden_nsd/secret_derivation.h"
#include "common_shared/nsd/nsd_utils.h"
#include "common_shared/nsd/service_finder_config.h"

namespace
{
	void printUsage()
	{
		std::cerr << "Usage: ClientCli --secret <shared-secret>\n";
	}
} // namespace

int main(int argc, char** argv)
{
	std::optional<std::string> sharedSecret;
	for (int i = 1; i < argc; ++i)
	{
		const std::string_view argument = argv[i];
		if (argument != "--secret" || ++i >= argc)
		{
			printUsage();
			return 1;
		}
		sharedSecret = argv[i];
	}

	if (!sharedSecret.has_value() || sharedSecret->empty())
	{
		printUsage();
		return 1;
	}

	Network::initSocketLib();

	// Every entry sends a different identification tag, derived from the same shared secret.
	std::vector<HiddenNsdClient::NsdServerData> serverData;
	serverData.reserve(ServiceFinder::kClientTagCount);
	for (size_t i = 0; i < ServiceFinder::kClientTagCount; ++i)
	{
		ServiceFinder::Secrets::NsdCredentials credentials = ServiceFinder::Secrets::deriveNsdCredentials(*sharedSecret);
		HiddenNsdClient::NsdServerData data;
		data.hash = std::move(credentials.identificationHash);
		data.encryptionKey = std::move(credentials.encryptionKey);
		data.keyIndexInPeriod = static_cast<int>(i * ServiceFinder::kBroadcastCount);
		serverData.push_back(std::move(data));
	}

	std::cout << "Looking for Service Finder servers in the local network\n" << std::flush;

	const auto result = HiddenNsdClient::processServiceDiscoveryThread(
		Network::AddressType::IpV4,
		ServiceFinder::kDiscoveryPort,
		ServiceFinder::kBroadcastIntervalSec,
		ServiceFinder::kBroadcastCount,
		ServiceFinder::kExtraWaitTimeAfterLastBroadcastSec,
		serverData,
		[](NsdUtils::DiscoveryResult&& discovery) {
			if (discovery.state == NsdUtils::DiscoveryState::Added)
			{
				std::cout << std::format("Found server at {}\n", discovery.address.toString()) << std::flush;
			}
			else
			{
				std::cout << std::format("Server at {} is no longer available\n", discovery.address.toString()) << std::flush;
			}
		}
	);

	if (result.has_value())
	{
		std::cerr << std::format("Discovery error: {}\n", *result) << std::flush;
	}

	std::cout << "Discovery finished\n" << std::flush;

	Network::shutdownSocketLib();
	return result.has_value() ? 1 : 0;
}
