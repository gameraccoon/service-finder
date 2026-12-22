// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "client_shared/client_storage.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <span>
#include <string_view>

#include "common_shared/debug/assert.h"
#include "common_shared/serialization/number_serialization.h"
#include "common_shared/serialization/serialization_helpers.h"
#include "common_shared/storage/lmdb_cleanup.h"
#include "common_shared/storage/lmdb_helpers.h"

#include "client_shared/client_storage_versioning.h"

namespace ClientStorageInternal
{
	static constexpr std::string_view ClientConfigStorageEnvironmentName = "client_config_storage";
	static constexpr std::zstring_view StaticsDatabaseName = "statics";
	static constexpr std::zstring_view NameMapDatabaseName = "nameMap";
	static constexpr std::zstring_view IdentificationHashesDatabaseName = "idHashes";
	static constexpr std::zstring_view PeriodIndicesDatabaseName = "periodIndices";

	static constexpr std::array<std::byte, 2> LastNameIndexStaticsKey{ std::byte(0x00), std::byte(0x00) };

	using IndexType = uint32_t;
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

bool ClientConfigStorage::addServerBinding(const std::string& serverName, const ServerData& binding) noexcept
{
	if (serverName.size() > 255) [[unlikely]]
	{
		reportReleaseError("Too long server name to serialize {}", serverName.size());
		return false;
	}

	Lmdb::Result<Lmdb::ReadWriteTransaction> transactionResult = Lmdb::ReadWriteTransaction::create(mEnvironment);
	if (transactionResult.isError())
	{
		return false;
	}

	Lmdb::Result<Lmdb::ReadWriteDatabase> nameMapDbResult = Lmdb::ReadWriteDatabase::open(*transactionResult, ClientStorageInternal::NameMapDatabaseName);
	if (nameMapDbResult.isError())
	{
		return false;
	}

	using IndexType = ClientStorageInternal::IndexType;
	std::array<std::byte, sizeof(IndexType)> idxBuffer;

	// Reuse the existing index if this server name is already bound; otherwise allocate a new one.
	size_t existingIdxBytes = 0;
	const Lmdb::ReturnCode existingNameResult = nameMapDbResult->get(std::as_bytes(std::span(serverName)), idxBuffer, existingIdxBytes);
	if (existingNameResult == Lmdb::ReturnCode::Success)
	{
		if (existingIdxBytes != sizeof(IndexType))
		{
			return false;
		}
	}
	else if (existingNameResult == Lmdb::ReturnCode::NotFound)
	{
		Lmdb::Result<Lmdb::ReadWriteDatabase> staticsDbResult = Lmdb::ReadWriteDatabase::open(*transactionResult, ClientStorageInternal::StaticsDatabaseName);
		if (staticsDbResult.isError())
		{
			return false;
		}

		IndexType newIdx = 0;
		{
			size_t readBytes = 0;
			std::array<std::byte, sizeof(IndexType)> lastIdxBuffer;
			const Lmdb::ReturnCode lastIdxResult = staticsDbResult->get(ClientStorageInternal::LastNameIndexStaticsKey, lastIdxBuffer, readBytes);

			if (lastIdxResult == Lmdb::ReturnCode::Success)
			{
				if (readBytes != sizeof(IndexType))
				{
					return false;
				}

				const IndexType previousIdx = Serialization::readUint32(lastIdxBuffer);
				if (previousIdx == std::numeric_limits<IndexType>::max())
				{
					reportReleaseError("Server binding index overflow");
					return false;
				}
				newIdx = previousIdx + 1;
			}
			else if (lastIdxResult != Lmdb::ReturnCode::NotFound)
			{
				return false;
			}
		}

		Serialization::writeUint32(idxBuffer, newIdx);

		{
			const Lmdb::ReturnCode putLastIdxResult = staticsDbResult->put(ClientStorageInternal::LastNameIndexStaticsKey, idxBuffer);
			if (putLastIdxResult != Lmdb::ReturnCode::Success)
			{
				return false;
			}
		}

		const Lmdb::ReturnCode putNameResult = nameMapDbResult->put(std::as_bytes(std::span(serverName)), idxBuffer);
		if (putNameResult != Lmdb::ReturnCode::Success)
		{
			return false;
		}
	}
	else
	{
		return false;
	}

	std::array<std::byte, sizeof(Cryptography::HashResult) + sizeof(Cryptography::CipherKey)> recordBuffer;
	Serialization::GenericSerializationWrapper serializer{ recordBuffer };

	if (!serializer.writeFixedData(binding.identificationTagHash, "identificationTagHash")) { return false; }
	if (!serializer.writeFixedData(binding.answerEncryptionKey, "answerEncryptionKey")) { return false; }
	assertFatalRelease(serializer.getBytesWritten() == recordBuffer.size(), "Logical error, serialization of server binding leaves not filled bytes, buffer size: {} written: {}", recordBuffer.size(), serializer.getBytesWritten());

	Lmdb::Result<Lmdb::ReadWriteDatabase> hashesDbResult = Lmdb::ReadWriteDatabase::open(*transactionResult, ClientStorageInternal::IdentificationHashesDatabaseName);
	if (hashesDbResult.isError())
	{
		return false;
	}

	const Lmdb::ReturnCode putHashResult = hashesDbResult->put(idxBuffer, recordBuffer);
	if (putHashResult != Lmdb::ReturnCode::Success)
	{
		return false;
	}

	const Lmdb::ReturnCode commitResult = Lmdb::commitTransactionNoCursors(std::move(*transactionResult));
	if (commitResult != Lmdb::ReturnCode::Success)
	{
		return false;
	}

	return true;
}

bool ClientConfigStorage::removeServerBinding(const std::string& serverName) noexcept
{
	if (serverName.size() > 255) [[unlikely]]
	{
		reportReleaseError("Too long server name to serialize {}", serverName.size());
		return false;
	}

	Lmdb::Result<Lmdb::ReadWriteTransaction> transactionResult = Lmdb::ReadWriteTransaction::create(mEnvironment);
	if (transactionResult.isError())
	{
		return false;
	}

	Lmdb::Result<Lmdb::ReadWriteDatabase> nameMapDbResult = Lmdb::ReadWriteDatabase::open(*transactionResult, ClientStorageInternal::NameMapDatabaseName);
	if (nameMapDbResult.isError())
	{
		return false;
	}

	using IndexType = ClientStorageInternal::IndexType;
	std::array<std::byte, sizeof(IndexType)> idxBuffer;
	size_t idxBytes = 0;
	const Lmdb::ReturnCode getNameResult = nameMapDbResult->get(std::as_bytes(std::span(serverName)), idxBuffer, idxBytes);
	if (getNameResult == Lmdb::ReturnCode::NotFound)
	{
		return false;
	}
	if (getNameResult != Lmdb::ReturnCode::Success || idxBytes != sizeof(IndexType))
	{
		return false;
	}

	Lmdb::Result<Lmdb::ReadWriteDatabase> hashesDbResult = Lmdb::ReadWriteDatabase::open(*transactionResult, ClientStorageInternal::IdentificationHashesDatabaseName);
	if (hashesDbResult.isError())
	{
		return false;
	}

	const Lmdb::ReturnCode deleteHashResult = hashesDbResult->deleteKey(idxBuffer);
	if (deleteHashResult != Lmdb::ReturnCode::Success && deleteHashResult != Lmdb::ReturnCode::NotFound)
	{
		return false;
	}

	Lmdb::Result<Lmdb::ReadWriteDatabase> periodIndicesDbResult = Lmdb::ReadWriteDatabase::open(*transactionResult, ClientStorageInternal::PeriodIndicesDatabaseName);
	if (periodIndicesDbResult.isError())
	{
		return false;
	}

	const Lmdb::ReturnCode deletePeriodResult = periodIndicesDbResult->deleteKey(idxBuffer);
	if (deletePeriodResult != Lmdb::ReturnCode::Success && deletePeriodResult != Lmdb::ReturnCode::NotFound)
	{
		return false;
	}

	const Lmdb::ReturnCode deleteNameResult = nameMapDbResult->deleteKey(std::as_bytes(std::span(serverName)));
	if (deleteNameResult != Lmdb::ReturnCode::Success)
	{
		return false;
	}

	const Lmdb::ReturnCode commitResult = Lmdb::commitTransactionNoCursors(std::move(*transactionResult));
	if (commitResult != Lmdb::ReturnCode::Success)
	{
		return false;
	}

	return true;
}

std::optional<ClientConfigStorage::ServerData> ClientConfigStorage::getServerBinding(const std::string& serverName) noexcept
{
	if (serverName.size() > 255) [[unlikely]]
	{
		reportReleaseError("Too long server name to serialize {}", serverName.size());
		return std::nullopt;
	}

	Lmdb::Result<Lmdb::ReadOnlyTransaction> transactionResult = Lmdb::ReadOnlyTransaction::create(mEnvironment);
	if (transactionResult.isError())
	{
		return std::nullopt;
	}

	Lmdb::Result<Lmdb::ReadOnlyDatabase> nameMapDbResult = Lmdb::ReadOnlyDatabase::open(*transactionResult, ClientStorageInternal::NameMapDatabaseName);
	if (nameMapDbResult.isError())
	{
		return std::nullopt;
	}

	using IndexType = ClientStorageInternal::IndexType;
	std::array<std::byte, sizeof(IndexType)> indexBuffer;
	size_t readBytes = 0;
	const Lmdb::ReturnCode getNameResult = nameMapDbResult->get(std::as_bytes(std::span(serverName)), indexBuffer, readBytes);
	if (getNameResult != Lmdb::ReturnCode::Success || readBytes != sizeof(IndexType))
	{
		return std::nullopt;
	}

	Lmdb::Result<Lmdb::ReadOnlyDatabase> hashesDbResult = Lmdb::ReadOnlyDatabase::open(*transactionResult, ClientStorageInternal::IdentificationHashesDatabaseName);
	if (hashesDbResult.isError())
	{
		return std::nullopt;
	}

	std::array<std::byte, sizeof(Cryptography::HashResult) + sizeof(Cryptography::CipherKey)> recordBuffer;
	size_t recordBytes = 0;
	const Lmdb::ReturnCode getRecordResult = hashesDbResult->get(indexBuffer, recordBuffer, recordBytes);
	if (getRecordResult != Lmdb::ReturnCode::Success || recordBytes != recordBuffer.size())
	{
		return std::nullopt;
	}

	ServerData result{};
	Serialization::GenericDeserializationWrapper deserializer{ recordBuffer };
	if (!deserializer.readFixedData(result.identificationTagHash, "identificationTagHash")) { return std::nullopt; }
	if (!deserializer.readFixedData(result.answerEncryptionKey, "answerEncryptionKey")) { return std::nullopt; }
	if (deserializer.getBytesRead() != recordBuffer.size()) [[unlikely]]
	{
		reportReleaseError("Deserialization of server binding read incorrect number of bytes: got {}, read {}", recordBuffer.size(), deserializer.getBytesRead());
		return std::nullopt;
	}

	return result;
}

std::vector<std::string> ClientConfigStorage::getAllServers() noexcept
{
	std::vector<std::string> result;

	Lmdb::Result<Lmdb::ReadOnlyTransaction> transactionResult = Lmdb::ReadOnlyTransaction::create(mEnvironment);
	if (transactionResult.isError())
	{
		return result;
	}

	Lmdb::Result<Lmdb::ReadOnlyDatabase> nameMapDbResult = Lmdb::ReadOnlyDatabase::open(*transactionResult, ClientStorageInternal::NameMapDatabaseName);
	if (nameMapDbResult.isError())
	{
		return result;
	}

	Lmdb::Result<Lmdb::ReadOnlyCursor> cursorResult = Lmdb::ReadOnlyCursor::open(*transactionResult, *nameMapDbResult);
	if (cursorResult.isError())
	{
		return result;
	}

	const Lmdb::ReturnCode firstResult = cursorResult->first();
	if (firstResult == Lmdb::ReturnCode::NotFound)
	{
		return result;
	}
	if (firstResult != Lmdb::ReturnCode::Success)
	{
		return result;
	}

	Lmdb::Result<Lmdb::CursorDataView> view = cursorResult->viewCurrent();
	while (view.isValid())
	{
		const auto* nameChars = reinterpret_cast<const char*>(view->key.data());
		result.emplace_back(nameChars, nameChars + view->key.size());

		const Lmdb::ReturnCode nextResult = cursorResult->next();
		if (nextResult != Lmdb::ReturnCode::Success)
		{
			break;
		}
		view = cursorResult->viewCurrent();
	}

	return result;
}

bool ClientConfigStorage::hasServerBinding(const std::string& serverName) noexcept
{
	if (serverName.size() > 255) [[unlikely]]
	{
		reportReleaseError("Too long server name to serialize {}", serverName.size());
		return false;
	}

	Lmdb::Result<Lmdb::ReadOnlyTransaction> transactionResult = Lmdb::ReadOnlyTransaction::create(mEnvironment);
	if (transactionResult.isError())
	{
		return false;
	}

	Lmdb::Result<Lmdb::ReadOnlyDatabase> nameMapDbResult = Lmdb::ReadOnlyDatabase::open(*transactionResult, ClientStorageInternal::NameMapDatabaseName);
	if (nameMapDbResult.isError())
	{
		return false;
	}

	bool isFound = false;
	const Lmdb::ReturnCode returnCode = nameMapDbResult->readValue(std::as_bytes(std::span(serverName)), [&isFound](std::span<const std::byte>) {
		isFound = true;
	});

	return returnCode == Lmdb::ReturnCode::Success && isFound;
}

void ClientConfigStorage::getAllIdentificationHashes(std::vector<ServerData>& result)
{
	result.clear();

	Lmdb::Result<Lmdb::ReadOnlyTransaction> transactionResult = Lmdb::ReadOnlyTransaction::create(mEnvironment);
	if (transactionResult.isError())
	{
		return;
	}

	Lmdb::Result<Lmdb::ReadOnlyDatabase> hashesDbResult = Lmdb::ReadOnlyDatabase::open(*transactionResult, ClientStorageInternal::IdentificationHashesDatabaseName);
	if (hashesDbResult.isError())
	{
		return;
	}

	Lmdb::Result<Lmdb::ReadOnlyCursor> cursorResult = Lmdb::ReadOnlyCursor::open(*transactionResult, *hashesDbResult);
	if (cursorResult.isError())
	{
		return;
	}

	const Lmdb::ReturnCode firstResult = cursorResult->first();
	if (firstResult != Lmdb::ReturnCode::Success)
	{
		return;
	}

	Lmdb::Result<Lmdb::CursorDataView> view = cursorResult->viewCurrent();
	while (view.isValid())
	{
		if (view->value.size() == sizeof(Cryptography::HashResult) + sizeof(Cryptography::CipherKey))
		{
			ServerData item{};
			Serialization::GenericDeserializationWrapper deserializer{ view->value };
			if (deserializer.readFixedData(item.identificationTagHash, "identificationTagHash")
				&& deserializer.readFixedData(item.answerEncryptionKey, "answerEncryptionKey"))
			{
				result.push_back(std::move(item));
			}
		}

		const Lmdb::ReturnCode nextResult = cursorResult->next();
		if (nextResult != Lmdb::ReturnCode::Success)
		{
			break;
		}
		view = cursorResult->viewCurrent();
	}
}

std::optional<uint32_t> ClientConfigStorage::consumeNextIdentificationKeyIndicesInPeriod(const std::string& serverName, uint32_t currentPeriodIndex, uint32_t count) noexcept
{
	if (count < 1)
	{
		return std::nullopt;
	}

	if (serverName.size() > 255) [[unlikely]]
	{
		reportReleaseError("Too long server name to serialize {}", serverName.size());
		return std::nullopt;
	}

	Lmdb::Result<Lmdb::ReadWriteTransaction> transactionResult = Lmdb::ReadWriteTransaction::create(mEnvironment);
	if (transactionResult.isError())
	{
		return std::nullopt;
	}

	Lmdb::Result<Lmdb::ReadWriteDatabase> nameMapDbResult = Lmdb::ReadWriteDatabase::open(*transactionResult, ClientStorageInternal::NameMapDatabaseName);
	if (nameMapDbResult.isError())
	{
		return std::nullopt;
	}

	using IndexType = ClientStorageInternal::IndexType;
	std::array<std::byte, sizeof(IndexType)> idxBuffer;
	size_t idxBytes = 0;
	const Lmdb::ReturnCode getNameResult = nameMapDbResult->get(std::as_bytes(std::span(serverName)), idxBuffer, idxBytes);
	if (getNameResult != Lmdb::ReturnCode::Success || idxBytes != sizeof(IndexType))
	{
		return std::nullopt;
	}

	Lmdb::Result<Lmdb::ReadWriteDatabase> periodIndicesDbResult = Lmdb::ReadWriteDatabase::open(*transactionResult, ClientStorageInternal::PeriodIndicesDatabaseName);
	if (periodIndicesDbResult.isError())
	{
		return std::nullopt;
	}

	std::array<std::byte, sizeof(uint32_t) + sizeof(uint32_t) * 3> value;
	size_t bytesRead = 0;
	const Lmdb::ReturnCode getPeriodResult = periodIndicesDbResult->get(idxBuffer, value, bytesRead);
	if (getPeriodResult != Lmdb::ReturnCode::Success && getPeriodResult != Lmdb::ReturnCode::NotFound)
	{
		return std::nullopt;
	}

	std::array<uint32_t, 3> periodIndices = {};
	if (getPeriodResult != Lmdb::ReturnCode::NotFound)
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

	const uint32_t resultIndex = periodIndices[1];
	periodIndices[1] += count;

	Serialization::GenericSerializationWrapper serializer{ value };

	if (!serializer.writeUint32(currentPeriodIndex, "currentPeriod")) { return std::nullopt; }
	if (!serializer.writeUint32(periodIndices[0], "previousPeriodIndex")) { return std::nullopt; }
	if (!serializer.writeUint32(periodIndices[1], "currentPeriodIndex")) { return std::nullopt; }
	if (!serializer.writeUint32(periodIndices[2], "nextPeriodIndex")) { return std::nullopt; }
	assertFatalRelease(serializer.getBytesWritten() == value.size(), "Logical error, serialization of period indices leaves not filled bytes, buffer size: {} written: {}", value.size(), serializer.getBytesWritten());

	const Lmdb::ReturnCode putResult = periodIndicesDbResult->put(idxBuffer, value);
	if (putResult != Lmdb::ReturnCode::Success) [[unlikely]]
	{
		return std::nullopt;
	}

	const Lmdb::ReturnCode commitResult = Lmdb::commitTransactionNoCursors(std::move(*transactionResult));
	if (commitResult != Lmdb::ReturnCode::Success) [[unlikely]]
	{
		return std::nullopt;
	}

	// we only return the value if we properly consumed it (have written the increased value to the DB)
	return resultIndex;
}

ClientConfigStorage::ClientConfigStorage(Lmdb::ReadWriteEnvironment&& environment) noexcept
	: mEnvironment(std::move(environment))
{
}
