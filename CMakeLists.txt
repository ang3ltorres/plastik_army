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

add_executable(plastik_army
    src/main.cpp
    src/game.cpp
    src/world.cpp
    src/map.cpp
    src/armymen.cpp
    src/object.cpp
    src/vehicle.cpp
    src/weapon.cpp
)
target_link_libraries(plastik_army PRIVATE simplegl::three_d simplegl::audio simplegl::text)
plastik_army_configure(plastik_army)

set(game_assets
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/map_002.glb"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/attack.mp3"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/comic.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/petrol_barrel.glb"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/tank.glb"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/rifle.glb"
)
add_custom_target(plastik_army_assets
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:plastik_army>/assets"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${game_assets}
        "$<TARGET_FILE_DIR:plastik_army>/assets"
    DEPENDS ${game_assets}
    VERBATIM
)
add_dependencies(plastik_army plastik_army_assets)
