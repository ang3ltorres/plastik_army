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
    src/menu.cpp
    src/hud_font.cpp
    src/sfx.cpp
    src/crew.cpp
    src/driving.cpp
    src/world.cpp
    src/ai.cpp
    src/map.cpp
    src/machinery.cpp
    src/remains.cpp
    src/deployment.cpp
    src/yard.cpp
    src/resources.cpp
    src/mission.cpp
    src/commander.cpp
    src/response.cpp
    src/squads.cpp
    src/recruitment.cpp
    src/base_planner.cpp
    src/fortifications.cpp
    src/depot_planner.cpp
    src/outposts.cpp
    src/perimeter.cpp
    src/economy.cpp
    src/buildings.cpp
    src/walls.cpp
    src/doors.cpp
    src/door_model.cpp
    src/passage.cpp
    src/camera.cpp
    src/grid.cpp
    src/command.cpp
    src/orders.cpp
    src/production.cpp
    src/panel.cpp
    src/minimap.cpp
    src/armymen.cpp
    src/first_person.cpp
    src/vehicle.cpp
    src/weapon.cpp
    src/effects.cpp
    src/mines.cpp
    src/support.cpp
    src/multiplayer.cpp
)
target_link_libraries(plastik_army PRIVATE simplegl::three_d simplegl::audio simplegl::text simplegl::network)
plastik_army_configure(plastik_army)

# Spend code size only on frequently sampled simulation and rendering loops.
set_property(SOURCE
    src/ai.cpp src/mission.cpp src/weapon.cpp
    src/armymen.cpp src/vehicle.cpp src/world.cpp src/walls.cpp
    src/camera.cpp src/command.cpp src/panel.cpp
    APPEND PROPERTY COMPILE_OPTIONS $<$<CONFIG:Release>:-O2> $<$<CONFIG:Debug>:-Og>)

# A clean source checkout can compile the game without copying private
# media. Keep asset staging enabled by default for a local playable build.
set(PLASTIK_ASSET_DIR "${CMAKE_CURRENT_SOURCE_DIR}/assets" CACHE PATH
    "Directory containing the private runtime models, fonts and sounds")
if(NOT IS_DIRECTORY "${PLASTIK_ASSET_DIR}")
    if(NOT PLASTIK_ASSET_DIR STREQUAL "${CMAKE_CURRENT_SOURCE_DIR}/assets")
        message(FATAL_ERROR "Missing PLASTIK_ASSET_DIR: ${PLASTIK_ASSET_DIR}")
    endif()
    message(STATUS "Source-only build. Configure with PLASTIK_ASSET_DIR to stage playable content.")
    return()
endif()

get_target_property(game_runtime_dir plastik_army RUNTIME_OUTPUT_DIRECTORY)
if(NOT game_runtime_dir)
    set(game_runtime_dir "${CMAKE_CURRENT_BINARY_DIR}")
endif()
get_property(multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(multi_config AND NOT game_runtime_dir MATCHES "[$]<")
    string(APPEND game_runtime_dir "/$<CONFIG>")
endif()
# Match any per-configuration executable directory override as well.
foreach(config IN LISTS CMAKE_CONFIGURATION_TYPES CMAKE_BUILD_TYPE)
    string(TOUPPER "${config}" config_upper)
    get_target_property(config_dir plastik_army "RUNTIME_OUTPUT_DIRECTORY_${config_upper}")
    if(config_dir)
        set(game_runtime_dir "$<IF:$<CONFIG:${config}>,${config_dir},${game_runtime_dir}>")
    endif()
endforeach()

set(game_assets hill.glb hose.glb
    resources/hill.txt resources/hose.txt
    resources/watergun.glb resources/megarobo.glb resources/walkietalkie.glb
    resources/dogbowl.glb resources/battery.glb resources/watch.glb
    resources/watchdigital.glb resources/gnome.glb resources/lamp.glb
    attack.flac sfx_gunshot.wav sfx_019.wav army_rust.ttf comic.ttf tank.glb
    unit_grunt.glb unit_grenadier.glb unit_minesweeper.glb unit_bazooka.glb
    unit_machinegunner.glb unit_sniper.glb unit_mortar.glb unit_sarge.glb unit_scorch.glb
    clinic.glb ammo_tent.glb
    ordnance.glb mine.glb salvage.glb wall.glb hq.glb turret.glb pillbox.glb guard_tower.glb generator.glb bulldozer.glb dumptruck.glb medic.glb barracks.glb garage.glb airfield.glb huey.glb plane.glb jeep.glb
    halftrack.glb dumdum.glb upgrades.glb)
foreach(sound largebuilding_death smallbuilding_death dumdum_explosion
    dumptruck_collect unload_plastic barracks_finish tank_death mine-construct mine_spotted
    tank_fire bazooka_fire mortar_fire mortar_exp chopper_fire machinegun_fire sarge_fire sniper_fire flame_fire
    grunt_move-0 grunt_move-1 grunt_attack-0 grunt_attack-1 sarge_move-0 sarge_attack-1 scorch_move-0 scorch_attack-0
    dumptruck_move-1 bulldozer_move-0 tank_move-1
    bulldozer_attacked-0 dumptruck_attacked-0 baseunderattack)
    list(APPEND game_assets "rts_${sound}.wav")
endforeach()
foreach(variant 01 02 03)
    list(APPEND game_assets "sfx_bullet_impact_${variant}.wav" "sfx_armymen_hurt_${variant}.wav")
endforeach()
# The original test field has no dependency on the private map conversions.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(range_asset "${game_runtime_dir}/assets/range.glb")
add_custom_command(
    OUTPUT "${range_asset}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${game_runtime_dir}/assets"
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/range.py" "${range_asset}"
    DEPENDS tools/range.py
    COMMENT "Building Test Range"
    VERBATIM
)
set(resource_dir "${game_runtime_dir}/assets/resources")
set(toys brick robot racer die tokens handheld)
list(TRANSFORM toys PREPEND "${resource_dir}/")
list(TRANSFORM toys APPEND ".glb")
add_custom_command(
    OUTPUT ${toys}
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/toys.py" "${resource_dir}"
    DEPENDS tools/toys.py tools/range.py
    COMMENT "Building collectible toys"
    VERBATIM
)
add_custom_command(
    OUTPUT "${resource_dir}/range.txt"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${resource_dir}"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/data/range.txt" "${resource_dir}/range.txt"
    DEPENDS data/range.txt
    VERBATIM
)
set(staged_assets "${range_asset}" ${toys} "${resource_dir}/range.txt")
# Prefer the editable GLB. The offline converter can also build it from
# the local crate texture using the same tooling as the other RTS assets.
if(EXISTS "${PLASTIK_ASSET_DIR}/door.glb")
    list(APPEND game_assets door.glb)
else()
    set(extracted "${PLASTIK_ASSET_DIR}/ripp/army_men_rts/extracted")
    set(door_asset "${game_runtime_dir}/assets/door.glb")
    add_custom_command(
        OUTPUT "${door_asset}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${game_runtime_dir}/assets"
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/door.py" "${door_asset}" "${extracted}"
        DEPENDS tools/door.py tools/rts_assets.py "${extracted}/base.x/objects/army/art/props/army_crate.tga"
        VERBATIM
    )
    list(APPEND staged_assets "${door_asset}")
endif()
foreach(asset IN LISTS game_assets)
    set(source "${PLASTIK_ASSET_DIR}/${asset}")
    if(NOT EXISTS "${source}")
        message(FATAL_ERROR "Missing private asset ${source}. See docs/TESTING.md.")
    endif()
    set(destination "${game_runtime_dir}/assets/${asset}")
    get_filename_component(destination_dir "${destination}" DIRECTORY)
    add_custom_command(
        OUTPUT "${destination}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${destination_dir}"
        COMMAND ${CMAKE_COMMAND} -E copy "${source}" "${destination}"
        DEPENDS "${source}"
        COMMENT "Staging ${asset}"
        VERBATIM
    )
    list(APPEND staged_assets "${destination}")
endforeach()
add_custom_target(plastik_army_assets DEPENDS ${staged_assets})
add_dependencies(plastik_army plastik_army_assets)
