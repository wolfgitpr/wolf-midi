# Builds and runs a small consumer against an installed wolf-midi package.
cmake_minimum_required(VERSION 3.17)
project(wolf-midi-package-consumer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(wolf-midi CONFIG REQUIRED)

add_executable(wolf-midi-package-consumer main.cpp)
target_link_libraries(wolf-midi-package-consumer PRIVATE wolf-midi::wolf-midi)

get_target_property(WOLF_MIDI_PACKAGE_TYPE wolf-midi::wolf-midi TYPE)
if (WIN32 AND WOLF_MIDI_PACKAGE_TYPE STREQUAL "SHARED_LIBRARY")
    # The installed DLL lives in bin/ while the consumer executable is built in its own tree.
    add_custom_command(TARGET wolf-midi-package-consumer POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    $<TARGET_FILE:wolf-midi::wolf-midi>
                    $<TARGET_FILE_DIR:wolf-midi-package-consumer>
    )
endif ()

enable_testing()
add_test(NAME wolf-midi-package-consumer COMMAND wolf-midi-package-consumer)
