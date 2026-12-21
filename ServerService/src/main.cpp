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

#include "common_shared/network/utils.h"

#include "server_service/service_logic.h"

namespace
{
	void printUsage()
	{
		std::cerr
			<< "Usage: ServerService [--workingDir <path>] [--discoveryPort <port>] [--advertisedPort <port>]\n";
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
	ServerService::Config config;

	for (int i = 1; i < argc; ++i)
	{
		const std::string_view argument = argv[i];
		if (argument == "--workingDir")
		{
			if (++i >= argc || argv[i][0] == '\0')
			{
				printUsage();
				return 1;
			}
			config.workingDir = argv[i];
		}
		else if (argument == "--discoveryPort")
		{
			if (++i >= argc || !parsePort(argv[i], config.discoveryPort))
			{
				printUsage();
				return 1;
			}
		}
		else if (argument == "--advertisedPort")
		{
			if (++i >= argc || !parsePort(argv[i], config.advertisedPort))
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

	Network::initSocketLib();

	std::cout << std::format(
		"Service Finder server started (workingDir='{}', discoveryPort={}, advertisedPort={})\n",
		config.workingDir.string(),
		config.discoveryPort,
		config.advertisedPort
	) << std::flush;

	const std::optional<std::string> error = ServerService::startService(config);
	if (error.has_value())
	{
		std::cerr << std::format("Server error: {}\n", *error) << std::flush;
		Network::shutdownSocketLib();
		return 1;
	}

	Network::shutdownSocketLib();
	return 0;
}
