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

class ServerConfigStorage
{
public:
	struct ClientBinding
	{
		// can be changed on insertion if conflicts with other record names
		std::string clientName;
		Cryptography::HashResult identificationHash;
		Cryptography::CipherKey encryptionKey;
		uint16_t advertisedPort = 0;
	};

	using ConnectionIdx = uint32_t;

	struct ConfirmedClientListItem
	{
		ConnectionIdx connectionIdx;
		std::string clientName;
		uint16_t advertisedPort = 0;
	};

public:
	ServerConfigStorage(ServerConfigStorage&&) noexcept = default;
	ServerConfigStorage& operator=(ServerConfigStorage&&) noexcept = default;

	[[nodiscard]] static std::optional<ServerConfigStorage> openStorage(const std::filesystem::path& storageRootPath) noexcept;

	std::optional<ConnectionIdx> addConfirmedClientBinding(ClientBinding&& binding) noexcept;
	bool removeConfirmedClientBinding(ConnectionIdx connectionIdx) noexcept;
	bool setConfirmedClientAdvertisedPort(ConnectionIdx connectionIdx, uint16_t advertisedPort) noexcept;
	[[nodiscard]] std::optional<ClientBinding> getConfirmedClientBinding(ConnectionIdx connectionIdx) noexcept;
	[[nodiscard]] std::vector<ConfirmedClientListItem> getAllConfirmedClients() noexcept;
	[[nodiscard]] bool hasConfirmedClientBinding(ConnectionIdx connectionIdx) noexcept;

	void updateNsdIdentificationHashes(std::vector<Cryptography::HashResult>& inOutHashes, std::vector<Cryptography::CipherKey>& inOutEncryptionKeys, std::vector<uint16_t>& inOutPorts, std::vector<ConnectionIdx>& inOutIds, size_t& outNumAdded, std::vector<size_t>& inOutIdicesToRemove, const std::optional<uint32_t>& lastKnownVersion, std::optional<uint32_t>& outReadVersion) noexcept;

	[[nodiscard]] std::optional<std::array<uint32_t, 3>> getFirstIdentificationKeyIndexesInPeriods(ConnectionIdx connectionIdx, uint32_t currentPeriodIndex) noexcept;
	void consumeIdentificationKeyIndexesInPeriod(ConnectionIdx connectionIdx, uint32_t periodIndex, uint32_t lastIndexInPeriodToConsume) noexcept;

private:
	explicit ServerConfigStorage(Lmdb::ReadWriteEnvironment&& mEnvironment) noexcept;

private:
	Lmdb::ReadWriteEnvironment mEnvironment;
};
