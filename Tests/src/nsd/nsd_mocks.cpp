// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "nsd/nsd_mocks.h"

void NsdTestMocks::setUp()
{
	Network::gTestDisableRealSockets = true;

	NsdInternalUtils::gOpenClientSocketMock = [this]() -> Network::RawSocket {
		std::scoped_lock l(dataMutex);
		clients.push_back(std::make_unique<ClientSocket>());
		clients.back()->clientIp = std::format("10.101.1.{}", clients.size());
		clients.back()->port = static_cast<uint16_t>(1000 + clients.size());
		if (!getAddressFromIpV4String(clients.back()->clientIp.c_str(), clients.back()->port, clients.back()->netAddress))
		{
			ADD_FAILURE() << "Can't generate address from client IP";
			return static_cast<Network::RawSocket>(-1);
		}
		return Network::RawSocket(clients.size() - 1);
	};
	NsdInternalUtils::gBindServerSocketMock = [this](Network::RawSocket socket, uint16_t port) {
		std::scoped_lock l(dataMutex);
		const size_t serverSocketIdx = static_cast<size_t>(socket);
		if (serverSocketIdx >= servers.size())
		{
			ADD_FAILURE() << "Unknown server connection";
			return;
		}
		if (servers[serverSocketIdx] == nullptr)
		{
			ADD_FAILURE() << "Trying to bind closed socket";
			return;
		}
		servers[serverSocketIdx]->port = port;
		if (!getAddressFromIpV4String(servers[serverSocketIdx]->serverIp.c_str(), servers[serverSocketIdx]->port, servers[serverSocketIdx]->netAddress))
		{
			ADD_FAILURE() << "Can't generate address from server IP";
			return;
		}
	};
	NsdInternalUtils::gBroadcastRequestMock = [this](Network::RawSocket socket, std::span<const std::byte> data, const uint16_t port) -> int {
		std::scoped_lock l(dataMutex);
		const size_t clientSocketIdx = static_cast<size_t>(socket);
		for (auto& server : servers)
		{
			if (server != nullptr)
			{
				server->requestPipe.sendEmplace(clientSocketIdx, port, std::vector(data.begin(), data.end()));
			}
		}
		return static_cast<int>(data.size());
	};
	NsdInternalUtils::gRecvRequestMock = [this](const Network::RawSocket socket, std::span<std::byte> inOutBuffer, NsdInternalUtils::NetworkAddressKey& outNetAddress) -> int {
		std::unique_lock lock(dataMutex);
		const size_t serverSocketIdx = static_cast<size_t>(socket);
		if (serverSocketIdx >= servers.size())
		{
			ADD_FAILURE() << "Unknown server connection";
			return -1;
		}

		// imitate waiting on recv
		std::optional<RequestMessage> message;
		while (true)
		{
			if (std::chrono::steady_clock::now() > timeoutTime)
			{
				return -1;
			}

			// the "socket" is "closed"
			if (servers[serverSocketIdx] == nullptr)
			{
				return -1;
			}

			message = servers[serverSocketIdx]->requestPipe.tryRecv();
			if (message.has_value())
			{
				// message is for this server
				if (message->port == servers[serverSocketIdx]->port)
				{
					break;
				}
			}

			lock.unlock();
			std::this_thread::yield();
			lock.lock();
		}

		if (message->data.size() > inOutBuffer.size())
		{
			ADD_FAILURE() << "Too long message";
			return 0;
		}
		const size_t clientSocketIdx = message->clientSocketIdx;
		if (clientSocketIdx >= clients.size())
		{
			ADD_FAILURE() << "Unknown client connection";
			return 0;
		}
		std::copy(message->data.begin(), message->data.end(), inOutBuffer.begin());
		outNetAddress = clients[clientSocketIdx]->netAddress;
		return static_cast<int>(message->data.size());
	};
	NsdInternalUtils::gSendAnswerMock = [this](const Network::RawSocket socket, std::span<const std::byte> data, const NsdInternalUtils::NetworkAddressKey& netAddress) -> int {
		std::scoped_lock l(dataMutex);
		const size_t serverSocketIdx = static_cast<size_t>(socket);
		if (serverSocketIdx >= servers.size())
		{
			ADD_FAILURE() << "Unknown server connection";
			return -1;
		}
		if (servers[serverSocketIdx] == nullptr)
		{
			return -1;
		}
		for (auto& client : clients)
		{
			if (client->netAddress == netAddress)
			{
				client->answerMessagePipe.sendEmplace(serverSocketIdx, std::vector(data.begin(), data.end()));
				break;
			}
		}

		// UDP message got sent to nowhere, not an error
		return static_cast<int>(data.size());
	};
	NsdInternalUtils::gRecvAnswerMock = [this](const Network::RawSocket socket, std::span<std::byte> inOutBuffer, NsdInternalUtils::NetworkAddressKey& outNetAddress) -> int {
		std::scoped_lock l(dataMutex);
		if (std::chrono::steady_clock::now() > timeoutTime)
		{
			clientStopSignal = true;
			return -1;
		}

		const size_t clientSocketIdx = static_cast<size_t>(socket);
		if (clientSocketIdx >= clients.size())
		{
			ADD_FAILURE() << "Unknown client connection";
			return -1;
		}
		std::optional<AnswerMessage> message = clients[clientSocketIdx]->answerMessagePipe.tryRecv();
		if (!message.has_value())
		{
			return -1;
		}
		if (message->data.size() > inOutBuffer.size())
		{
			ADD_FAILURE() << "Too long message";
			return 0;
		}
		const size_t serverSocketIdx = message->serverSocketIdx;
		if (serverSocketIdx >= servers.size())
		{
			ADD_FAILURE() << "Unknown server connection";
			return 0;
		}
		if (servers[serverSocketIdx] == nullptr)
		{
			return 0;
		}
		std::copy(message->data.begin(), message->data.end(), inOutBuffer.begin());
		outNetAddress = servers[serverSocketIdx]->netAddress;
		return static_cast<int>(message->data.size());
	};
	NsdInternalUtils::gGetTagRotationPeriodMock = [this]() {
		return currentKeyRotationPeriod;
	};

	NsdUtils::gOpenServerSocketMock = [this]() -> std::variant<Network::RawSocket, std::string> {
		const Network::RawSocket socket = openListenServerSocket("10.101.2.1");
		std::scoped_lock l(dataMutex);
		hookedServerSocketIdx = static_cast<size_t>(socket);
		return socket;
	};
}

void NsdTestMocks::tearDown()
{
	Network::gTestDisableRealSockets = false;

	NsdInternalUtils::gOpenClientSocketMock = nullptr;
	NsdInternalUtils::gBindServerSocketMock = nullptr;
	NsdInternalUtils::gBroadcastRequestMock = nullptr;
	NsdInternalUtils::gRecvRequestMock = nullptr;
	NsdInternalUtils::gSendAnswerMock = nullptr;
	NsdInternalUtils::gRecvAnswerMock = nullptr;
	NsdInternalUtils::gGetTagRotationPeriodMock = nullptr;
	NsdUtils::gOpenServerSocketMock = nullptr;

	clients.clear();
	servers.clear();
	hookedServerSocketIdx.reset();
}

Network::RawSocket NsdTestMocks::openListenServerSocket(const char* serverIp)
{
	std::scoped_lock l(dataMutex);
	servers.push_back(std::make_unique<ServerSocket>());
	servers.back()->serverIp = serverIp;
	return Network::RawSocket(servers.size() - 1);
}

void NsdTestMocks::closeServerSocket(const size_t serverSocketIdx)
{
	std::scoped_lock l(dataMutex);
	if (serverSocketIdx >= servers.size())
	{
		ADD_FAILURE() << "Unknown server connection";
		return;
	}
	servers[serverSocketIdx] = nullptr;
}

void NsdTestMocks::closeHookedServerSocket()
{
	if (!hookedServerSocketIdx.has_value())
	{
		ADD_FAILURE() << "No server socket was opened through NsdUtils::openNsdServerSocket";
		return;
	}

	closeServerSocket(*hookedServerSocketIdx);
	hookedServerSocketIdx.reset();
}

void NsdTestMocks::setCurrentKeyRotationPeriod(int32_t newPeriod)
{
	currentKeyRotationPeriod = newPeriod;
}

bool NsdTestMocks::getAddressFromIpV4String(const char* address, uint16_t port, NsdInternalUtils::NetworkAddressKey& outNetAddress)
{
	if (address == nullptr)
	{
		return false;
	}

	sockaddr_in addr{};
	addr.sin_family = AF_INET;
	addr.sin_port = htons(port);
	const int errCode = inet_pton(AF_INET, address, &addr.sin_addr);
	switch (errCode)
	{
	[[unlikely]] case -1:
	[[unlikely]] case 0:
		return false;
	[[likely]] default:
		break;
	}
	static_assert(sizeof(sockaddr_in) <= sizeof(sockaddr), "sockaddr is too small for sockaddr_in");
	std::memcpy(&outNetAddress.addr, &addr, sizeof(addr));
	outNetAddress.addrLen = sizeof(addr);
	return true;
}
