add_executable(milestone1_engine_intent_tests
    EngineIntentTests.cpp
)

target_link_libraries(milestone1_engine_intent_tests PRIVATE game_engine)
target_compile_features(milestone1_engine_intent_tests PRIVATE cxx_std_17)

add_test(
    NAME milestone1_engine_intent_tests
    COMMAND milestone1_engine_intent_tests
)
