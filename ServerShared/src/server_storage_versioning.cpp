// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "server_shared/server_storage_versioning.h"

namespace ServerStorageVersioning
{
	Lmdb::StorageUpdater createServerConfigStorageUpdater() noexcept
	{
		// Initial version: confirmed clients (name + shared secret), config (server id),
		// and consumed identification tag indices.
		Lmdb::StorageUpdater updater(0);
		updater.registerInitialVersion(0);

		return updater;
	}
} // namespace ServerStorageVersioning
