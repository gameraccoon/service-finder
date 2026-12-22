// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "client_shared/client_storage_versioning.h"

namespace ClientStorageVersioning
{
	Lmdb::StorageUpdater createClientConfigStorageUpdater() noexcept
	{
		Lmdb::StorageUpdater updater(0);
		updater.registerInitialVersion(0);

		return updater;
	}
} // namespace ClientStorageVersioning
