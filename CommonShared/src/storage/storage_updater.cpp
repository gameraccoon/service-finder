// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "common_shared/storage/storage_updater.h"

#include <algorithm>
#include <array>

#include "common_shared/debug/assert.h"
#include "common_shared/serialization/number_serialization.h"
#include "common_shared/storage/lmdb_cleanup.h"
#include "common_shared/storage/lmdb_helpers.h"
#include <common_shared/storage/lmdb_cursor.h>
#include <common_shared/storage/lmdb_environment.h>
#include <common_shared/storage/lmdb_transaction.h>

namespace Lmdb
{
	namespace Internal
	{
		static constexpr std::zstring_view VersionDbName = "version";
		static constexpr std::array<std::byte, 1> VersionKey = { std::byte(0x00) };
	}

	StorageUpdater::UpdateResult StorageUpdater::UpdateResult::successWithTransaction(Lmdb::ReadWriteTransaction&& txn) noexcept
	{
		auto txnPtr = std::make_unique<Lmdb::ReadWriteTransaction>(std::move(txn));
		return StorageUpdater::UpdateResult{
			.isSuccess = true,
			.transaction = std::move(txnPtr),
			.usedCursors = {},
		};
	}

	StorageUpdater::UpdateResult StorageUpdater::UpdateResult::failureWithoutTransaction() noexcept
	{
		return StorageUpdater::UpdateResult{
			.isSuccess = false,
			.transaction = nullptr,
			.usedCursors = {},
		};
	}

	StorageUpdater::UpdateResult StorageUpdater::UpdateResult::failureWithTransaction(Lmdb::ReadWriteTransaction&& txn) noexcept
	{
		auto txnPtr = std::make_unique<Lmdb::ReadWriteTransaction>(std::move(txn));
		return StorageUpdater::UpdateResult{
			.isSuccess = false,
			.transaction = std::move(txnPtr),
			.usedCursors = {},
		};
	}

	StorageUpdater::UpdateResult StorageUpdater::UpdateResult::successWithTransactionAndRwCursor(Lmdb::ReadWriteTransaction&& txn, Lmdb::ReadWriteCursor&& cursor) noexcept
	{
		auto txnPtr = std::make_unique<Lmdb::ReadWriteTransaction>(std::move(txn));
		auto cursorPtr = std::make_unique<Lmdb::ReadWriteCursor>(std::move(cursor));
		std::vector<std::unique_ptr<Lmdb::Cursor>> cursors;
		cursors.push_back(std::move(cursorPtr));
		return StorageUpdater::UpdateResult{
			.isSuccess = true,
			.transaction = std::move(txnPtr),
			.usedCursors = std::move(cursors),
		};
	}

	StorageUpdater::UpdateResult StorageUpdater::UpdateResult::failureWithTransactionAndRwCursor(Lmdb::ReadWriteTransaction&& txn, Lmdb::ReadWriteCursor&& cursor) noexcept
	{
		auto txnPtr = std::make_unique<Lmdb::ReadWriteTransaction>(std::move(txn));
		auto cursorPtr = std::make_unique<Lmdb::ReadWriteCursor>(std::move(cursor));
		std::vector<std::unique_ptr<Lmdb::Cursor>> cursors;
		cursors.push_back(std::move(cursorPtr));
		return StorageUpdater::UpdateResult{
			.isSuccess = false,
			.transaction = std::move(txnPtr),
			.usedCursors = std::move(cursors),
		};
	}

	StorageUpdater::StorageUpdater(VersionType latestVersion) noexcept
		: mLatestVersion(latestVersion)
	{
		debugAssert(latestVersion != InvalidVersion, "Logical error: we tried to initialize the updated with an invalid version, this is not supported");
	}

	void StorageUpdater::registerInitialVersion(VersionType versionNumber) noexcept
	{
		assertFatalRelease(mUpdateFunctions.empty(), "Logical error: we are trying to set initial version twice, or after we registered other updaters");
		debugAssert(versionNumber != InvalidVersion, "Logical error: the invalid version value is reserved and can't be used as a real version");

		mUpdateFunctions.emplace_back(versionNumber, nullptr);
	}

	void StorageUpdater::registerUpdateFunction(VersionType versionNumber, UpdateFunction function) noexcept
	{
		assertFatalRelease(!mUpdateFunctions.empty(), "Logical error: we are trying register an updater before we set the initial version");
		assertFatalRelease(function != nullptr, "Logical error: trying to register an empty updater function");
		debugAssert(versionNumber != InvalidVersion, "Logical error: the invalid version value is reserved and can't be used as a real version");
		debugAssert(
			std::none_of(mUpdateFunctions.begin(), mUpdateFunctions.end(), [versionNumber](const auto& update) {
				return update.first == versionNumber;
			}),
			"Logical error: trying to register two updaters for the same version"
		);

		mUpdateFunctions.emplace_back(versionNumber, function);
	}

	bool StorageUpdater::updateStorage(Lmdb::ReadWriteEnvironment& environment) const noexcept
	{
		assertFatalRelease(!mUpdateFunctions.empty(), "Logical error: running storage updater before we set the initial version");
		assertFatalRelease(mUpdateFunctions.back().first == mLatestVersion, "Logical error: trying to run update process without registering all the updaters or not setting the latest version correctly");

		VersionType currentVersion = tryReadVersion(environment);
		if (currentVersion == InvalidVersion)
		{
			return false;
		}

		if (currentVersion == mLatestVersion)
		{
			return true;
		}

		// go from oldest to latest updaters and find the one that has the current version
		auto it = std::find_if(mUpdateFunctions.begin(), mUpdateFunctions.end(), [currentVersion](const auto& pair) {
			return pair.first == currentVersion;
		});

		if (it == mUpdateFunctions.end()) [[unlikely]]
		{
			// nonexsistent version, don't know how to upgrade
			return false;
		}

		// start from the next updater
		++it;

		// for each remaining upgrade step
		for (; it != mUpdateFunctions.end(); ++it)
		{
			if (it->second == nullptr) [[unlikely]]
			{
				// should never get here, but as a safety measure
				return false;
			}

			UpdateResult result = it->second(environment);

			// treat this as failure that we don't need to act on
			if (!result.transaction) [[unlikely]]
			{
				return false;
			}

			// either commit or reject
			if (result.isSuccess) [[likely]]
			{
				// update the version in the same transaction with the main change,
				// so we always have consistent database state, no matter where we crash or abort
				Lmdb::Result<Lmdb::ReadWriteDatabase> versionDb = Lmdb::ReadWriteDatabase::open(*result.transaction, Internal::VersionDbName);
				if (versionDb.isError()) [[unlikely]]
				{
					return false;
				}

				std::array<std::byte, sizeof(VersionType)> versionValue;
				Serialization::writeUint32(versionValue, it->first);
				Lmdb::ReturnCode returnCode = versionDb->put(Internal::VersionKey, versionValue);
				if (returnCode != Lmdb::ReturnCode::Success) [[unlikely]]
				{
					return false;
				}

				// close all the cursors right before committing
				result.usedCursors.clear();
				returnCode = Lmdb::commitTransactionNoCursors(std::move(*result.transaction));
				if (returnCode != Lmdb::ReturnCode::Success) [[unlikely]]
				{
					return false;
				}

				currentVersion = it->first;
			}
			else
			{
				// first, clear the cursors, then close the transaction, which will abort it
				result.usedCursors.clear();
				result.transaction.reset();
				return false;
			}
		}

		assertFatalRelease(currentVersion == mLatestVersion, "Logical error: successful upgrading didn't result in matching versions");

		return true;
	}

	StorageUpdater::VersionType StorageUpdater::tryReadVersion(Environment& environment) noexcept
	{
		Lmdb::Result<Lmdb::ReadOnlySingleDbWrapper> wrapper = Lmdb::openReadOnlySingleDbTransaction(environment, Internal::VersionDbName);
		if (wrapper.isError()) [[unlikely]]
		{
			// since it is read-only, it also fails if the table doesn't exist
			return InvalidVersion;
		}

		std::array<std::byte, sizeof(VersionType)> value;
		size_t readBytes = 0;
		Lmdb::ReturnCode returnCode = wrapper->database.get(Internal::VersionKey, value, readBytes);
		if (returnCode != Lmdb::ReturnCode::Success || readBytes != sizeof(VersionType)) [[unlikely]]
		{
			return InvalidVersion;
		}

		return Serialization::readUint32(value);
	}

	[[nodiscard]] bool StorageUpdater::trySetVersion(ReadWriteEnvironment& environment, VersionType version) noexcept
	{
		Lmdb::Result<Lmdb::ReadWriteSingleDbWrapper> wrapper = Lmdb::openReadWriteSingleDbTransaction(environment, Internal::VersionDbName);
		if (wrapper.isError()) [[unlikely]]
		{
			return false;
		}

		std::array<std::byte, sizeof(VersionType)> versionValue;
		Serialization::writeUint32(versionValue, version);
		Lmdb::ReturnCode returnCode = wrapper->database.put(Internal::VersionKey, versionValue);
		if (returnCode != Lmdb::ReturnCode::Success) [[unlikely]]
		{
			return false;
		}

		returnCode = Lmdb::commitTransactionNoCursors(std::move(wrapper->transaction));
		if (returnCode != Lmdb::ReturnCode::Success) [[unlikely]]
		{
			return false;
		}

		return true;
	}
} // namespace Lmdb
