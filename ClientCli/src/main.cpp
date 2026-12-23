// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <charconv>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "common_shared/network/utils.h"
#include "common_shared/nsd/nsd_utils.h"
#include "common_shared/nsd/service_finder_config.h"
#include "common_shared/utils/console_input.h"

#include "client_shared/client_connection_helpers.h"
#include "client_shared/client_storage.h"
#include "client_shared/nsd_client.h"

namespace
{
	enum class Operation
	{
		None,
		Add,
		List,
		Remove,
		Resolve,
	};

	class SocketLibGuard
	{
	public:
		SocketLibGuard()
		{
			Network::initSocketLib();
		}

		~SocketLibGuard()
		{
			Network::shutdownSocketLib();
		}

		SocketLibGuard(const SocketLibGuard&) = delete;
		SocketLibGuard& operator=(const SocketLibGuard&) = delete;
	};

	bool parsePort(const char* text, uint16_t& port)
	{
		const char* end = text + std::strlen(text);
		uint32_t parsedValue = 0;
		const auto [parseEnd, error] = std::from_chars(text, end, parsedValue);
		if (error != std::errc{} || parseEnd != end || parsedValue == 0 || parsedValue > 65535)
		{
			return false;
		}

		port = static_cast<uint16_t>(parsedValue);
		return true;
	}

	void printUsage()
	{
		std::cerr
			<< "Usage:\n"
			<< "  ClientCli --add <server-name> [--workingDir <path>]\n"
			<< "  ClientCli --list [--workingDir <path>]\n"
			<< "  ClientCli --remove <server-name> [--workingDir <path>]\n"
			<< "  ClientCli --resolve <server-name> [--discoveryPort <port>] [--workingDir <path>]\n";
	}

	int addServer(ClientConfigStorage& storage, const std::string& serverName)
	{
		const std::optional<std::string> sharedSecret = CommonUtils::readLine(
			std::format("Enter shared secret for server '{}': ", serverName)
		);
		if (!sharedSecret.has_value())
		{
			std::cerr << "Failed to read the shared secret\n";
			return 1;
		}
		if (sharedSecret->empty())
		{
			std::cerr << "Shared secret can't be empty\n";
			return 1;
		}

		const ClientConfigStorage::ServerData serverData = ClientShared::deriveServerDataFromSharedSecret(*sharedSecret);
		if (!storage.addServerBinding(serverName, serverData))
		{
			std::cerr << std::format("Failed to add server '{}'\n", serverName);
			return 1;
		}

		std::cout << std::format("Added server '{}'\n", serverName);
		return 0;
	}

	int listServers(ClientConfigStorage& storage)
	{
		const std::vector<std::string> servers = storage.getAllServers();
		if (servers.empty())
		{
			std::cout << "No servers configured\n";
			return 0;
		}

		for (const std::string& server : servers)
		{
			std::cout << std::format("{}\n", server);
		}
		return 0;
	}

	int removeServer(ClientConfigStorage& storage, const std::string& serverName)
	{
		if (!storage.removeServerBinding(serverName))
		{
			std::cerr << std::format("Server name '{}' is not recognised. use --list\n", serverName);
			return 1;
		}

		std::cout << std::format("Removed server '{}'\n", serverName);
		return 0;
	}

	int resolveServer(ClientConfigStorage& storage, const std::string& serverName, const uint16_t discoveryPort)
	{
		std::optional<ClientConfigStorage::ServerData> binding = storage.getServerBinding(serverName);
		if (!binding.has_value())
		{
			std::cerr << std::format("Server name '{}' is not recognised. use --list\n", serverName);
			return 1;
		}

		ServiceFinder::Client::NsdClientConfig config;
		config.discoveryPort = discoveryPort;
		config.serverData = std::move(*binding);
		config.periodIndex = NsdUtils::getCurrentTagRotationPeriod();

		const uint32_t tagCount = static_cast<uint32_t>(config.clientTagCount * static_cast<size_t>(config.broadcastCount));
		const std::optional<uint32_t> firstTagIndexInPeriod = storage.consumeNextIdentificationKeyIndicesInPeriod(serverName, static_cast<uint32_t>(config.periodIndex), tagCount);
		if (!firstTagIndexInPeriod.has_value())
		{
			std::cerr << std::format("Failed to reserve identification tags for server '{}'\n", serverName);
			return 1;
		}
		config.firstTagIndexInPeriod = *firstTagIndexInPeriod;

		const SocketLibGuard socketGuard;
		std::optional<NsdUtils::DiscoveryResult> result;
		const std::optional<std::string> error = ServiceFinder::Client::runNsdClient(
			config,
			[&result](NsdUtils::DiscoveryResult&& discoveryResult) {
				if (discoveryResult.state == NsdUtils::DiscoveryState::Added && !result.has_value())
				{
					result.emplace(std::move(discoveryResult));
				}
			}
		);
		if (error.has_value())
		{
			std::cerr << std::format("Resolve error: {}\n", *error);
			return 1;
		}
		if (!result.has_value())
		{
			std::cerr << std::format("Server '{}' was not found on the network\n", serverName);
			return 1;
		}

		std::cout << result->address.toString() << '\n';
		return 0;
	}
} // namespace

int main(int argc, char** argv)
{
	Operation operation = Operation::None;
	std::string name;
	std::filesystem::path workingDir = ".";
	uint16_t discoveryPort = ServiceFinder::kDiscoveryPort;
	bool hasCustomDiscoveryPort = false;

	for (int i = 1; i < argc; ++i)
	{
		const std::string_view argument = argv[i];
		if (argument == "--add" || argument == "--remove" || argument == "--resolve")
		{
			if (operation != Operation::None || ++i >= argc)
			{
				printUsage();
				return 1;
			}

			name = argv[i];
			if (argument == "--add")
			{
				operation = Operation::Add;
			}
			else if (argument == "--remove")
			{
				operation = Operation::Remove;
			}
			else
			{
				operation = Operation::Resolve;
			}
		}
		else if (argument == "--list")
		{
			if (operation != Operation::None)
			{
				printUsage();
				return 1;
			}
			operation = Operation::List;
		}
		else if (argument == "--workingDir")
		{
			if (++i >= argc || argv[i][0] == '\0')
			{
				printUsage();
				return 1;
			}
			workingDir = argv[i];
		}
		else if (argument == "--discoveryPort")
		{
			if (++i >= argc || !parsePort(argv[i], discoveryPort))
			{
				printUsage();
				return 1;
			}
			hasCustomDiscoveryPort = true;
		}
		else
		{
			printUsage();
			return 1;
		}
	}

	if (operation == Operation::None || ((operation != Operation::List) && name.empty()))
	{
		printUsage();
		return 1;
	}
	if (hasCustomDiscoveryPort && operation != Operation::Resolve)
	{
		printUsage();
		return 1;
	}

	std::optional<ClientConfigStorage> storage = ClientConfigStorage::openStorage(workingDir);
	if (!storage.has_value())
	{
		std::cerr << std::format("Failed to open client config storage in '{}'\n", workingDir.string());
		return 1;
	}

	switch (operation)
	{
	case Operation::Add:
		return addServer(*storage, name);
	case Operation::List:
		return listServers(*storage);
	case Operation::Remove:
		return removeServer(*storage, name);
	case Operation::Resolve:
		return resolveServer(*storage, name, discoveryPort);
	case Operation::None:
		break;
	}

	printUsage();
	return 1;
}
