// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <format>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "common_shared/network/utils.h"

#include "client_shared/nsd_client.h"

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

	ServiceFinder::Client::NsdClientConfig config;
	config.sharedSecret = *std::move(sharedSecret);

	std::cout << "Looking for Service Finder servers in the local network\n"
			  << std::flush;

	const std::optional<std::string> error = ServiceFinder::Client::runNsdClient(
		config,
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

	if (error.has_value())
	{
		std::cerr << std::format("Discovery error: {}\n", *error) << std::flush;
	}

	std::cout << "Discovery finished\n"
			  << std::flush;

	Network::shutdownSocketLib();
	return error.has_value() ? 1 : 0;
}
