cmake_minimum_required(VERSION 3.20)
project(HomecGameServer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ── Dependencies ──────────────────────────────────────────────────────────────
find_package(PostgreSQL REQUIRED)
find_package(OpenSSL    REQUIRED)

# hiredis: try cmake config first, fall back to pkg-config
find_package(hiredis QUIET)
if(NOT hiredis_FOUND)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(HIREDIS REQUIRED hiredis)
    add_library(hiredis::hiredis INTERFACE IMPORTED)
    target_include_directories(hiredis::hiredis INTERFACE ${HIREDIS_INCLUDE_DIRS})
    target_link_libraries(hiredis::hiredis      INTERFACE ${HIREDIS_LIBRARIES})
endif()

# ── Sources ───────────────────────────────────────────────────────────────────
file(GLOB_RECURSE SOURCES
    "${CMAKE_SOURCE_DIR}/src/*.cpp"
    "${CMAKE_SOURCE_DIR}/main.cpp"
)

set(SHARED_CHAT_SOURCES
    "${CMAKE_SOURCE_DIR}/../Shared/Chat/ChatProtocol.cpp"
)

add_executable(HomecGameServer ${SOURCES} ${SHARED_CHAT_SOURCES})

target_include_directories(HomecGameServer PRIVATE
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/../Shared
    ${PostgreSQL_INCLUDE_DIRS}
)

# ── Platform definitions & linking ────────────────────────────────────────────
if(WIN32)
    target_compile_definitions(HomecGameServer PRIVATE HOMEC_WINDOWS HAS_LIBPQ HAS_HIREDIS)
    target_link_libraries(HomecGameServer PRIVATE
        PostgreSQL::PostgreSQL
        hiredis::hiredis
        OpenSSL::SSL
        OpenSSL::Crypto
        Ws2_32
    )
elseif(UNIX)
    target_compile_definitions(HomecGameServer PRIVATE HOMEC_LINUX HAS_LIBPQ HAS_HIREDIS)
    target_link_libraries(HomecGameServer PRIVATE
        PostgreSQL::PostgreSQL
        hiredis::hiredis
        OpenSSL::SSL
        OpenSSL::Crypto
        pthread
    )
endif()

# ── Install ───────────────────────────────────────────────────────────────────
install(TARGETS HomecGameServer DESTINATION bin)
