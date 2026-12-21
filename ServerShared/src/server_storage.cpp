// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "server_shared/server_storage.h"

#include <algorithm>
#include <cstdint>
#include <string_view>

#include "common_shared/cryptography/utils/random.h"
#include "common_shared/cryptography/utils/secret_derivation.h"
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
	static constexpr std::string_view ServerIdKey = "server_id";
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

	if (binding.sharedSecret.size() > 0xFFFF) [[unlikely]]
	{
		reportDebugError("Shared secret is too large to store ({} bytes)", binding.sharedSecret.size());
		return std::nullopt;
	}

	std::vector<std::byte> data;
	data.resize(
		1 // client name size
		+ resolvedClientName.size()
		+ 2 // secret size
		+ binding.sharedSecret.size()
	);
	Serialization::GenericSerializationWrapper serializer{ data };
	if (!serializer.writeShortString(resolvedClientName, "clientName")) { return std::nullopt; }
	const uint16_t secretSize = static_cast<uint16_t>(binding.sharedSecret.size());
	if (!serializer.writeUint8(static_cast<uint8_t>((secretSize >> 8) & 0xFF), "sharedSecretSizeHi")) { return std::nullopt; }
	if (!serializer.writeUint8(static_cast<uint8_t>(secretSize & 0xFF), "sharedSecretSizeLo")) { return std::nullopt; }
	if (!serializer.writeFixedData(std::as_bytes(std::span<const char>(binding.sharedSecret.data(), binding.sharedSecret.size())), "sharedSecret")) { return std::nullopt; }
	assertFatalRelease(serializer.getBytesWritten() == data.size(), "Logical error, serialization of confirmed client binding leaves not filled bytes, buffer size: {} written: {}", data.size(), serializer.getBytesWritten());

	std::array<std::byte, sizeof(ConnectionIdx)> keyBuffer;
	Serialization::writeUint32(keyBuffer, firstFreeIndex);
	returnCode = wrapper->database.put(keyBuffer, data);
	if (returnCode != Lmdb::ReturnCode::Success)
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
	Serialization::GenericDeserializationWrapper deserializer{ value };
	if (!deserializer.readShortString(result.clientName, "clientName")) { return std::nullopt; }
	uint8_t secretSizeHi = 0;
	uint8_t secretSizeLo = 0;
	if (!deserializer.readUint8(secretSizeHi, "sharedSecretSizeHi")) { return std::nullopt; }
	if (!deserializer.readUint8(secretSizeLo, "sharedSecretSizeLo")) { return std::nullopt; }
	const uint16_t secretSize = static_cast<uint16_t>((static_cast<uint16_t>(secretSizeHi) << 8) | secretSizeLo);
	result.sharedSecret.resize(secretSize);
	if (!deserializer.readFixedData(std::as_writable_bytes(std::span<char>(result.sharedSecret.data(), result.sharedSecret.size())), "sharedSecret")) { return std::nullopt; }

	if (deserializer.getBytesRead() != value.size()) [[unlikely]]
	{
		reportReleaseError("Deserialization of confirmed client binding read incorrect number of bytes: got {}, read {}", value.size(), deserializer.getBytesRead());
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

void ServerConfigStorage::updateNsdIdentificationHashes(std::vector<Cryptography::HashResult>& inOutHashes, std::vector<Cryptography::CipherKey>& inOutEncryptionKeys, std::vector<ConnectionIdx>& inOutIds, size_t& outNumAdded, std::vector<size_t>& inOutIdicesToRemove) noexcept
{
	assertFatalRelease(inOutHashes.size() == inOutEncryptionKeys.size(), "Logical error: nsd hashes size desynced with encryption keys, this should never happen");

	outNumAdded = 0;

	Lmdb::Result<Lmdb::ReadOnlySingleDbWrapper> wrapper = Lmdb::openReadOnlySingleDbTransaction(mEnvironment, ServerStorageInternal::ConfirmedDatabaseName);
	if (wrapper.isError())
	{
		return;
	}

	Lmdb::Result<Lmdb::ReadOnlyCursor> cursor = Lmdb::ReadOnlyCursor::open(wrapper->transaction, wrapper->database);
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
					Serialization::GenericDeserializationWrapper deserializer{ view->value };

					std::string clientName;
					if (!deserializer.readShortString(clientName, "clientName"))
					{
						break;
					}
					uint8_t secretSizeHi = 0;
					uint8_t secretSizeLo = 0;
					if (!deserializer.readUint8(secretSizeHi, "sharedSecretSizeHi") || !deserializer.readUint8(secretSizeLo, "sharedSecretSizeLo"))
					{
						break;
					}
					const uint16_t secretSize = static_cast<uint16_t>((static_cast<uint16_t>(secretSizeHi) << 8) | secretSizeLo);
					std::string sharedSecret;
					sharedSecret.resize(secretSize);
					if (!deserializer.readFixedData(std::as_writable_bytes(std::span<char>(sharedSecret.data(), sharedSecret.size())), "sharedSecret"))
					{
						break;
					}

					const ServiceFinder::Secrets::NsdCredentials credentials = ServiceFinder::Secrets::deriveNsdCredentials(sharedSecret);
					inOutHashes.push_back(credentials.identificationHash.clone());
					inOutEncryptionKeys.push_back(credentials.encryptionKey.clone());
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

std::optional<std::array<std::byte, 16>> ServerConfigStorage::getOrGenerateServerId() noexcept
{
	Lmdb::Result<Lmdb::ReadWriteSingleDbWrapper> wrapper = Lmdb::openReadWriteSingleDbTransaction(mEnvironment, ServerStorageInternal::ConfigDatabaseName);
	if (wrapper.isError())
	{
		return std::nullopt;
	}

	std::array<std::byte, 16> result;
	size_t readBytes = 0;
	Lmdb::ReturnCode returnCode = wrapper->database.get(std::as_bytes(std::span<const char>(ServerStorageInternal::ServerIdKey)), result, readBytes);

	if (returnCode == Lmdb::ReturnCode::NotFound)
	{
		Cryptography::fillWithRandomBytes(result);
		returnCode = wrapper->database.put(std::as_bytes(std::span<const char>(ServerStorageInternal::ServerIdKey)), result);
		if (returnCode != Lmdb::ReturnCode::Success)
		{
			return std::nullopt;
		}
	}
	else if (returnCode != Lmdb::ReturnCode::Success || readBytes != result.size())
	{
		return std::nullopt;
	}

	returnCode = wrapper->commitTransactionNoCursors();
	if (returnCode != Lmdb::ReturnCode::Success)
	{
		return std::nullopt;
	}

	return result;
}

ServerConfigStorage::ServerConfigStorage(Lmdb::ReadWriteEnvironment&& environment) noexcept
	: mEnvironment(std::move(environment))
{
}
