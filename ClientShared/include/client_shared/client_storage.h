// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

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
	struct ServerData
	{
		Cryptography::HashResult identificationTagHash;
		Cryptography::CipherKey answerEncryptionKey;
	};

public:
	ClientConfigStorage(ClientConfigStorage&&) noexcept = default;
	ClientConfigStorage& operator=(ClientConfigStorage&&) noexcept = default;

	[[nodiscard]] static std::optional<ClientConfigStorage> openStorage(const std::filesystem::path& storageRootPath) noexcept;

	[[nodiscard]] bool addServerBinding(const std::string& serverName, const ServerData& serverData) noexcept;
	[[nodiscard]] bool removeServerBinding(const std::string& serverName) noexcept;
	[[nodiscard]] std::optional<ServerData> getServerBinding(const std::string& serverName) noexcept;
	[[nodiscard]] std::vector<std::string> getAllServers() noexcept;
	[[nodiscard]] bool hasServerBinding(const std::string& serverName) noexcept;

	void getAllIdentificationHashes(std::vector<ServerData>& result);

	// two calls to this function should never return the same key index for the same server, unless the period shifts
	[[nodiscard]] std::optional<uint32_t> consumeNextIdentificationKeyIndicesInPeriod(const std::string& serverName, uint32_t currentPeriodIndex, uint32_t count) noexcept;

private:
	explicit ClientConfigStorage(Lmdb::ReadWriteEnvironment&& mEnvironment) noexcept;

private:
	Lmdb::ReadWriteEnvironment mEnvironment;
};
