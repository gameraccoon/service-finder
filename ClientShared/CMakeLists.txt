# Copyright (C) Pavel Grebnev 2026
# Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

cmake_minimum_required(VERSION 3.22.1)

set(CLIENT_SHARED_ROOT ${CMAKE_CURRENT_LIST_DIR})

set(CLIENT_SHARED_INCLUDE_BASE_DIR ${CLIENT_SHARED_ROOT}/include)
set(CLIENT_SHARED_INCLUDE_DIR ${CLIENT_SHARED_INCLUDE_BASE_DIR}/client_shared)
set(CLIENT_SHARED_SRC_DIR ${CLIENT_SHARED_ROOT}/src)

add_library(ClientShared STATIC)

if(MSVC)
	target_compile_options(ClientShared PRIVATE /W4 /WX)
else()
	target_compile_options(ClientShared PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

target_include_directories(ClientShared
	PRIVATE
		${MAIN_ROOT}/CommonShared/include
		${CLIENT_SHARED_INCLUDE_BASE_DIR}
	PUBLIC
		${CLIENT_SHARED_INCLUDE_BASE_DIR}
)

target_sources(ClientShared
	PRIVATE
		${CLIENT_SHARED_SRC_DIR}/client_connection_helpers.cpp
		${CLIENT_SHARED_SRC_DIR}/client_storage.cpp
		${CLIENT_SHARED_SRC_DIR}/client_storage_versioning.cpp
		${CLIENT_SHARED_SRC_DIR}/hidden_nsd_client_wrapper.cpp
		${CLIENT_SHARED_SRC_DIR}/nsd_client.cpp
		${CLIENT_SHARED_SRC_DIR}/nsd_resolve.cpp
)

target_link_libraries(ClientShared
	PUBLIC
		CommonShared
)
