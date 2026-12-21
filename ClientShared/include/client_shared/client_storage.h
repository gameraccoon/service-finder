// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "common_shared/cryptography/types/cipher_types.h"
#include "common_shared/cryptography/types/hash_types.h"
#include "common_shared/storage/lmdb_environment.h"

class ClientConfigStorage
{
public:
	struct ServerBinding
	{
		std::string serverName;
		std::string sharedSecret;

		// the field is ignored when adding the record
		uint8_t serverIdx = 0;
	};

	struct ServerIdentificationHashData
	{
		Cryptography::HashResult hash;
		std::optional<Cryptography::CipherKey> encryptionKey;
		uint8_t serverIdx;
	};

	using ServerId = std::array<std::byte, 16>;

	struct ConfirmedServerListItem
	{
		ServerId serverId;
		std::string serverName;
	};

public:
	ClientConfigStorage(ClientConfigStorage&&) noexcept = default;
	ClientConfigStorage& operator=(ClientConfigStorage&&) noexcept = default;

	[[nodiscard]] static std::optional<ClientConfigStorage> openStorage(const std::filesystem::path& storageRootPath) noexcept;

	bool addConfirmedServerBinding(const ServerId& serverId, const ServerBinding& binding) noexcept;
	// returns server idx that needs to be used to clean other per-server data
	[[nodiscard]] std::optional<uint8_t> removeConfirmedServerBinding(const ServerId& serverId) noexcept;
	[[nodiscard]] std::optional<ServerBinding> getConfirmedServerBinding(const ServerId& serverId) noexcept;
	[[nodiscard]] std::vector<ConfirmedServerListItem> getAllConfirmedServers() noexcept;
	[[nodiscard]] bool hasConfirmedServerBinding(const ServerId& serverId) noexcept;

	void getAllIdentificationHashes(std::vector<ServerIdentificationHashData>& result);

	// we don't filter out files for servers above 64 (for performance considerations)
	[[nodiscard]] uint64_t getConfirmedServersAsBitmask() noexcept;

private:
	explicit ClientConfigStorage(Lmdb::ReadWriteEnvironment&& mEnvironment) noexcept;

private:
	Lmdb::ReadWriteEnvironment mEnvironment;
};

class ClientSentFilesStorage
{
public:
	ClientSentFilesStorage(ClientSentFilesStorage&&) noexcept = default;
	ClientSentFilesStorage& operator=(ClientSentFilesStorage&&) noexcept = default;

	[[nodiscard]] static std::optional<ClientSentFilesStorage> openStorage(const std::filesystem::path& storageRootPath) noexcept;

	// two calls to this function should never return the same key index for the same server, unless the period shifts
	[[nodiscard]] std::optional<uint32_t> consumeNextIdentificationKeyIndicesInPeriod(uint8_t serverIdx, uint32_t currentPeriodIndex, uint32_t count) noexcept;

private:
	explicit ClientSentFilesStorage(Lmdb::ReadWriteEnvironment&& mEnvironment) noexcept;

private:
	Lmdb::ReadWriteEnvironment mEnvironment;
};
