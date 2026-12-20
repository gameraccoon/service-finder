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
)

target_sources(CommonShared
	PRIVATE
		${COMMON_SHARED_SRC_DIR}/cryptography/noise/cipher_utils.cpp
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
		${COMMON_SHARED_SRC_DIR}/nsd/hidden_nsd/secret_derivation.cpp
		${COMMON_SHARED_SRC_DIR}/serialization/number_serialization.cpp
		${COMMON_SHARED_SRC_DIR}/serialization/raw_data_serialization.cpp
		${COMMON_SHARED_SRC_DIR}/serialization/serialization_helpers.cpp
		${COMMON_SHARED_SRC_DIR}/serialization/string_serialization.cpp
)

if(MSVC)
	set(PLATFORM_LIBRARIES ws2_32 wsock32 bcrypt)
else()
	set(PLATFORM_LIBRARIES "")
endif()

target_link_libraries(CommonShared
	PRIVATE
		Monocypher
		${PLATFORM_LIBRARIES}
)
