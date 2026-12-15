cmake_minimum_required(VERSION 3.24)
project(plastik_army VERSION 0.1.0 LANGUAGES C CXX)

include(cmake/Dependencies.cmake)

function(plastik_army_configure target)
    target_compile_features(${target} PRIVATE cxx_std_20)
    set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF)
    target_compile_options(${target} PRIVATE
        -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow
        $<$<CONFIG:Release>:-Os>
    )
    target_link_options(${target} PRIVATE $<$<CONFIG:Release>:LINKER:--gc-sections>)
endfunction()

add_executable(plastik_army src/main.cpp)
target_link_libraries(plastik_army PRIVATE simplegl::three_d simplegl::audio)
plastik_army_configure(plastik_army)

set(map_asset "${CMAKE_CURRENT_SOURCE_DIR}/assets/map_002.glb")
set(game_assets "${map_asset}" "${CMAKE_CURRENT_SOURCE_DIR}/assets/attack.mp3")
add_custom_target(plastik_army_assets
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:plastik_army>/assets"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${game_assets}
        "$<TARGET_FILE_DIR:plastik_army>/assets"
    DEPENDS ${game_assets}
    VERBATIM
)
add_dependencies(plastik_army plastik_army_assets)

include(CTest)
if(BUILD_TESTING)
    add_executable(plastik_army_physics_tests tests/physics_tests.cpp)
    target_link_libraries(plastik_army_physics_tests PRIVATE simplegl::three_d)
    plastik_army_configure(plastik_army_physics_tests)
    add_test(NAME plastik_army.map COMMAND plastik_army_physics_tests "${map_asset}")
    # The previous scene also serves as a fixture for the reusable physics features.
    set(course_fixture "${CMAKE_CURRENT_SOURCE_DIR}/assets/map_001.glb")
    if(EXISTS "${course_fixture}")
        add_test(NAME plastik_army.physics COMMAND plastik_army_physics_tests "${course_fixture}" --training-course)
    endif()
endif()
