// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <charconv>
#include <cstdint>
#include <cstring>
#include <format>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "common_shared/nsd/service_finder_config.h"

#include "server_shared/nsd_server.h"

namespace
{
	void printUsage()
	{
		std::cerr << "Usage: ServerCli --secret <shared-secret> [--port <advertised-port>]\n";
	}

	bool parsePort(const char* text, uint16_t& port)
	{
		const char* end = text + std::strlen(text);
		uint32_t parsedValue = 0;
		const auto [parseEnd, error] = std::from_chars(text, end, parsedValue);
		if (error != std::errc{} || parseEnd != end || parsedValue > 65535)
		{
			return false;
		}

		port = static_cast<uint16_t>(parsedValue);
		return true;
	}
} // namespace

int main(int argc, char** argv)
{
	std::optional<std::string> sharedSecret;
	uint16_t advertisedPort = 0;

	for (int i = 1; i < argc; ++i)
	{
		const std::string_view argument = argv[i];
		if (argument == "--secret")
		{
			if (++i >= argc)
			{
				printUsage();
				return 1;
			}
			sharedSecret = argv[i];
		}
		else if (argument == "--port")
		{
			if (++i >= argc || !parsePort(argv[i], advertisedPort))
			{
				printUsage();
				return 1;
			}
		}
		else
		{
			printUsage();
			return 1;
		}
	}

	if (!sharedSecret.has_value() || sharedSecret->empty())
	{
		printUsage();
		return 1;
	}

	Network::initSocketLib();

	ServiceFinder::Server::NsdServerConfig config;
	config.discoveryPort = ServiceFinder::kDiscoveryPort;
	config.advertisedPort = advertisedPort;
	config.sharedSecret = *std::move(sharedSecret);

	std::cout << std::format("Service Finder HiddenNsd server listening on UDP port {} (advertised port: {})\n", config.discoveryPort, config.advertisedPort);
	std::cout << "Press Ctrl+C to stop\n"
			  << std::flush;

	const std::optional<std::string> error = ServiceFinder::Server::runNsdServer(config);
	if (error.has_value())
	{
		std::cerr << std::format("NSD server error: {}\n", *error);
		Network::shutdownSocketLib();
		return 1;
	}

	Network::shutdownSocketLib();
	return 0;
}
