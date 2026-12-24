// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "server_shared/server_storage.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <string_view>

#include "common_shared/cryptography/utils/random.h"
#include "common_shared/debug/assert.h"
#include "common_shared/serialization/number_serialization.h"
#include "common_shared/serialization/serialization_helpers.h"
#include "common_shared/storage/lmdb_helpers.h"

#include "server_shared/server_storage_versioning.h"

namespace ServerStorageInternal
{
	static constexpr std::string_view ServerConfigStorageEnviromentName = "server_config_storage";
	static constexpr std::zstring_view ConfirmedDatabaseName = "confirmed";
	static constexpr std::zstring_view ConfigDatabaseName = "config";
	static constexpr std::zstring_view IdentificationTagIndicesDatabaseName = "tagIndices";
	static constexpr std::zstring_view ClientBindingVersionDatabaseName = "clientBindingVersion";
	static constexpr std::array<std::byte, 1> ClientBindingVersionKey = { std::byte(0x00) };

	static bool serializeConfirmedBinding(
		std::span<std::byte> outBuffer,
		std::string_view clientName,
		const Cryptography::HashResult& identificationHash,
		const Cryptography::CipherKey& encryptionKey,
		uint16_t advertisedPort
	) noexcept
	{
		Serialization::GenericSerializationWrapper serializer{ outBuffer };
		if (!serializer.writeShortString(clientName, "clientName")) { return false; }
		if (!serializer.writeFixedData(identificationHash, "identificationHash")) { return false; }
		if (!serializer.writeFixedData(encryptionKey, "encryptionKey")) { return false; }
		if (!serializer.writeUint16(advertisedPort, "advertisedPort")) { return false; }
		return serializer.getBytesWritten() == outBuffer.size();
	}

	static bool deserializeConfirmedBinding(
		std::span<const std::byte> buffer,
		std::string& outClientName,
		Cryptography::HashResult& outIdentificationHash,
		Cryptography::CipherKey& outEncryptionKey,
		uint16_t& outAdvertisedPort
	) noexcept
	{
		Serialization::GenericDeserializationWrapper deserializer{ buffer };
		if (!deserializer.readShortString(outClientName, "clientName")) { return false; }
		if (!deserializer.readFixedData(outIdentificationHash, "identificationHash")) { return false; }
		if (!deserializer.readFixedData(outEncryptionKey, "encryptionKey")) { return false; }
		if (!deserializer.readUint16(outAdvertisedPort, "advertisedPort")) { return false; }
		return deserializer.getBytesRead() == buffer.size();
	}

	[[nodiscard]] static bool incrementClientBindingVersion(Lmdb::ReadWriteTransaction& transaction) noexcept
	{
		Lmdb::Result<Lmdb::ReadWriteDatabase> databaseResult = Lmdb::ReadWriteDatabase::open(transaction, ClientBindingVersionDatabaseName);
		if (databaseResult.isError())
		{
			return false;
		}

		Lmdb::ReadWriteDatabase&& database = databaseResult.consumeResult();

		std::array<std::byte, sizeof(uint32_t)> value;
		size_t bytesRead = 0;
		uint32_t currentValue = 0;
		const Lmdb::ReturnCode returnCode = database.get(ClientBindingVersionKey, value, bytesRead);
		if (returnCode == Lmdb::ReturnCode::Success)
		{
			if (bytesRead != value.size()) [[unlikely]]
			{
				reportDebugError("Unexpected client binding version value size {}", bytesRead);
				return false;
			}

			currentValue = Serialization::readUint32(value);
		}
		else if (returnCode != Lmdb::ReturnCode::NotFound) [[unlikely]]
		{
			reportDebugError("Could not read client binding version");
			return false;
		}

		// wraps around to 0 on overflow
		Serialization::writeUint32(value, currentValue + 1);
		const Lmdb::ReturnCode putReturnCode = database.put(ClientBindingVersionKey, value);
		if (putReturnCode != Lmdb::ReturnCode::Success) [[unlikely]]
		{
			reportDebugError("Could not write client binding version");
			return false;
		}

		return true;
	}
} // namespace ServerStorageInternal

std::optional<ServerConfigStorage> ServerConfigStorage::openStorage(const std::filesystem::path& storageRootPath) noexcept
{
	static constexpr size_t maxNamedDatabases = 5;

	Lmdb::StorageUpdater updater = ServerStorageVersioning::createServerConfigStorageUpdater();

	std::filesystem::path dbPath = storageRootPath / ServerStorageInternal::ServerConfigStorageEnviromentName;
	Lmdb::Result<Lmdb::ReadWriteEnvironment> envResult = Lmdb::ReadWriteEnvironment::open(dbPath, maxNamedDatabases, updater);

	if (envResult.isError())
	{
		switch (envResult.getError())
		{
		case Lmdb::ReturnCode::Corrupted:
		case Lmdb::ReturnCode::InvalidFile:
		case Lmdb::ReturnCode::Panic:
		case Lmdb::ReturnCode::Problem:
			// on fatal problems just recreate the DB
			std::filesystem::remove_all(dbPath);
			envResult = Lmdb::ReadWriteEnvironment::open(dbPath, maxNamedDatabases, updater);
			break;
		default:
			break;
		}
	}

	// ToDo: on non-fatal problems wait and try again

	if (envResult.isError())
	{
		return std::nullopt;
	}

	return ServerConfigStorage(envResult.consumeResult());
}

std::optional<ServerConfigStorage::ConnectionIdx> ServerConfigStorage::addConfirmedClientBinding(ClientBinding&& binding) noexcept
{
	Lmdb::Result<Lmdb::ReadWriteSingleDbWrapper> wrapper = Lmdb::openReadWriteSingleDbTransaction(mEnvironment, ServerStorageInternal::ConfirmedDatabaseName);
	if (wrapper.isError())
	{
		return std::nullopt;
	}

	Lmdb::Result<Lmdb::ReadWriteCursor> cursor = Lmdb::ReadWriteCursor::open(wrapper->transaction, wrapper->database);
	if (cursor.isError())
	{
		return std::nullopt;
	}

	// find if we have a client name collision
	std::string resolvedClientName = std::move(binding.clientName);
	ConnectionIdx lastOccupiedIndex = std::numeric_limits<ConnectionIdx>::max();
	ConnectionIdx firstFreeIndex = std::numeric_limits<ConnectionIdx>::max();
	Lmdb::ReturnCode returnCode = cursor->first();
	if (returnCode == Lmdb::ReturnCode::Success)
	{
		std::string tempProcessedClientName;
		bool hadConflict = false;
		std::vector<uint32_t> sortedConflictingNumbers;
		Lmdb::Result<Lmdb::CursorDataView> view = cursor->viewCurrent();
		while (view.isValid())
		{
			if (view->key.size() < sizeof(ConnectionIdx))
			{
				reportDebugError("Unexpected key size {}", view->key.size());
				continue;
			}

			// the keys are sorted asc (big endian serialization => lexicographical byte sorting)
			const ConnectionIdx currentIndex = Serialization::readUint32(view->key);
			if (firstFreeIndex == std::numeric_limits<ConnectionIdx>::max() && lastOccupiedIndex != std::numeric_limits<ConnectionIdx>::max() && currentIndex > lastOccupiedIndex + 1)
			{
				firstFreeIndex = lastOccupiedIndex + 1;
			}
			lastOccupiedIndex = currentIndex;

			if (view->value.size() > 1)
			{
				Serialization::GenericDeserializationWrapper deserializer{ view->value };
				if (!deserializer.readShortString(tempProcessedClientName, "clientName"))
				{
					reportDebugError("Could not read client name from the database");
					return std::nullopt;
				}

				if (tempProcessedClientName.starts_with(resolvedClientName))
				{
					if (tempProcessedClientName.size() == resolvedClientName.size())
					{
						// same string, needs resolution
						hadConflict = true;
					}
					else if (tempProcessedClientName.size() > resolvedClientName.size() + 1
							 && tempProcessedClientName[resolvedClientName.size()] == '_'
							 && std::all_of(tempProcessedClientName.begin() + resolvedClientName.size() + 1, tempProcessedClientName.end(), [](char c) {
									return c >= '0' && c <= '9';
								}))
					{
						hadConflict = true;
						sortedConflictingNumbers.push_back(std::atoi(tempProcessedClientName.c_str() + resolvedClientName.size() + 1));
					}
				}
			}

			if (cursor->next() != Lmdb::ReturnCode::Success) [[unlikely]]
			{
				break;
			}
			view = cursor->viewCurrent();
		}

		if (hadConflict)
		{
			std::sort(sortedConflictingNumbers.begin(), sortedConflictingNumbers.end());
			uint32_t conflictingIndex = 1;
			for (uint32_t existingIndex : sortedConflictingNumbers)
			{
				if (existingIndex == conflictingIndex)
				{
					++conflictingIndex;
				}
				else if (existingIndex > conflictingIndex)
				{
					break;
				}
			}

			resolvedClientName += "_" + std::to_string(conflictingIndex);
		}
	}

	if (firstFreeIndex == std::numeric_limits<ConnectionIdx>::max())
	{
		if (lastOccupiedIndex == std::numeric_limits<ConnectionIdx>::max())
		{
			// no records, start from 0
			firstFreeIndex = 0;
		}
		else
		{
			if (lastOccupiedIndex >= std::numeric_limits<ConnectionIdx>::max() - 1) [[unlikely]]
			{
				reportReleaseError("No free indices left, can't create a client record");
				return std::nullopt;
			}
			firstFreeIndex = lastOccupiedIndex + 1;
		}
	}

	std::vector<std::byte> data;
	data.resize(
		1 // client name size
		+ resolvedClientName.size()
		+ Cryptography::HASHLEN
		+ Cryptography::CipherKeySize
		+ sizeof(uint16_t) // advertised port
	);
	if (!ServerStorageInternal::serializeConfirmedBinding(data, resolvedClientName, binding.identificationHash, binding.encryptionKey, binding.advertisedPort))
	{
		return std::nullopt;
	}

	std::array<std::byte, sizeof(ConnectionIdx)> keyBuffer;
	Serialization::writeUint32(keyBuffer, firstFreeIndex);
	returnCode = wrapper->database.put(keyBuffer, data);
	if (returnCode != Lmdb::ReturnCode::Success)
	{
		return std::nullopt;
	}

	if (!ServerStorageInternal::incrementClientBindingVersion(wrapper->transaction))
	{
		return std::nullopt;
	}

	returnCode = wrapper->commitTransaction(std::move(*cursor));

	if (returnCode != Lmdb::ReturnCode::Success)
	{
		return std::nullopt;
	}

	return firstFreeIndex;
}

bool ServerConfigStorage::removeConfirmedClientBinding(const ConnectionIdx connectionIdx) noexcept
{
	Lmdb::Result<Lmdb::ReadWriteSingleDbWrapper> wrapper = Lmdb::openReadWriteSingleDbTransaction(mEnvironment, ServerStorageInternal::ConfirmedDatabaseName);
	if (wrapper.isError()) [[unlikely]]
	{
		return false;
	}

	std::array<std::byte, sizeof(ConnectionIdx)> key;
	Serialization::writeUint32(key, connectionIdx);
	Lmdb::ReturnCode returnCode = wrapper->database.deleteKey(key);
	if (returnCode != Lmdb::ReturnCode::Success) [[unlikely]]
	{
		return false;
	}

	if (!ServerStorageInternal::incrementClientBindingVersion(wrapper->transaction)) [[unlikely]]
	{
		return false;
	}

	returnCode = wrapper->commitTransactionNoCursors();
	if (returnCode != Lmdb::ReturnCode::Success) [[unlikely]]
	{
		return false;
	}

	return true;
}

bool ServerConfigStorage::setConfirmedClientAdvertisedPort(const ConnectionIdx connectionIdx, const uint16_t advertisedPort) noexcept
{
	Lmdb::Result<Lmdb::ReadWriteSingleDbWrapper> wrapper = Lmdb::openReadWriteSingleDbTransaction(mEnvironment, ServerStorageInternal::ConfirmedDatabaseName);
	if (wrapper.isError()) [[unlikely]]
	{
		return false;
	}

	std::array<std::byte, sizeof(ConnectionIdx)> key;
	Serialization::writeUint32(key, connectionIdx);
	std::vector<std::byte> value;
	Lmdb::ReturnCode returnCode = wrapper->database.getDynamic(key, value);
	if (returnCode == Lmdb::ReturnCode::NotFound) [[unlikely]]
	{
		return false;
	}
	if (returnCode != Lmdb::ReturnCode::Success) [[unlikely]]
	{
		return false;
	}

	std::string clientName;
	Cryptography::HashResult identificationHash;
	Cryptography::CipherKey encryptionKey;
	uint16_t storedAdvertisedPort = advertisedPort;
	if (!ServerStorageInternal::deserializeConfirmedBinding(value, clientName, identificationHash, encryptionKey, storedAdvertisedPort)) [[unlikely]]
	{
		return false;
	}

	storedAdvertisedPort = advertisedPort;
	if (!ServerStorageInternal::serializeConfirmedBinding(value, clientName, identificationHash, encryptionKey, storedAdvertisedPort)) [[unlikely]]
	{
		return false;
	}

	returnCode = wrapper->database.put(key, value);
	if (returnCode != Lmdb::ReturnCode::Success) [[unlikely]]
	{
		return false;
	}

	if (!ServerStorageInternal::incrementClientBindingVersion(wrapper->transaction)) [[unlikely]]
	{
		return false;
	}

	returnCode = wrapper->commitTransactionNoCursors();
	if (returnCode != Lmdb::ReturnCode::Success) [[unlikely]]
	{
		return false;
	}

	return true;
}

std::optional<ServerConfigStorage::ClientBinding> ServerConfigStorage::getConfirmedClientBinding(const ConnectionIdx connectionIdx) noexcept
{
	Lmdb::Result<Lmdb::ReadOnlySingleDbWrapper> wrapper = Lmdb::openReadOnlySingleDbTransaction(mEnvironment, ServerStorageInternal::ConfirmedDatabaseName);
	if (wrapper.isError()) [[unlikely]]
	{
		return std::nullopt;
	}

	std::array<std::byte, sizeof(ConnectionIdx)> key;
	Serialization::writeUint32(key, connectionIdx);
	std::vector<std::byte> value;
	Lmdb::ReturnCode returnCode = wrapper->database.getDynamic(key, value);
	if (returnCode != Lmdb::ReturnCode::Success) [[unlikely]]
	{
		return std::nullopt;
	}

	ClientBinding result;
	if (!ServerStorageInternal::deserializeConfirmedBinding(value, result.clientName, result.identificationHash, result.encryptionKey, result.advertisedPort))
	{
		return std::nullopt;
	}

	return result;
}

std::vector<ServerConfigStorage::ConfirmedClientListItem> ServerConfigStorage::getAllConfirmedClients() noexcept
{
	std::vector<ServerConfigStorage::ConfirmedClientListItem> result;
	Lmdb::Result<Lmdb::ReadOnlySingleDbWrapper> wrapper = Lmdb::openReadOnlySingleDbTransaction(mEnvironment, ServerStorageInternal::ConfirmedDatabaseName);
	if (wrapper.isError()) [[unlikely]]
	{
		return result;
	}

	Lmdb::Result<Lmdb::ReadOnlyCursor> cursor = Lmdb::ReadOnlyCursor::open(wrapper->transaction, wrapper->database);
	if (cursor.isError())
	{
		return result;
	}

	Lmdb::ReturnCode returnCode = cursor->first();
	if (returnCode == Lmdb::ReturnCode::Success)
	{
		std::string tempProcessedClientName;
		Lmdb::Result<Lmdb::CursorDataView> view = cursor->viewCurrent();
		while (view.isValid())
		{
			if (view->key.size() == sizeof(ConnectionIdx)) [[likely]]
			{
				result.emplace_back();
				ConfirmedClientListItem& newItem = result.back();
				newItem.connectionIdx = Serialization::readUint32(view->key);

				Serialization::GenericDeserializationWrapper deserializer{ view->value };
				if (deserializer.readShortString(newItem.clientName, "clientName")) [[likely]]
				{
					if (deserializer.skipBytes(Cryptography::HASHLEN) && deserializer.skipBytes(Cryptography::CipherKeySize) && deserializer.readUint16(newItem.advertisedPort, "advertisedPort")) [[likely]]
					{
					}
					else [[unlikely]]
					{
						reportDebugError("Could not read the advertised port from the database");
						result.pop_back();
						break;
					}
				}
				else [[unlikely]]
				{
					reportDebugError("Could not read client name from the database");
					result.pop_back();
					break;
				}
			}
			else
			{
				reportDebugError("Unexpected key size {}", view->key.size());
			}

			if (cursor->next() != Lmdb::ReturnCode::Success) [[unlikely]]
			{
				break;
			}
			view = cursor->viewCurrent();
		}
	}

	return result;
}

bool ServerConfigStorage::hasConfirmedClientBinding(const ConnectionIdx connectionIdx) noexcept
{
	Lmdb::Result<Lmdb::ReadOnlySingleDbWrapper> wrapper = Lmdb::openReadOnlySingleDbTransaction(mEnvironment, ServerStorageInternal::ConfirmedDatabaseName);
	if (wrapper.isError()) [[unlikely]]
	{
		return false;
	}

	std::array<std::byte, sizeof(ConnectionIdx)> key;
	Serialization::writeUint32(key, connectionIdx);
	bool isFound = false;
	Lmdb::ReturnCode returnCode = wrapper->database.readValue(key, [&isFound](std::span<const std::byte>) {
		isFound = true;
	});
	if (returnCode != Lmdb::ReturnCode::Success) [[unlikely]]
	{
		return false;
	}
	return isFound;
}

void ServerConfigStorage::updateNsdIdentificationHashes(std::vector<Cryptography::HashResult>& inOutHashes, std::vector<Cryptography::CipherKey>& inOutEncryptionKeys, std::vector<uint16_t>& inOutPorts, std::vector<ConnectionIdx>& inOutIds, size_t& outNumAdded, std::vector<size_t>& inOutIdicesToRemove, const std::optional<uint32_t>& lastKnownVersion, std::optional<uint32_t>& outReadVersion) noexcept
{
	assertFatalRelease(inOutHashes.size() == inOutEncryptionKeys.size(), "Logical error: nsd hashes size desynced with encryption keys, this should never happen");
	assertFatalRelease(inOutPorts.size() == inOutEncryptionKeys.size(), "Logical error: nsd ports size desynced with encryption keys, this should never happen");

	outNumAdded = 0;
	outReadVersion = std::nullopt;

	Lmdb::Result<Lmdb::ReadOnlyTransaction> transactionResult = Lmdb::ReadOnlyTransaction::create(mEnvironment);
	if (transactionResult.isError())
	{
		return;
	}
	Lmdb::ReadOnlyTransaction transaction = transactionResult.consumeResult();

	std::optional<uint32_t> readVersion;
	{
		Lmdb::Result<Lmdb::ReadOnlyDatabase> versionDbResult = Lmdb::ReadOnlyDatabase::open(transaction, ServerStorageInternal::ClientBindingVersionDatabaseName);
		if (versionDbResult.isError())
		{
			if (versionDbResult.getError() != Lmdb::ReturnCode::NotFound) [[unlikely]]
			{
				reportDebugError("Could not open the client binding version database");
			}
		}
		else
		{
			Lmdb::ReadOnlyDatabase versionDatabase = versionDbResult.consumeResult();
			std::array<std::byte, sizeof(uint32_t)> value;
			size_t bytesRead = 0;
			const Lmdb::ReturnCode returnCode = versionDatabase.get(ServerStorageInternal::ClientBindingVersionKey, value, bytesRead);
			if (returnCode == Lmdb::ReturnCode::Success)
			{
				if (bytesRead != value.size()) [[unlikely]]
				{
					reportDebugError("Unexpected client binding version value size {}", bytesRead);
				}
				else
				{
					readVersion = Serialization::readUint32(value);
				}
			}
			else if (returnCode != Lmdb::ReturnCode::NotFound) [[unlikely]]
			{
				reportDebugError("Could not read client binding version");
			}
		}
	}

	if (lastKnownVersion.has_value() && readVersion.has_value() && *readVersion == *lastKnownVersion)
	{
		// bindings haven't changed since the last scan, nothing to add or remove
		outReadVersion = readVersion;
		return;
	}

	outReadVersion = readVersion;

	Lmdb::Result<Lmdb::ReadOnlyDatabase> databaseResult = Lmdb::ReadOnlyDatabase::open(transaction, ServerStorageInternal::ConfirmedDatabaseName);
	if (databaseResult.isError())
	{
		return;
	}
	Lmdb::ReadOnlyDatabase database = databaseResult.consumeResult();

	Lmdb::Result<Lmdb::ReadOnlyCursor> cursor = Lmdb::ReadOnlyCursor::open(transaction, database);
	if (cursor.isError())
	{
		return;
	}

	std::vector<uint32_t> existingKeys;
	const size_t initialSize = inOutHashes.size();

	Lmdb::ReturnCode returnCode = cursor->first();
	if (returnCode == Lmdb::ReturnCode::Success)
	{
		Lmdb::Result<Lmdb::CursorDataView> view = cursor->viewCurrent();
		while (view.isValid())
		{
			if (view->key.size() == sizeof(ConnectionIdx)) [[likely]]
			{
				// the keys are sorted asc (big endian serialization => lexicographical byte sorting)
				const ConnectionIdx currentIndex = Serialization::readUint32(view->key);
				existingKeys.push_back(currentIndex);

				if (std::find(inOutIds.begin(), inOutIds.end(), currentIndex) == inOutIds.end())
				{
					std::string clientName;
					Cryptography::HashResult identificationHash;
					Cryptography::CipherKey encryptionKey;
					uint16_t advertisedPort;
					if (!ServerStorageInternal::deserializeConfirmedBinding(view->value, clientName, identificationHash, encryptionKey, advertisedPort))
					{
						break;
					}

					inOutHashes.push_back(std::move(identificationHash));
					inOutEncryptionKeys.push_back(std::move(encryptionKey));
					inOutPorts.push_back(advertisedPort);
					inOutIds.push_back(currentIndex);

					++outNumAdded;
				}
			}
			else
			{
				reportDebugError("Unexpected key size {}", view->key.size());
			}

			if (cursor->next() != Lmdb::ReturnCode::Success) [[unlikely]]
			{
				break;
			}
			view = cursor->viewCurrent();
		}
	}

	for (size_t i = 0; i < initialSize; ++i)
	{
		if (std::find(existingKeys.begin(), existingKeys.end(), inOutIds[i]) == existingKeys.end())
		{
			if (std::find(inOutIdicesToRemove.begin(), inOutIdicesToRemove.end(), inOutIds[i]) == inOutIdicesToRemove.end())
			{
				inOutIdicesToRemove.push_back(i);
			}
		}
	}
}

[[nodiscard]] std::optional<std::array<uint32_t, 3>> ServerConfigStorage::getFirstIdentificationKeyIndexesInPeriods(ConnectionIdx connectionIdx, uint32_t currentPeriodIndex) noexcept
{
	Lmdb::Result<Lmdb::ReadWriteSingleDbWrapper> wrapper = Lmdb::openReadWriteSingleDbTransaction(mEnvironment, ServerStorageInternal::IdentificationTagIndicesDatabaseName);
	if (wrapper.isError()) [[unlikely]]
	{
		return std::nullopt;
	}

	std::array<std::byte, 4> key;
	Serialization::writeUint32(std::span(key).subspan(0, 4), connectionIdx);
	std::array<std::byte, sizeof(uint32_t) + sizeof(uint32_t) * 3> value;
	size_t bytesRead = 0;
	Lmdb::ReturnCode returnCode = wrapper->database.get(key, value, bytesRead);
	if (returnCode != Lmdb::ReturnCode::Success && returnCode != Lmdb::ReturnCode::NotFound)
	{
		return std::nullopt;
	}

	uint32_t lastCurrentPeriod = 0;
	std::array<uint32_t, 3> periodIndices = {};
	if (returnCode != Lmdb::ReturnCode::NotFound)
	{
		if (bytesRead != value.size())
		{
			return std::nullopt;
		}

		Serialization::GenericDeserializationWrapper deserializer{ value };

		if (!deserializer.readUint32(lastCurrentPeriod, "currentPeriod")) { return std::nullopt; }
		if (!deserializer.readUint32(periodIndices[0], "previousPeriodIndex")) { return std::nullopt; }
		if (!deserializer.readUint32(periodIndices[1], "currentPeriodIndex")) { return std::nullopt; }
		if (!deserializer.readUint32(periodIndices[2], "nextPeriodIndex")) { return std::nullopt; }

		if (deserializer.getBytesRead() != value.size()) [[unlikely]]
		{
			reportReleaseError("Deserialization of identification tag indices read incorrect number of bytes: got {}, read {}", value.size(), deserializer.getBytesRead());
			return std::nullopt;
		}

		if (currentPeriodIndex != lastCurrentPeriod)
		{
			if (currentPeriodIndex > lastCurrentPeriod)
			{
				const size_t shiftLeft = (currentPeriodIndex - lastCurrentPeriod);

				if (shiftLeft > 2)
				{
					periodIndices = {};
				}
				else
				{
					std::fill(periodIndices.begin(), periodIndices.begin() + static_cast<std::ptrdiff_t>(shiftLeft), uint32_t(0));
					std::rotate(periodIndices.begin(), periodIndices.begin() + static_cast<std::ptrdiff_t>(shiftLeft), periodIndices.end());
				}
			}
			else
			{
				const size_t shiftRight = (lastCurrentPeriod - currentPeriodIndex);

				if (shiftRight > 2)
				{
					periodIndices = {};
				}
				else
				{
					std::fill(periodIndices.begin() + static_cast<std::ptrdiff_t>(periodIndices.size() - shiftRight), periodIndices.end(), uint32_t(0));
					std::rotate(periodIndices.begin(), periodIndices.begin() + static_cast<std::ptrdiff_t>(periodIndices.size() - shiftRight), periodIndices.end());
				}
			}
		}
	}

	if (returnCode == Lmdb::ReturnCode::NotFound || currentPeriodIndex != lastCurrentPeriod)
	{
		Serialization::GenericSerializationWrapper serializer{ value };

		if (!serializer.writeUint32(currentPeriodIndex, "currentPeriod")) { return std::nullopt; }
		if (!serializer.writeUint32(periodIndices[0], "previousPeriodIndex")) { return std::nullopt; }
		if (!serializer.writeUint32(periodIndices[1], "currentPeriodIndex")) { return std::nullopt; }
		if (!serializer.writeUint32(periodIndices[2], "nextPeriodIndex")) { return std::nullopt; }
		assertFatalRelease(serializer.getBytesWritten() == value.size(), "Logical error, serialization of confirmed binding leaves not filled bytes, buffer size: {} written: {}", value.size(), serializer.getBytesWritten());

		returnCode = wrapper->database.put(key, value);
		if (returnCode != Lmdb::ReturnCode::Success) [[unlikely]]
		{
			return std::nullopt;
		}

		returnCode = wrapper->commitTransactionNoCursors();
		if (returnCode != Lmdb::ReturnCode::Success) [[unlikely]]
		{
			return std::nullopt;
		}
	}

	return periodIndices;
}

void ServerConfigStorage::consumeIdentificationKeyIndexesInPeriod(ConnectionIdx connectionIdx, uint32_t periodIndex, uint32_t lastIndexInPeriodToConsume) noexcept
{
	Lmdb::Result<Lmdb::ReadWriteSingleDbWrapper> wrapper = Lmdb::openReadWriteSingleDbTransaction(mEnvironment, ServerStorageInternal::IdentificationTagIndicesDatabaseName);
	if (wrapper.isError()) [[unlikely]]
	{
		return;
	}

	std::array<std::byte, 4> key;
	Serialization::writeUint32(std::span(key).subspan(0, 4), connectionIdx);
	std::array<std::byte, sizeof(uint32_t) + sizeof(uint32_t) * 3> value;
	size_t bytesRead = 0;
	Lmdb::ReturnCode returnCode = wrapper->database.get(key, value, bytesRead);
	if (returnCode != Lmdb::ReturnCode::Success)
	{
		return;
	}

	if (bytesRead != value.size())
	{
		return;
	}

	Serialization::GenericDeserializationWrapper deserializer{ value };

	uint32_t recordedCurrentPeriod = 0;
	std::array<uint32_t, 3> periodIndices = {};

	if (!deserializer.readUint32(recordedCurrentPeriod, "currentPeriod")) { return; }
	if (!deserializer.readUint32(periodIndices[0], "previousPeriodIndex")) { return; }
	if (!deserializer.readUint32(periodIndices[1], "currentPeriodIndex")) { return; }
	if (!deserializer.readUint32(periodIndices[2], "nextPeriodIndex")) { return; }

	if (deserializer.getBytesRead() != value.size()) [[unlikely]]
	{
		reportReleaseError("Deserialization of identification tag indices read incorrect number of bytes: got {}, read {}", value.size(), deserializer.getBytesRead());
		return;
	}

	// if we are trying to consume a tag from a period we don't know about, skip it
	if ((periodIndex > recordedCurrentPeriod && periodIndex - recordedCurrentPeriod > 1)
		|| (periodIndex < recordedCurrentPeriod && recordedCurrentPeriod - periodIndex > 1)) [[unlikely]]
	{
		reportReleaseError("We tried to consume a tag from a period that is too old or too new last={} new={}", recordedCurrentPeriod, periodIndex);
		return;
	}

	if (periodIndex < recordedCurrentPeriod)
	{
		Serialization::writeUint32(std::span(value).subspan(sizeof(uint32_t) * 1, sizeof(uint32_t)), std::max(periodIndices[0], lastIndexInPeriodToConsume + 1));
	}
	else if (periodIndex == recordedCurrentPeriod)
	{
		Serialization::writeUint32(std::span(value).subspan(sizeof(uint32_t) * 2, sizeof(uint32_t)), std::max(periodIndices[1], lastIndexInPeriodToConsume + 1));
	}
	else
	{
		Serialization::writeUint32(std::span(value).subspan(sizeof(uint32_t) * 3, sizeof(uint32_t)), std::max(periodIndices[2], lastIndexInPeriodToConsume + 1));
	}

	returnCode = wrapper->database.put(key, value);
	if (returnCode != Lmdb::ReturnCode::Success) [[unlikely]]
	{
		return;
	}

	returnCode = wrapper->commitTransactionNoCursors();
	if (returnCode != Lmdb::ReturnCode::Success) [[unlikely]]
	{
		return;
	}
}

ServerConfigStorage::ServerConfigStorage(Lmdb::ReadWriteEnvironment&& environment) noexcept
	: mEnvironment(std::move(environment))
{
}
