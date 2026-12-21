// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "client_shared/client_storage.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string_view>

#include "common_shared/cryptography/utils/secret_derivation.h"
#include "common_shared/debug/assert.h"
#include "common_shared/serialization/number_serialization.h"
#include "common_shared/serialization/serialization_helpers.h"
#include "common_shared/storage/lmdb_helpers.h"

#include "client_shared/client_storage_versioning.h"

namespace ClientStorageInternal
{
	static constexpr std::string_view ClientConfigStorageEnvironmentName = "client_config_storage";
	static constexpr std::string_view ClientSentFilesStorageEnvironmentName = "client_sent_files_storage";
	static constexpr std::zstring_view ConfirmedDatabaseName = "confirmed";
	static constexpr std::zstring_view IdentificationTagIndicesDatabaseName = "tagIndices";

	static bool readConfirmedServerBinding(std::span<const std::byte> value, ClientConfigStorage::ServerBinding& outBinding) noexcept
	{
		Serialization::GenericDeserializationWrapper deserializer{ value };

		if (!deserializer.readUint8(outBinding.serverIdx, "serverIdx")) { return false; }
		if (!deserializer.readShortString(outBinding.serverName, "serverName")) { return false; }
		uint8_t secretSizeHi = 0;
		uint8_t secretSizeLo = 0;
		if (!deserializer.readUint8(secretSizeHi, "sharedSecretSizeHi")) { return false; }
		if (!deserializer.readUint8(secretSizeLo, "sharedSecretSizeLo")) { return false; }
		const uint16_t secretSize = static_cast<uint16_t>((static_cast<uint16_t>(secretSizeHi) << 8) | secretSizeLo);
		outBinding.sharedSecret.resize(secretSize);
		if (!deserializer.readFixedData(std::as_writable_bytes(std::span<char>(outBinding.sharedSecret.data(), outBinding.sharedSecret.size())), "sharedSecret")) { return false; }

		if (deserializer.getBytesRead() != value.size()) [[unlikely]]
		{
			reportReleaseError("Deserialization of server binding read incorrect number of bytes: got {}, read {}", value.size(), deserializer.getBytesRead());
			return false;
		}

		return true;
	}
} // namespace ClientStorageInternal

std::optional<ClientConfigStorage> ClientConfigStorage::openStorage(const std::filesystem::path& storageRootPath) noexcept
{
	static constexpr size_t maxNamedDatabases = 5;

	Lmdb::StorageUpdater updater = ClientStorageVersioning::createClientConfigStorageUpdater();

	std::filesystem::path dbPath = storageRootPath / ClientStorageInternal::ClientConfigStorageEnvironmentName;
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

	return ClientConfigStorage(envResult.consumeResult());
}

bool ClientConfigStorage::addConfirmedServerBinding(const ServerId& serverId, const ServerBinding& binding) noexcept
{
	if (serverId.size() > 255) [[unlikely]]
	{
		reportReleaseError("Too long server ID to serialize {}", serverId.size());
		return false;
	}

	if (binding.sharedSecret.size() > 0xFFFF) [[unlikely]]
	{
		reportDebugError("Shared secret is too large to store ({} bytes)", binding.sharedSecret.size());
		return false;
	}

	Lmdb::Result<Lmdb::ReadWriteSingleDbWrapper> wrapper = Lmdb::openReadWriteSingleDbTransaction(mEnvironment, ClientStorageInternal::ConfirmedDatabaseName);
	if (wrapper.isError()) [[unlikely]]
	{
		return false;
	}

	// find first free
	std::array<bool, 256> takenIndices = {};
	Lmdb::Result<Lmdb::ReadOnlyCursor> cursor = Lmdb::ReadOnlyCursor::open(wrapper->transaction, wrapper->database);
	if (cursor.isError()) [[unlikely]]
	{
		return false;
	}

	Lmdb::ReturnCode result = cursor->first();
	if (result != Lmdb::ReturnCode::Success && result != Lmdb::ReturnCode::NotFound) [[unlikely]]
	{
		return false;
	}

	if (result != Lmdb::ReturnCode::NotFound)
	{
		Lmdb::Result<Lmdb::CursorDataView> view = cursor->viewCurrent();
		while (view.isValid())
		{
			if (view->value.size() > 1)
			{
				takenIndices[static_cast<size_t>(view->value[0])] = true;
			}

			if (cursor->next() != Lmdb::ReturnCode::Success) [[unlikely]]
			{
				break;
			}
			view = cursor->viewCurrent();
		}
	}

	std::optional<uint8_t> firstFreeIndex{};
	for (size_t i = 0; i < 256; ++i)
	{
		if (takenIndices[i] == false)
		{
			firstFreeIndex = static_cast<uint8_t>(i);
			break;
		}
	}

	if (!firstFreeIndex.has_value())
	{
		reportDebugError("All 256 server indices are taken, can't pair more servers");
		return false;
	}

	std::vector<std::byte> value;
	value.resize(
		1 // serverIdx
		+ 1 // serverName length
		+ binding.serverName.size()
		+ 2 // sharedSecret length
		+ binding.sharedSecret.size()
	);
	Serialization::GenericSerializationWrapper serializer{ value };

	if (!serializer.writeUint8(*firstFreeIndex, "serverIdx")) { return false; }
	if (!serializer.writeShortString(binding.serverName, "serverName")) { return false; }
	if (!serializer.writeUint8(static_cast<uint8_t>((binding.sharedSecret.size() >> 8) & 0xFF), "sharedSecretSizeHi")) { return false; }
	if (!serializer.writeUint8(static_cast<uint8_t>(binding.sharedSecret.size() & 0xFF), "sharedSecretSizeLo")) { return false; }
	if (!serializer.writeFixedData(std::as_bytes(std::span<const char>(binding.sharedSecret.data(), binding.sharedSecret.size())), "sharedSecret")) { return false; }
	assertFatalRelease(serializer.getBytesWritten() == value.size(), "Logical error, serialization of confirmed binding leaves not filled bytes, buffer size: {} written: {}", value.size(), serializer.getBytesWritten());

	Lmdb::ReturnCode returnCode = wrapper->database.put(serverId, value);
	if (returnCode != Lmdb::ReturnCode::Success) [[unlikely]]
	{
		return false;
	}

	returnCode = wrapper->commitTransaction(std::move(*cursor));
	if (returnCode != Lmdb::ReturnCode::Success)
	{
		return false;
	}

	return true;
}

std::optional<uint8_t> ClientConfigStorage::removeConfirmedServerBinding(const ServerId& serverId) noexcept
{
	Lmdb::Result<Lmdb::ReadWriteSingleDbWrapper> wrapper = Lmdb::openReadWriteSingleDbTransaction(mEnvironment, ClientStorageInternal::ConfirmedDatabaseName);
	if (wrapper.isError()) [[unlikely]]
	{
		return std::nullopt;
	}

	std::optional<uint8_t> result{};
	Lmdb::ReturnCode returnCode = wrapper->database.readValue(serverId, [&result](const auto& value) noexcept -> void {
		if (value.size() > 0)
		{
			result = static_cast<uint8_t>(value[0]);
		}
	});

	if (returnCode != Lmdb::ReturnCode::Success) [[unlikely]]
	{
		return std::nullopt;
	}

	returnCode = wrapper->database.deleteKey(serverId);
	if (returnCode != Lmdb::ReturnCode::Success) [[unlikely]]
	{
		return std::nullopt;
	}

	returnCode = wrapper->commitTransactionNoCursors();
	if (returnCode != Lmdb::ReturnCode::Success) [[unlikely]]
	{
		return std::nullopt;
	}

	return result;
}

std::optional<ClientConfigStorage::ServerBinding> ClientConfigStorage::getConfirmedServerBinding(const ServerId& serverId) noexcept
{
	Lmdb::Result<Lmdb::ReadOnlySingleDbWrapper> wrapper = Lmdb::openReadOnlySingleDbTransaction(mEnvironment, ClientStorageInternal::ConfirmedDatabaseName);
	if (wrapper.isError()) [[unlikely]]
	{
		return std::nullopt;
	}

	std::vector<std::byte> value;
	Lmdb::ReturnCode returnCode = wrapper->database.getDynamic(serverId, value);
	if (returnCode != Lmdb::ReturnCode::Success) [[unlikely]]
	{
		return std::nullopt;
	}

	ServerBinding result{};
	if (!ClientStorageInternal::readConfirmedServerBinding(value, result)) [[unlikely]]
	{
		return std::nullopt;
	}

	return result;
}

std::vector<ClientConfigStorage::ConfirmedServerListItem> ClientConfigStorage::getAllConfirmedServers() noexcept
{
	std::vector<ClientConfigStorage::ConfirmedServerListItem> result;
	Lmdb::Result<Lmdb::ReadOnlySingleDbWrapper> wrapper = Lmdb::openReadOnlySingleDbTransaction(mEnvironment, ClientStorageInternal::ConfirmedDatabaseName);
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
		Lmdb::Result<Lmdb::CursorDataView> view = cursor->viewCurrent();
		while (view.isValid())
		{
			if (view->key.size() == sizeof(ServerId))
			{
				result.emplace_back();
				std::copy(view->key.begin(), view->key.end(), result.back().serverId.begin());
				if (view->value.size() > 2)
				{
					Serialization::GenericDeserializationWrapper deserializer{ view->value };
					deserializer.skipBytes(1);
					deserializer.readShortString(result.back().serverName, "serverName");
				}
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

bool ClientConfigStorage::hasConfirmedServerBinding(const ServerId& serverId) noexcept
{
	Lmdb::Result<Lmdb::ReadOnlySingleDbWrapper> wrapper = Lmdb::openReadOnlySingleDbTransaction(mEnvironment, ClientStorageInternal::ConfirmedDatabaseName);
	if (wrapper.isError()) [[unlikely]]
	{
		return false;
	}

	bool isFound = false;
	Lmdb::ReturnCode returnCode = wrapper->database.readValue(serverId, [&isFound](std::span<const std::byte>) {
		isFound = true;
	});
	if (returnCode != Lmdb::ReturnCode::Success) [[unlikely]]
	{
		return false;
	}
	return isFound;
}

void ClientConfigStorage::getAllIdentificationHashes(std::vector<ServerIdentificationHashData>& result)
{
	result.clear();

	Lmdb::Result<Lmdb::ReadOnlySingleDbWrapper> wrapper = Lmdb::openReadOnlySingleDbTransaction(mEnvironment, ClientStorageInternal::ConfirmedDatabaseName);
	if (wrapper.isError())
	{
		return;
	}

	Lmdb::Result<Lmdb::ReadOnlyCursor> cursor = Lmdb::ReadOnlyCursor::open(wrapper->transaction, wrapper->database);
	if (cursor.isError())
	{
		return;
	}

	Lmdb::ReturnCode returnCode = cursor->first();
	if (returnCode == Lmdb::ReturnCode::Success)
	{
		Lmdb::Result<Lmdb::CursorDataView> view = cursor->viewCurrent();
		while (view.isValid())
		{
			// read all records and insert them in the result
			if (view->value.size() > 0)
			{
				uint8_t serverIdx = static_cast<uint8_t>(view->value[0]);
				// find the position to insert (sorted by serverIdx ascending)
				auto insertIt = std::ranges::find_if(result, [serverIdx](const auto& it) {
					return it.serverIdx >= serverIdx;
				});

				ServerIdentificationHashData newItem;
				newItem.serverIdx = serverIdx;
				newItem.encryptionKey.emplace();
				Serialization::GenericDeserializationWrapper deserializer{ view->value };
				deserializer.skipBytes(1);
				// skip name
				std::string name;
				if (deserializer.readShortString(name, "serverName"))
				{
					uint8_t secretSizeHi = 0;
					uint8_t secretSizeLo = 0;
					if (deserializer.readUint8(secretSizeHi, "sharedSecretSizeHi") && deserializer.readUint8(secretSizeLo, "sharedSecretSizeLo"))
					{
						const uint16_t secretSize = static_cast<uint16_t>((static_cast<uint16_t>(secretSizeHi) << 8) | secretSizeLo);
						std::string secret;
						secret.resize(secretSize);
						if (deserializer.readFixedData(std::as_writable_bytes(std::span<char>(secret.data(), secret.size())), "sharedSecret"))
						{
							ServiceFinder::Secrets::NsdCredentials credentials = ServiceFinder::Secrets::deriveNsdCredentials(secret);
							newItem.hash = std::move(credentials.identificationHash);
							newItem.encryptionKey = std::move(credentials.encryptionKey);
							result.insert(insertIt, std::move(newItem));
						}
					}
				}
			}

			if (cursor->next() != Lmdb::ReturnCode::Success) [[unlikely]]
			{
				break;
			}
			view = cursor->viewCurrent();
		}
	}
}

uint64_t ClientConfigStorage::getConfirmedServersAsBitmask() noexcept
{
	uint64_t bitmask = 0;
	Lmdb::Result<Lmdb::ReadOnlySingleDbWrapper> wrapper = Lmdb::openReadOnlySingleDbTransaction(mEnvironment, ClientStorageInternal::ConfirmedDatabaseName);
	if (wrapper.isError()) [[unlikely]]
	{
		return bitmask;
	}

	Lmdb::Result<Lmdb::ReadOnlyCursor> cursor = Lmdb::ReadOnlyCursor::open(wrapper->transaction, wrapper->database);
	if (cursor.isError())
	{
		return bitmask;
	}

	Lmdb::ReturnCode returnCode = cursor->first();
	if (returnCode == Lmdb::ReturnCode::Success)
	{
		Lmdb::Result<Lmdb::CursorDataView> view = cursor->viewCurrent();
		while (view.isValid())
		{
			if (view->value.size() > 1)
			{
				const uint8_t serverIdx = static_cast<uint8_t>(view->value[0]);
				if (serverIdx >= 64) [[unlikely]]
				{
					reportReleaseError("Server idx is unexpectedly large {}, shouldn't happen", serverIdx);
				}
				else
				{
					bitmask |= static_cast<uint64_t>(1) << serverIdx;
				}
			}

			if (cursor->next() != Lmdb::ReturnCode::Success) [[unlikely]]
			{
				break;
			}
			view = cursor->viewCurrent();
		}
	}

	return bitmask;
}

ClientConfigStorage::ClientConfigStorage(Lmdb::ReadWriteEnvironment&& environment) noexcept
	: mEnvironment(std::move(environment))
{
}

std::optional<ClientSentFilesStorage> ClientSentFilesStorage::openStorage(const std::filesystem::path& storageRootPath) noexcept
{
	static constexpr size_t maxNamedDatabases = 5;

	Lmdb::StorageUpdater updater = ClientStorageVersioning::createClientSentFilesStorageUpdater();

	std::filesystem::path dbPath = storageRootPath / ClientStorageInternal::ClientSentFilesStorageEnvironmentName;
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

	return ClientSentFilesStorage(envResult.consumeResult());
}

std::optional<uint32_t> ClientSentFilesStorage::consumeNextIdentificationKeyIndicesInPeriod(uint8_t serverIdx, uint32_t currentPeriodIndex, uint32_t count) noexcept
{
	if (count < 1)
	{
		return std::nullopt;
	}

	Lmdb::Result<Lmdb::ReadWriteSingleDbWrapper> wrapper = Lmdb::openReadWriteSingleDbTransaction(mEnvironment, ClientStorageInternal::IdentificationTagIndicesDatabaseName);
	if (wrapper.isError()) [[unlikely]]
	{
		return std::nullopt;
	}

	std::array<std::byte, 1> key;
	key[0] = static_cast<std::byte>(serverIdx);
	std::array<std::byte, sizeof(uint32_t) + sizeof(uint32_t) * 3> value;
	size_t bytesRead = 0;
	Lmdb::ReturnCode returnCode = wrapper->database.get(key, value, bytesRead);
	if (returnCode != Lmdb::ReturnCode::Success && returnCode != Lmdb::ReturnCode::NotFound)
	{
		return std::nullopt;
	}

	std::array<uint32_t, 3> periodIndices = {};
	uint32_t resultIndex = 0;
	if (returnCode != Lmdb::ReturnCode::NotFound)
	{
		if (bytesRead != value.size())
		{
			return std::nullopt;
		}

		Serialization::GenericDeserializationWrapper deserializer{ value };

		uint32_t lastCurrentPeriod = 0;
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

	// check for unsigned overflow
	if (periodIndices[1] + count < count)
	{
		reportDebugError("We have overflown possible indices for a period, this is probably a logical error");
		return std::nullopt;
	}

	resultIndex = periodIndices[1];
	periodIndices[1] += count;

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

	// we only return the value if we properly consumed it (have written the increased value to the DB)
	return resultIndex;
}

ClientSentFilesStorage::ClientSentFilesStorage(Lmdb::ReadWriteEnvironment&& environment) noexcept
	: mEnvironment(std::move(environment))
{
}
