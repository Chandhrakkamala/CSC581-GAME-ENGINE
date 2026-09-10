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

add_library(game_engine
    engine/src/Engine.cpp engine/src/Entity.cpp engine/src/Physics.cpp
    engine/src/Input.cpp engine/src/Collision.cpp engine/src/Scaling.cpp
)
target_include_directories(game_engine PUBLIC engine/include)
target_link_libraries(game_engine PUBLIC SDL3::SDL3)

add_library(relic_run_state games/raghav_game/RelicRunState.cpp)
target_include_directories(relic_run_state PUBLIC games/raghav_game)

add_executable(raghav_game
    games/raghav_game/main.cpp
    games/raghav_game/RelicRun.cpp
)
target_link_libraries(raghav_game PRIVATE game_engine relic_run_state)

add_executable(chandhra_game games/chandhra_game/VampireSurvivors.cpp)
target_link_libraries(chandhra_game PRIVATE game_engine)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
