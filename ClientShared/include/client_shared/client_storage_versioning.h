// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#pragma once

#include "common_shared/storage/storage_updater.h"

namespace ClientStorageVersioning
{
	Lmdb::StorageUpdater createClientConfigStorageUpdater() noexcept;
	Lmdb::StorageUpdater createClientSentFilesStorageUpdater() noexcept;
}
