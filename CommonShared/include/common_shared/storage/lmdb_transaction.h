// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include "common_shared/storage/lmdb_basic_types.h"

struct MDB_txn;

namespace Lmdb
{
	class Transaction
	{
	public:
		// inlining these, since they are called a lot
		virtual ~Transaction() noexcept
		{
			if (mMdbTransaction)
			{
				abortTransactionUnchecked();
			}
		}

		Transaction(const Transaction&) = delete;
		Transaction& operator=(const Transaction&) = delete;

		Transaction(Transaction&& other) noexcept
			: Transaction(other.mMdbTransaction)
		{
			other.mMdbTransaction = nullptr;
		}

		Transaction& operator=(Transaction&& other) noexcept
		{
			if (this == &other)
			{
				return *this;
			}
			if (mMdbTransaction)
			{
				abortTransactionUnchecked();
			}
			mMdbTransaction = other.mMdbTransaction;
			other.mMdbTransaction = nullptr;
			return *this;
		}

		[[nodiscard]] bool isValid() const noexcept { return mMdbTransaction != nullptr; }
		[[nodiscard]] MDB_txn* getRaw() noexcept { return mMdbTransaction; }
		[[nodiscard]] MDB_txn* consumeRaw() noexcept;

	protected:
		Transaction(MDB_txn* mdbTransaction) noexcept
			: mMdbTransaction(mdbTransaction)
		{
		}

		// hack to ensure Transaction can't be instantiated by itself
		virtual void makeMeAbstract() const noexcept = 0;

		void abortTransactionUnchecked() noexcept;

	protected:
		MDB_txn* mMdbTransaction;
	};

	class Environment;
	class ReadOnlyTransaction : public Transaction
	{
	public:
		static Result<ReadOnlyTransaction> create(Environment& environment) noexcept;

	protected:
		void makeMeAbstract() const noexcept override {}

	private:
		ReadOnlyTransaction(MDB_txn* mdbTransaction) noexcept;
	};

	class ReadWriteEnvironment;
	class ReadWriteTransaction : public Transaction
	{
	public:
		static Result<ReadWriteTransaction> create(ReadWriteEnvironment& environment) noexcept;

	protected:
		void makeMeAbstract() const noexcept override {}

	private:
		ReadWriteTransaction(MDB_txn* mdbTransaction) noexcept;
	};
} // namespace Lmdb
