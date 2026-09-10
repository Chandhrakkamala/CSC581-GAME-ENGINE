add_executable(milestone1_engine_intent_tests
    EngineIntentTests.cpp
)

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
