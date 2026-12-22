project(wolf-midi-test)

add_executable(${PROJECT_NAME}
        main.cpp
        synthetic_tests.cpp
        corpus_tests.cpp
        test_support.cpp
)

target_link_libraries(${PROJECT_NAME} PRIVATE
        wolf-midi::wolf-midi
)

target_compile_definitions(${PROJECT_NAME} PRIVATE
        WOLF_MIDI_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
)

add_test(NAME wolf-midi COMMAND ${PROJECT_NAME})
