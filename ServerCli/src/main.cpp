// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <filesystem>
#include <format>
#include <iostream>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "common_shared/cryptography/utils/secret_derivation.h"
#include "common_shared/utils/console_input.h"

#include "server_shared/server_storage.h"

namespace
{
	enum class Operation
	{
		None,
		Add,
		List,
		Remove,
		SetPort,
	};

	void printUsage()
	{
		std::cerr
			<< "Usage:\n"
			<< "  ServerCli --add <client-name> [--port <port>] [--workingDir <path>]\n"
			<< "  ServerCli --list [--workingDir <path>]\n"
			<< "  ServerCli --remove <client-name> [--workingDir <path>]\n"
			<< "  ServerCli --set-port <client-name> --port <port> [--workingDir <path>]\n";
	}

	int addClient(ServerConfigStorage& storage, const std::string& clientName, std::optional<uint16_t> advertisedPort)
	{
		const std::optional<std::string> sharedSecret = CommonUtils::readLine(
			std::format("Enter shared secret for client '{}': ", clientName)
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

		ServiceFinder::Secrets::NsdCredentials credentials = ServiceFinder::Secrets::deriveNsdCredentials(*sharedSecret);
		ServerConfigStorage::ClientBinding binding{
			clientName,
			std::move(credentials.identificationHash),
			std::move(credentials.encryptionKey),
			advertisedPort.value_or(0)
		};
		const std::optional<ServerConfigStorage::ConnectionIdx> connectionIdx = storage.addConfirmedClientBinding(std::move(binding));
		if (!connectionIdx.has_value())
		{
			std::cerr << std::format("Failed to add client '{}'\n", clientName);
			return 1;
		}

		const std::optional<ServerConfigStorage::ClientBinding> storedBinding = storage.getConfirmedClientBinding(*connectionIdx);
		const std::string& resolvedName = storedBinding.has_value() ? storedBinding->clientName : clientName;
		std::cout << std::format("Added client '{}'\n", resolvedName);
		if (resolvedName != clientName)
		{
			std::cout << std::format("The name was changed to avoid a conflict with an existing client\n");
		}
		return 0;
	}

	int listClients(ServerConfigStorage& storage)
	{
		const std::vector<ServerConfigStorage::ConfirmedClientListItem> clients = storage.getAllConfirmedClients();
		if (clients.empty())
		{
			std::cout << "No clients configured\n";
			return 0;
		}

		for (const ServerConfigStorage::ConfirmedClientListItem& client : clients)
		{
			std::cout << std::format("{} (port {})\n", client.clientName, client.advertisedPort);
		}
		return 0;
	}

	int removeClient(ServerConfigStorage& storage, const std::string& clientName)
	{
		const std::vector<ServerConfigStorage::ConfirmedClientListItem> clients = storage.getAllConfirmedClients();
		const auto it = std::find_if(
			clients.begin(),
			clients.end(),
			[&clientName](const ServerConfigStorage::ConfirmedClientListItem& client) {
				return client.clientName == clientName;
			}
		);
		if (it == clients.end())
		{
			std::cerr << std::format("Client name '{}' is not recognised. use --list\n", clientName);
			return 1;
		}

		if (!storage.removeConfirmedClientBinding(it->connectionIdx))
		{
			std::cerr << std::format("Failed to remove client '{}'\n", clientName);
			return 1;
		}

		std::cout << std::format("Removed client '{}'\n", clientName);
		return 0;
	}

	int setPort(ServerConfigStorage& storage, const std::string& clientName, uint16_t advertisedPort)
	{
		const std::vector<ServerConfigStorage::ConfirmedClientListItem> clients = storage.getAllConfirmedClients();
		const auto it = std::find_if(
			clients.begin(),
			clients.end(),
			[&clientName](const ServerConfigStorage::ConfirmedClientListItem& client) {
				return client.clientName == clientName;
			}
		);
		if (it == clients.end())
		{
			std::cerr << std::format("Client name '{}' is not recognised. use --list\n", clientName);
			return 1;
		}

		if (!storage.setConfirmedClientAdvertisedPort(it->connectionIdx, advertisedPort))
		{
			std::cerr << std::format("Failed to set the advertised port for client '{}'\n", clientName);
			return 1;
		}

		std::cout << std::format("Set the advertised port of client '{}' to {}\n", clientName, advertisedPort);
		return 0;
	}
} // namespace

int main(int argc, char** argv)
{
	Operation operation = Operation::None;
	std::string name;
	std::optional<uint16_t> advertisedPort;
	std::filesystem::path workingDir = ".";

	for (int i = 1; i < argc; ++i)
	{
		const std::string_view argument = argv[i];
		if (argument == "--add" || argument == "--remove" || argument == "--set-port")
		{
			if (operation != Operation::None || ++i >= argc)
			{
				printUsage();
				return 1;
			}

			name = argv[i];
			operation = argument == "--add" ? Operation::Add : (argument == "--remove" ? Operation::Remove : Operation::SetPort);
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
		else if (argument == "--port")
		{
			if ((operation != Operation::Add && operation != Operation::SetPort) || advertisedPort.has_value() || ++i >= argc)
			{
				printUsage();
				return 1;
			}

			const std::string_view portArgument = argv[i];
			unsigned long parsedPort = 0;
			std::from_chars_result result = std::from_chars(portArgument.data(), portArgument.data() + portArgument.size(), parsedPort);
			if (result.ec != std::errc() || parsedPort > std::numeric_limits<uint16_t>::max())
			{
				printUsage();
				return 1;
			}
			advertisedPort = static_cast<uint16_t>(parsedPort);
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
		else
		{
			printUsage();
			return 1;
		}
	}

	if (operation == Operation::None || ((operation == Operation::Add || operation == Operation::Remove || operation == Operation::SetPort) && name.empty()))
	{
		printUsage();
		return 1;
	}

	if (operation == Operation::SetPort && !advertisedPort.has_value())
	{
		printUsage();
		return 1;
	}

	std::optional<ServerConfigStorage> storage = ServerConfigStorage::openStorage(workingDir);
	if (!storage.has_value())
	{
		std::cerr << std::format("Failed to open server config storage in '{}'\n", workingDir.string());
		return 1;
	}

	switch (operation)
	{
	case Operation::Add:
		return addClient(*storage, name, advertisedPort);
	case Operation::List:
		return listClients(*storage);
	case Operation::Remove:
		return removeClient(*storage, name);
	case Operation::SetPort:
		return setPort(*storage, name, *advertisedPort);
	case Operation::None:
		break;
	}

	printUsage();
	return 1;
}
