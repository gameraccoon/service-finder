// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

#include "server_service/service_logic.h"

#include "common_shared/cryptography/utils/identification_tags.h"
#include "common_shared/network/utils.h"

namespace
{
	void printUsage()
	{
		std::cerr
			<< "Usage: ServerService [--workingDir <path>] [--discoveryPort <port>] [--tagsPerPeriod <count>]\n";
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

	bool parseTagsPerPeriod(const char* text, size_t& tagsPerPeriod)
	{
		const char* end = text + std::strlen(text);
		size_t parsedValue = 0;
		const auto [parseEnd, error] = std::from_chars(text, end, parsedValue);
		if (error != std::errc{} || parseEnd != end)
		{
			return false;
		}

		if (!Cryptography::IdentificationTagMap::isValidTagsPerPeriod(parsedValue))
		{
			return false;
		}

		tagsPerPeriod = parsedValue;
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
		else if (argument == "--tagsPerPeriod")
		{
			if (++i >= argc || !parseTagsPerPeriod(argv[i], config.tagsPerPeriod))
			{
				if (i >= argc)
				{
					std::cerr << "Error: --tagsPerPeriod requires a value.\n";
				}
				else
				{
					std::cerr << std::format(
						"Error: --tagsPerPeriod '{}' must be a positive multiple of {} and at most {}.\n",
						argv[i],
						Cryptography::IdentificationTagMap::kTagsPerHashBlock,
						Cryptography::IdentificationTagMap::kMaxTagsPerPeriod
					);
				}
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
		"Service Finder server started (workingDir='{}', discoveryPort={}, tagsPerPeriod={})\n",
		config.workingDir.string(),
		config.discoveryPort,
		config.tagsPerPeriod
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
