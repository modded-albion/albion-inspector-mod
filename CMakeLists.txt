# ******************************************************************************
# Copyright (c) 2026 Masters of Albion Reforged developers
# ******************************************************************************

# The inspector mod of Masters of Albion: a mod DLL for the mod loader. It answers the queries of the tools on
# 127.0.0.1 (the protocol and the port of the inspector of the research mod): the dump of the managed types, the types,
# the call of a method, and the queries of the loader and of the other mods through the loader. The DLL uses only the
# static C runtime and static libraries.

cmake_minimum_required(VERSION 3.25 FATAL_ERROR)

project(
  moa_inspector
  VERSION 0.1.1
  LANGUAGES C CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(MOA_INSPECTOR_BUILD_TESTS "Build the tests of the inspector" ON)

# The shared code (git submodule).
add_subdirectory(external/common)

# The parts of the inspector that do not need the game: the protocol, the table of the queries, the wait for the main
# thread and the settings.
add_library(
  moa_inspector_core STATIC
  src/core/InspectorSettings.h
  src/core/Protocol.h
  src/core/QueryTable.h
  src/core/InspectorSettings.cpp
  src/core/Protocol.cpp
  src/core/QueryTable.cpp
)
target_include_directories(moa_inspector_core PUBLIC src)
target_link_libraries(moa_inspector_core PUBLIC moa_common moa_mod_core)
moa_set_warnings(moa_inspector_core)

if (WIN32)
  # The TCP server on 127.0.0.1. It needs no game: the tests connect to it.
  add_library(moa_inspector_net STATIC src/net/Server.h src/net/Server.cpp)
  target_include_directories(moa_inspector_net PUBLIC src)
  target_compile_definitions(moa_inspector_net PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(moa_inspector_net PUBLIC moa_inspector_core moa_mod_spdlog ws2_32)
  moa_set_warnings(moa_inspector_net)

  add_library(
    inspector SHARED
    src/game/Dumper.cpp
    src/game/Dumper.h
    src/game/GameQueries.cpp
    src/game/GameQueries.h
    src/game/ModMain.cpp
  )
  target_include_directories(inspector PRIVATE src)
  # The version of the mod comes from project(), so one change of the version is enough.
  target_compile_definitions(inspector PRIVATE MOA_MOD_VERSION="${PROJECT_VERSION}")
  target_link_libraries(inspector PRIVATE moa_inspector_core moa_inspector_net moa_mod_game moa_mod_sdk)
  moa_set_warnings(inspector)
endif ()

if (MOA_INSPECTOR_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif ()
