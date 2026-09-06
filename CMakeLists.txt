cmake_minimum_required(VERSION 3.10)
project(FeelingLoopy)

set(CMAKE_CXX_STANDARD 17)

find_package(SDL3 REQUIRED)
find_package(SDL3_image REQUIRED CONFIG)

add_executable(main
    src/main.cpp
    src/Physics.cpp
    src/Input.cpp
    src/Collision.cpp
    src/Scaling.cpp
)

target_link_libraries(main PRIVATE SDL3::SDL3 SDL3_image::SDL3_image)

# Copies the media/ folder next to the built executable every time it's
# rebuilt, so relative asset paths ("media/...") resolve correctly at runtime.
add_custom_command(TARGET main POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
    ${CMAKE_SOURCE_DIR}/media $<TARGET_FILE_DIR:main>/media
)
