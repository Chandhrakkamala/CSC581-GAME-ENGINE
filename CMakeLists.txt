cmake_minimum_required(VERSION 3.20)
project(CSC581GameEngine LANGUAGES CXX)

include(CTest)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(SDL3 REQUIRED CONFIG)

# CTest needs the MinGW runtime DLL directory when tests are launched from
# PowerShell instead of the MSYS2 shell.
if(WIN32)
    get_filename_component(MINGW_RUNTIME_DIRECTORY "${CMAKE_CXX_COMPILER}" DIRECTORY)
endif()

find_package(Threads REQUIRED)

add_library(game_engine
    engine/src/Engine.cpp engine/src/Entity.cpp engine/src/Physics.cpp
    engine/src/Input.cpp engine/src/Collision.cpp engine/src/Scaling.cpp
    engine/src/HeadlessLoop.cpp
    # Project 2, Section 1: time
    engine/src/time/Clock.cpp engine/src/time/Timeline.cpp engine/src/time/FrameTiming.cpp
    engine/src/time/Sleep.cpp
    # Project 2, Section 3: multithreaded loop
    engine/src/thread/FrameScheduler.cpp
    # Milestone 4: events
    engine/src/event/EventManager.cpp engine/src/event/EventRegistry.cpp
    engine/src/event/CoreEvents.cpp engine/src/event/SceneState.cpp
    engine/src/event/ReplayController.cpp
    # Milestone 5: memory management and input chords
    engine/src/input/InputPatterns.cpp
)
target_include_directories(game_engine PUBLIC engine/include)
target_link_libraries(game_engine PUBLIC SDL3::SDL3 Threads::Threads)
add_executable(scaling_demo demo/scaling_demo.cpp)
target_link_libraries(scaling_demo PRIVATE game_engine)
if(WIN32)
    target_link_libraries(game_engine PUBLIC winmm)  # timeBeginPeriod in Clock.cpp
endif()

# ---------------------------------------------------------------------------
# Networking (Project 2, Sections 2, 4, 5). Separate target so the games still
# build on a machine without ZeroMQ: configure with -DENGINE_WITH_NETWORKING=OFF.
option(ENGINE_WITH_NETWORKING "Build the ZeroMQ networking module and demo" ON)
option(ENGINE_BUILD_CHANDHRA_GAME "Build Vampire Survivors and its individual game tests" ON)
option(ENGINE_BUILD_INVADERS "Build Space Invaders (Milestone 5 second game) and its tests" ON)
option(ENGINE_BUILD_BREAKER "Build Brick Breaker (Milestone 5 third game) and its tests" ON)
option(ENGINE_DECENTRALIZED_P2P "Section 5 option 2: peers with no central authority" ON)

if(ENGINE_WITH_NETWORKING)
    # Same discovery that works for the course's M4 starter in MSYS2:
    # libzmq through pkg-config, and the header-only cppzmq by locating zmq.hpp.
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(ZMQ REQUIRED IMPORTED_TARGET libzmq)
    find_path(CPPZMQ_INCLUDE_DIR zmq.hpp REQUIRED)

    add_library(game_engine_net
        engine/src/net/WireCodec.cpp
        engine/src/net/Message.cpp engine/src/net/Protocol.cpp
        engine/src/net/ClientSession.cpp engine/src/net/PeerSession.cpp
        engine/src/net/GameServer.cpp engine/src/net/NetworkEventBridge.cpp
    )
    target_include_directories(game_engine_net PUBLIC engine/include ${CPPZMQ_INCLUDE_DIR})
    target_link_libraries(game_engine_net PUBLIC game_engine PkgConfig::ZMQ)
    add_executable(snapshot_benchmark benchmarks/SnapshotBenchmark.cpp)
    target_include_directories(snapshot_benchmark PRIVATE engine/src/net)
    target_link_libraries(snapshot_benchmark PRIVATE game_engine_net)
    target_compile_definitions(snapshot_benchmark PRIVATE M3_BUILD_TYPE="${CMAKE_BUILD_TYPE}")

    if(ENGINE_DECENTRALIZED_P2P)
        target_sources(game_engine_net PRIVATE engine/src/net/WorldClock.cpp)
        target_compile_definitions(game_engine_net PUBLIC ENGINE_DECENTRALIZED_P2P)
    endif()

    add_executable(net_demo_server demo/net_demo_server.cpp demo/DemoWorld.cpp)
    target_link_libraries(net_demo_server PRIVATE game_engine_net)

    add_executable(net_demo_client demo/net_demo_client.cpp demo/DemoWorld.cpp)
    target_link_libraries(net_demo_client PRIVATE game_engine_net)
endif()

add_library(relic_run_state games/raghav_game/RelicRunState.cpp)
target_include_directories(relic_run_state PUBLIC games/raghav_game)
add_library(relic_run_world games/raghav_game/RelicRunWorld.cpp games/raghav_game/RelicRunReplay.cpp)
target_link_libraries(relic_run_world PUBLIC game_engine relic_run_state)

add_executable(raghav_game
    games/raghav_game/main.cpp
    games/raghav_game/RelicRun.cpp
)
target_link_libraries(raghav_game PRIVATE relic_run_world)

if(TARGET game_engine_net)
    add_library(relic_run_network games/raghav_game/RelicRunNetwork.cpp)
    target_link_libraries(relic_run_network PUBLIC game_engine_net relic_run_world)
    add_executable(raghav_multiplayer
        games/raghav_game/multiplayer_main.cpp
        games/raghav_game/RelicRun.cpp
    )
    target_link_libraries(raghav_multiplayer PRIVATE relic_run_network)

    add_executable(raghav_server games/raghav_game/server.cpp)
    target_link_libraries(raghav_server PRIVATE relic_run_network)
endif()

# Vampire Survivors (multiplayer): game rules shared by client and server,
# the SDL client, and the headless server. Needs the networking module.
if(TARGET game_engine_net AND ENGINE_BUILD_CHANDHRA_GAME)
    add_library(chandhra_world games/chandhra_game/VampireWorld.cpp games/chandhra_game/VampireRules.cpp games/chandhra_game/VampireGame.cpp)
    target_include_directories(chandhra_world PUBLIC games/chandhra_game)
    target_link_libraries(chandhra_world PUBLIC game_engine_net)

    # The client loads its sprites (PNG) with SDL3_image.
    # MSYS2: pacman -S mingw-w64-x86_64-sdl3-image
    find_package(SDL3_image CONFIG QUIET)
    if(NOT TARGET SDL3_image::SDL3_image)
        message(FATAL_ERROR "chandhra_game needs SDL3_image. In MSYS2 MinGW64: pacman -S mingw-w64-x86_64-sdl3-image")
    endif()

    add_executable(chandhra_game games/chandhra_game/VampireSurvivors.cpp)
    target_link_libraries(chandhra_game PRIVATE chandhra_world SDL3_image::SDL3_image)
    # Copy the sprites next to the executable after every build.
    add_custom_command(TARGET chandhra_game POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
                ${CMAKE_CURRENT_SOURCE_DIR}/games/chandhra_game/assets
                $<TARGET_FILE_DIR:chandhra_game>/assets)

    add_executable(chandhra_server games/chandhra_game/VampireServer.cpp)
    target_link_libraries(chandhra_server PRIVATE chandhra_world)
else()
    message(STATUS "Vampire Survivors skipped (networking or ENGINE_BUILD_CHANDHRA_GAME is disabled)")
endif()

# Space Invaders (Milestone 5, Section 3): single player, no networking needed.
# The rules are a library so the tests can run them without a window.
if(ENGINE_BUILD_INVADERS)
    add_library(chandhra_invaders_rules games/chandhra_invaders/InvadersGame.cpp)
    target_include_directories(chandhra_invaders_rules PUBLIC games/chandhra_invaders)
    target_link_libraries(chandhra_invaders_rules PUBLIC game_engine)

    find_package(SDL3_image CONFIG QUIET)
    if(TARGET SDL3_image::SDL3_image)
        add_executable(chandhra_invaders games/chandhra_invaders/InvadersMain.cpp
                                         games/chandhra_invaders/InvadersRender.cpp
                                         games/chandhra_invaders/InvadersSprite.cpp)
        target_link_libraries(chandhra_invaders PRIVATE chandhra_invaders_rules SDL3_image::SDL3_image)
        add_custom_command(TARGET chandhra_invaders POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                    ${CMAKE_CURRENT_SOURCE_DIR}/games/chandhra_invaders/assets
                    $<TARGET_FILE_DIR:chandhra_invaders>/assets)
    else()
        message(STATUS "Space Invaders window skipped: needs SDL3_image (MSYS2: pacman -S mingw-w64-x86_64-sdl3-image)")
    endif()
endif()

# Brick Breaker (Milestone 5, Section 4): single player, no networking and no
# image files needed. The rules are a library so the tests can run them
# without a window.
if(ENGINE_BUILD_BREAKER)
    add_library(chandhra_breaker_rules games/chandhra_breaker/BreakerGame.cpp)
    target_include_directories(chandhra_breaker_rules PUBLIC games/chandhra_breaker)
    target_link_libraries(chandhra_breaker_rules PUBLIC game_engine)

    add_executable(chandhra_breaker games/chandhra_breaker/BreakerMain.cpp
                                    games/chandhra_breaker/BreakerRender.cpp)
    target_link_libraries(chandhra_breaker PRIVATE chandhra_breaker_rules)
endif()

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

if(WIN32 AND MINGW)
    foreach(app raghav_game raghav_multiplayer raghav_server chandhra_invaders chandhra_breaker)
        if(TARGET ${app})
            add_custom_command(TARGET ${app} POST_BUILD
                COMMAND ${CMAKE_COMMAND}
                    "-DPROGRAM=$<TARGET_FILE:${app}>"
                    "-DDESTINATION=$<TARGET_FILE_DIR:${app}>"
                    "-DRUNTIME_DIR=${MINGW_RUNTIME_DIRECTORY}"
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CopyRuntime.cmake"
                VERBATIM)
        endif()
    endforeach()
endif()
