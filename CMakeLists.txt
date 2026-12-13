cmake_minimum_required(VERSION 3.24)
project(plastik_army VERSION 0.1.0 LANGUAGES C CXX)

include(cmake/Dependencies.cmake)

add_executable(plastik_army src/main.cpp)
target_link_libraries(plastik_army PRIVATE simplegl::simplegl)
target_compile_features(plastik_army PRIVATE cxx_std_20)
set_target_properties(plastik_army PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(plastik_army PRIVATE
    -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow
    $<$<CONFIG:Release>:-Os>
)
