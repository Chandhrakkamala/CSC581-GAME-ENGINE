add_executable(event_manager_tests EventManagerTests.cpp)
add_executable(input_device_tests InputDeviceTests.cpp)
target_link_libraries(input_device_tests PRIVATE game_engine)
add_test(NAME input_device_tests COMMAND input_device_tests)
set_tests_properties(input_device_tests PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_RENDER_DRIVER=software")
if(WIN32)
    set_property(TEST input_device_tests APPEND PROPERTY ENVIRONMENT "PATH=${MINGW_RUNTIME_DIRECTORY}")
endif()
target_link_libraries(event_manager_tests PRIVATE game_engine)
add_test(NAME event_manager_tests COMMAND event_manager_tests)
if(WIN32)
    set_tests_properties(event_manager_tests PROPERTIES
        ENVIRONMENT "PATH=${MINGW_RUNTIME_DIRECTORY}")
endif()

add_executable(milestone1_engine_intent_tests
    EngineIntentTests.cpp
)

add_executable(milestone3_world_tests Milestone3WorldTests.cpp)
target_link_libraries(milestone3_world_tests PRIVATE relic_run_world)
add_test(NAME milestone3_world_tests COMMAND milestone3_world_tests)
add_executable(relic_run_event_tests RelicRunEventTests.cpp)
target_link_libraries(relic_run_event_tests PRIVATE relic_run_world)
add_test(NAME relic_run_event_tests COMMAND relic_run_event_tests)
if(WIN32)
    set_tests_properties(relic_run_event_tests PROPERTIES ENVIRONMENT "PATH=${MINGW_RUNTIME_DIRECTORY}")
endif()
add_executable(relic_run_presentation_tests
    RelicRunPresentationTests.cpp
    ../games/raghav_game/RelicRun.cpp
)
target_link_libraries(relic_run_presentation_tests PRIVATE relic_run_world)
add_test(NAME relic_run_presentation_tests COMMAND relic_run_presentation_tests)
if(WIN32)
    set_tests_properties(milestone3_world_tests PROPERTIES ENVIRONMENT "PATH=${MINGW_RUNTIME_DIRECTORY}")
    set_tests_properties(relic_run_presentation_tests PROPERTIES ENVIRONMENT "PATH=${MINGW_RUNTIME_DIRECTORY}")
endif()

target_link_libraries(milestone1_engine_intent_tests PRIVATE game_engine)
target_compile_features(milestone1_engine_intent_tests PRIVATE cxx_std_17)

add_test(
    NAME milestone1_engine_intent_tests
    COMMAND milestone1_engine_intent_tests
)

if(WIN32)
    set_tests_properties(milestone1_engine_intent_tests PROPERTIES
        ENVIRONMENT "PATH=${MINGW_RUNTIME_DIRECTORY}"
    )
endif()

add_executable(relic_run_intent_tests
    RelicRunIntentTests.cpp
)
target_include_directories(relic_run_intent_tests PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(relic_run_intent_tests PRIVATE relic_run_state)

add_test(
    NAME relic_run_intent_tests
    COMMAND relic_run_intent_tests
)

if(WIN32)
    set_tests_properties(relic_run_intent_tests PROPERTIES
        ENVIRONMENT "PATH=${MINGW_RUNTIME_DIRECTORY}"
    )
endif()

# Project 2 engine tests: time, threading, and (if built) message encoding.
add_executable(project2_engine_tests Project2EngineTests.cpp)
target_link_libraries(project2_engine_tests PRIVATE game_engine)
if(TARGET game_engine_net)
    target_link_libraries(project2_engine_tests PRIVATE game_engine_net)
    target_compile_definitions(project2_engine_tests PRIVATE ENGINE_TESTS_WITH_NETWORKING)
endif()

add_test(NAME project2_engine_tests COMMAND project2_engine_tests)

if(WIN32)
    set_tests_properties(project2_engine_tests PROPERTIES
        ENVIRONMENT "PATH=${MINGW_RUNTIME_DIRECTORY}"
    )
endif()

# End-to-end networking tests: a real server and clients over localhost TCP.
if(TARGET game_engine_net)
    add_executable(relic_run_network_tests RelicRunNetworkTests.cpp)
    target_link_libraries(relic_run_network_tests PRIVATE relic_run_network)
    add_test(NAME relic_run_network_tests COMMAND relic_run_network_tests)
    set_tests_properties(relic_run_network_tests PROPERTIES TIMEOUT 60)
    if(WIN32)
        set_tests_properties(relic_run_network_tests PROPERTIES ENVIRONMENT "PATH=${MINGW_RUNTIME_DIRECTORY}")
    endif()
    add_executable(milestone3_network_tests Milestone3NetworkTests.cpp)
    target_link_libraries(milestone3_network_tests PRIVATE game_engine_net)
    add_test(NAME milestone3_network_tests COMMAND milestone3_network_tests)
    set_tests_properties(milestone3_network_tests PROPERTIES TIMEOUT 60)
    if(WIN32)
        set_tests_properties(milestone3_network_tests PROPERTIES ENVIRONMENT "PATH=${MINGW_RUNTIME_DIRECTORY}")
    endif()
    add_executable(project2_network_tests Project2NetworkTests.cpp)
    target_link_libraries(project2_network_tests PRIVATE game_engine_net)
    add_test(NAME project2_network_tests COMMAND project2_network_tests)
    set_tests_properties(project2_network_tests PROPERTIES TIMEOUT 120)
    if(WIN32)
        set_tests_properties(project2_network_tests PROPERTIES
            ENVIRONMENT "PATH=${MINGW_RUNTIME_DIRECTORY}"
        )
    endif()
endif()

# Vampire Survivors game rules (bats, player status). No networking or window.
if(TARGET chandhra_world)
    add_executable(vampire_world_tests VampireWorldTests.cpp)
    target_link_libraries(vampire_world_tests PRIVATE chandhra_world)
    add_test(NAME vampire_world_tests COMMAND vampire_world_tests)
    add_executable(vampire_event_tests VampireEventTests.cpp)
    target_link_libraries(vampire_event_tests PRIVATE chandhra_world)
    add_test(NAME vampire_event_tests COMMAND vampire_event_tests)
    if(WIN32)
        set_tests_properties(vampire_event_tests PROPERTIES
            ENVIRONMENT "PATH=${MINGW_RUNTIME_DIRECTORY}"
        )
    endif()
    if(WIN32)
        set_tests_properties(vampire_world_tests PROPERTIES
            ENVIRONMENT "PATH=${MINGW_RUNTIME_DIRECTORY}"
        )
    endif()
endif()

# Milestone 4: event registry, bridge rules, replay (no sockets needed at run time).
if(TARGET game_engine_net)
    add_executable(event_system_tests EventSystemTests.cpp)
    target_link_libraries(event_system_tests PRIVATE game_engine_net)
    add_test(NAME event_system_tests COMMAND event_system_tests)
    # Real server and two real clients over localhost TCP.
    add_executable(event_network_tests EventNetworkTests.cpp)
    target_link_libraries(event_network_tests PRIVATE game_engine_net)
    add_test(NAME event_network_tests COMMAND event_network_tests)
    set_tests_properties(event_network_tests PROPERTIES TIMEOUT 120)
    if(WIN32)
        set_tests_properties(event_network_tests PROPERTIES ENVIRONMENT "PATH=${MINGW_RUNTIME_DIRECTORY}")
    endif()
    if(WIN32)
        set_tests_properties(event_system_tests PROPERTIES ENVIRONMENT "PATH=${MINGW_RUNTIME_DIRECTORY}")
    endif()
endif()

# Milestone 5: memory allocators and input chords/sequences (no window needed).
add_executable(memory_tests MemoryTests.cpp)
add_executable(input_pattern_tests InputPatternTests.cpp)
foreach(test memory_tests input_pattern_tests)
    target_link_libraries(${test} PRIVATE game_engine)
    add_test(NAME ${test} COMMAND ${test})
    if(WIN32)
        set_tests_properties(${test} PROPERTIES ENVIRONMENT "PATH=${MINGW_RUNTIME_DIRECTORY}")
    endif()
endforeach()

# Space Invaders rules (Milestone 5, Section 3). No window needed.
if(TARGET chandhra_invaders_rules)
    add_executable(invaders_tests InvadersTests.cpp)
    target_link_libraries(invaders_tests PRIVATE chandhra_invaders_rules)
    add_test(NAME invaders_tests COMMAND invaders_tests)
    if(WIN32)
        set_tests_properties(invaders_tests PROPERTIES ENVIRONMENT "PATH=${MINGW_RUNTIME_DIRECTORY}")
    endif()
endif()

# Brick Breaker rules (Milestone 5, Section 4). No window needed.
if(TARGET chandhra_breaker_rules)
    add_executable(breaker_tests BreakerTests.cpp)
    target_link_libraries(breaker_tests PRIVATE chandhra_breaker_rules)
    add_test(NAME breaker_tests COMMAND breaker_tests)
    if(WIN32)
        set_tests_properties(breaker_tests PROPERTIES ENVIRONMENT "PATH=${MINGW_RUNTIME_DIRECTORY}")
    endif()
endif()
