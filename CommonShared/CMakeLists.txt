# Copyright (C) Pavel Grebnev 2026
# Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

cmake_minimum_required(VERSION 3.22.1)

set(COMMON_SHARED_ROOT ${CMAKE_CURRENT_LIST_DIR})

set(COMMON_SHARED_INCLUDE_BASE_DIR ${COMMON_SHARED_ROOT}/include)
set(COMMON_SHARED_INCLUDE_DIR ${COMMON_SHARED_INCLUDE_BASE_DIR}/common_shared)
set(COMMON_SHARED_SRC_DIR ${COMMON_SHARED_ROOT}/src)

# set monocypher into a separate library so it doesn't use the same compiler flags
set(MONOCYPHER_ROOT ${COMMON_SHARED_ROOT}/deps/monocypher-4.0.2)
add_library(Monocypher STATIC)
target_sources(Monocypher PRIVATE ${MONOCYPHER_ROOT}/src/monocypher.c)
target_include_directories(Monocypher PRIVATE ${MONOCYPHER_ROOT}/src)

set(LMDB_ROOT ${COMMON_SHARED_ROOT}/deps/lmdb/libraries)
add_library(LMDB STATIC)
target_sources(LMDB PRIVATE
	${LMDB_ROOT}/liblmdb/mdb.c
	${LMDB_ROOT}/liblmdb/midl.c
)

add_library(CommonShared STATIC)

if(MSVC)
	target_compile_options(CommonShared PRIVATE /W4 /WX)
else()
	target_compile_options(CommonShared PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

target_include_directories(CommonShared
	PRIVATE
		${COMMON_SHARED_INCLUDE_BASE_DIR}
		${MONOCYPHER_ROOT}/src
		${LMDB_ROOT}
	PUBLIC
		${COMMON_SHARED_ROOT}/deps/zstring_view/include
)

target_sources(CommonShared
	PRIVATE
		${COMMON_SHARED_SRC_DIR}/cryptography/noise/cipher_utils.cpp
		${COMMON_SHARED_SRC_DIR}/cryptography/primitives/argon2_functions.cpp
		${COMMON_SHARED_SRC_DIR}/cryptography/primitives/cipher_functions.cpp
		${COMMON_SHARED_SRC_DIR}/cryptography/primitives/hash_functions.cpp
		${COMMON_SHARED_SRC_DIR}/cryptography/utils/crypto_wipe.cpp
		${COMMON_SHARED_SRC_DIR}/cryptography/utils/erasable_data.cpp
		${COMMON_SHARED_SRC_DIR}/cryptography/utils/identification_tags.cpp
		${COMMON_SHARED_SRC_DIR}/cryptography/utils/random.cpp
		${COMMON_SHARED_SRC_DIR}/debug/assert.cpp
		${COMMON_SHARED_SRC_DIR}/debug/debug_print_helpers.cpp
		${COMMON_SHARED_SRC_DIR}/debug/log.cpp
		${COMMON_SHARED_SRC_DIR}/network/utils.cpp
		${COMMON_SHARED_SRC_DIR}/nsd/nsd_utils.cpp
		${COMMON_SHARED_SRC_DIR}/nsd/nsd_utils_internal.cpp
		${COMMON_SHARED_SRC_DIR}/nsd/hidden_nsd/hidden_nsd_client.cpp
		${COMMON_SHARED_SRC_DIR}/nsd/hidden_nsd/hidden_nsd_server.cpp
		${COMMON_SHARED_SRC_DIR}/cryptography/utils/secret_derivation.cpp
		${COMMON_SHARED_SRC_DIR}/serialization/number_serialization.cpp
		${COMMON_SHARED_SRC_DIR}/serialization/raw_data_serialization.cpp
		${COMMON_SHARED_SRC_DIR}/serialization/serialization_helpers.cpp
		${COMMON_SHARED_SRC_DIR}/serialization/string_serialization.cpp
		${COMMON_SHARED_SRC_DIR}/storage/lmdb_basic_types.cpp
		${COMMON_SHARED_SRC_DIR}/storage/lmdb_cleanup.cpp
		${COMMON_SHARED_SRC_DIR}/storage/lmdb_cursor.cpp
		${COMMON_SHARED_SRC_DIR}/storage/lmdb_database.cpp
		${COMMON_SHARED_SRC_DIR}/storage/lmdb_environment.cpp
		${COMMON_SHARED_SRC_DIR}/storage/lmdb_helpers.cpp
		${COMMON_SHARED_SRC_DIR}/storage/lmdb_transaction.cpp
		${COMMON_SHARED_SRC_DIR}/storage/storage_updater.cpp
		${COMMON_SHARED_SRC_DIR}/utils/console_input.cpp
)

if(MSVC)
	set(PLATFORM_LIBRARIES ws2_32 wsock32 bcrypt)
else()
	set(PLATFORM_LIBRARIES "")
endif()

target_link_libraries(CommonShared
	PRIVATE
		Monocypher
		LMDB
		${PLATFORM_LIBRARIES}
)
