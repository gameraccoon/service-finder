// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include <cstdint>
#include <limits>
#include <memory>
#include <vector>

namespace Lmdb
{
	class Environment;
	class ReadWriteEnvironment;
	class ReadWriteTransaction;
	class Cursor;
	class ReadWriteCursor;

	// The class assumes that the LMDB Environment that is being updated contains a named database
	// called 'version' which contains only one record with a one byte key 0x00 that contains
	// a 4 byte number as a value.
	// The number typically only grows with time, but this is not a technical requirement.
	class StorageUpdater
	{
	public:
		using VersionType = uint32_t;
		static constexpr VersionType InvalidVersion = std::numeric_limits<VersionType>::max();

		struct UpdateResult
		{
			bool isSuccess = false;
			// the transaction in which the changes were made,
			// needs to be provided back, so the code can commit the version change
			std::unique_ptr<ReadWriteTransaction> transaction;
			// cursors to be closed when committing or aborting the transaction
			// this is due to LMDB being really picky about the order of things being closed
			std::vector<std::unique_ptr<Cursor>> usedCursors;

			// some wrappers for common cases
			static UpdateResult successWithTransaction(ReadWriteTransaction&& txn) noexcept;
			static UpdateResult failureWithoutTransaction() noexcept;
			static UpdateResult failureWithTransaction(ReadWriteTransaction&& txn) noexcept;
			static UpdateResult successWithTransactionAndRwCursor(ReadWriteTransaction&& txn, ReadWriteCursor&& cursor) noexcept;
			static UpdateResult failureWithTransactionAndRwCursor(ReadWriteTransaction&& txn, ReadWriteCursor&& cursor) noexcept;
		};

		using UpdateFunction = UpdateResult (*)(ReadWriteEnvironment& /*environment*/);

		explicit StorageUpdater(VersionType latestVersion) noexcept;

		// this function should be called before registering any updaters
		void registerInitialVersion(VersionType versionNumber) noexcept;

		// this function should be sequentially called for all version upgrade steps that can possibly apply
		// it should be called in order of their applications (they won't be sorted by version number)
		// the provided version number, is the version it updates to
		void registerUpdateFunction(VersionType versionNumber, UpdateFunction function) noexcept;

		// the version will be read, then every updater after the version will be applied
		// (not necessary following version numbers, read above)
		// returns true if successfully updated to the latest version (or already was on the latest version)
		// returns false if any error occurred
		[[nodiscard]] bool updateStorage(ReadWriteEnvironment& environment) const noexcept;

		[[nodiscard]] VersionType getLatestVersion() const noexcept { return mLatestVersion; }

		[[nodiscard]] static VersionType tryReadVersion(Environment& environment) noexcept;
		[[nodiscard]] static bool trySetVersion(ReadWriteEnvironment& environment, VersionType version) noexcept;

	private:
		std::vector<std::pair<VersionType, UpdateFunction>> mUpdateFunctions;
		const VersionType mLatestVersion = InvalidVersion;
	};
} // namespace Lmdb
