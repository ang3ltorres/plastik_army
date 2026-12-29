cmake_minimum_required(VERSION 3.24)
project(plastik_army VERSION 0.1.0 LANGUAGES C CXX)

include(cmake/Dependencies.cmake)

function(plastik_army_configure target)
    target_compile_features(${target} PRIVATE cxx_std_20)
    set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF)
    target_compile_options(${target} PRIVATE
        # A multiply followed by an add must round the same way on ARM and x86.
        -ffp-contract=off -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow
        $<$<CONFIG:Release>:-Os>
    )
    target_link_options(${target} PRIVATE $<$<CONFIG:Release>:LINKER:--gc-sections>)
endfunction()

if(ANDROID)
    # SDLActivity loads libmain.so and calls SDL_main on its game thread.
    add_library(plastik_army SHARED)
    set_target_properties(plastik_army PROPERTIES OUTPUT_NAME main)
else()
    add_executable(plastik_army)
endif()
set(mission_sources
    src/mission/boarding.cpp
    src/mission/decisions.cpp
    src/mission/defenses.cpp
    src/mission/factories.cpp
    src/mission/movement.cpp
    src/mission/possession.cpp
    src/mission/roster.cpp
    src/mission/setup.cpp
    src/mission/tick.cpp
)
set(input_sources
    src/input/actions.cpp
    src/input/debug.cpp
    src/input/events.cpp
    src/input/keys.cpp
    src/input/picking.cpp
    src/input/pointer.cpp
    src/input/selection.cpp
    src/input/select_pointer.cpp
    src/input/targets.cpp
    src/input/touch.cpp
    src/input/touch_buttons.cpp
    src/input/touch_menu.cpp
    src/input/tray.cpp
)
set(hud_sources
    src/hud/construction.cpp
    src/hud/direct.cpp
    src/hud/frame.cpp
    src/hud/hints.cpp
    src/hud/orders.cpp
    src/hud/overlays.cpp
    src/hud/production.cpp
    src/hud/structures.cpp
    src/hud/tray.cpp
)
target_sources(plastik_army PRIVATE
    src/main.cpp
    src/game.cpp
    ${input_sources}
    src/checkpoint.cpp
    src/save/journal.cpp
    src/save/browser.cpp
    src/save/snapshot.cpp
    src/save/actors.cpp
    src/save/structures.cpp
    src/save/battle.cpp
    src/menu/briefing.cpp
    src/menu/events.cpp
    src/menu/pause.cpp
    src/menu/session.cpp
    src/menu/setup.cpp
    src/menu/view.cpp
    src/boot_camp.cpp
    src/hud_font.cpp
    src/hud_skin.cpp
    src/sfx.cpp
    src/crew.cpp
    src/driving.cpp
    src/traffic.cpp
    src/world.cpp
    src/vision.cpp
    src/ai.cpp
    src/navigation.cpp
    src/map.cpp
    src/marker.cpp
    src/machinery.cpp
    src/remains.cpp
    src/deployment.cpp
    src/yard.cpp
    src/resources.cpp
    ${mission_sources}
    src/field_kits.cpp
    src/kit_view.cpp
    src/melee.cpp
    src/commander.cpp
    src/response.cpp
    src/squads.cpp
    src/recruitment.cpp
    src/base_planner.cpp
    src/fortifications.cpp
    src/depot_planner.cpp
    src/outposts.cpp
    src/garrison.cpp
    src/perimeter.cpp
    src/economy.cpp
    src/buildings.cpp
    src/walls.cpp
    src/wire.cpp
    src/doors.cpp
    src/door_model.cpp
    src/passage.cpp
    src/camera.cpp
    src/grid.cpp
    src/mission_step.cpp
    src/control_groups.cpp
    src/field_orders.cpp
    src/orders.cpp
    src/formation.cpp
    src/production.cpp
    src/radio.cpp
    src/radio_view.cpp
    ${hud_sources}
    src/alerts.cpp
    src/debrief.cpp
    src/minimap.cpp
    src/armymen.cpp
    src/first_person.cpp
    src/vehicle.cpp
    src/weapon.cpp
    src/effects.cpp
    src/industry.cpp
    src/mines.cpp
    src/support.cpp
    src/multiplayer.cpp
)
target_link_libraries(plastik_army PRIVATE simplegl::three_d simplegl::audio simplegl::text simplegl::network simplegl::compression)
plastik_army_configure(plastik_army)

if(EMSCRIPTEN)
    target_sources(plastik_army PRIVATE src/platform/browser.cpp)
    set_target_properties(plastik_army PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/web")
else()
    target_sources(plastik_army PRIVATE src/platform/lan.cpp)
    if(ANDROID)
        target_sources(plastik_army PRIVATE src/platform/android.cpp)
    else()
        target_sources(plastik_army PRIVATE src/platform/linux.cpp)
    endif()
endif()
if(NOT ANDROID)
    target_sources(plastik_army PRIVATE src/platform/standard.cpp)
endif()

# Spend code size only on frequently sampled simulation and rendering loops.
set_property(SOURCE
    src/ai.cpp ${mission_sources} src/navigation.cpp src/driving.cpp src/traffic.cpp src/weapon.cpp
    src/armymen.cpp src/vehicle.cpp src/world.cpp src/walls.cpp
    src/camera.cpp src/mission_step.cpp ${input_sources} src/control_groups.cpp src/formation.cpp ${hud_sources}
    APPEND PROPERTY COMPILE_OPTIONS $<$<CONFIG:Release>:-O2> $<$<CONFIG:Debug>:-Og>)
# Vectorize the two short image filters used to soften fog boundaries.
set_property(SOURCE src/vision.cpp APPEND PROPERTY COMPILE_OPTIONS
    $<$<CONFIG:Release>:-O3> $<$<CONFIG:Debug>:-Og>)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
# The menu and terrain baker share one list of maps and starting pads.
set(catalog "${CMAKE_CURRENT_SOURCE_DIR}/tools/battlefields.py")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${catalog}")
add_custom_command(
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/battlefields.hpp"
    COMMAND Python3::Interpreter "${catalog}" "${CMAKE_CURRENT_BINARY_DIR}/battlefields.hpp"
    DEPENDS "${catalog}"
    COMMENT "Preparing battlefield catalog"
    VERBATIM
)
target_sources(plastik_army PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/battlefields.hpp")
target_include_directories(plastik_army PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

if(ANDROID)
    # Both ABIs share the asset tree from the outer build.
    set_target_properties(plastik_army SDL3-shared PROPERTIES
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/lib")
    get_target_property(sdl_dir SDL3::SDL3-shared SOURCE_DIR)
    file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/sdl-java.txt" CONTENT
        "${sdl_dir}/android-project/app/src/main/java")
    return()
endif()

# Stage the bundled assets by default. A source-only export can still
# compile the game and run --help.
set(PLASTIK_ASSET_DIR "${CMAKE_CURRENT_SOURCE_DIR}/assets" CACHE PATH
    "Directory containing the runtime models, maps, fonts and audio")
if(NOT IS_DIRECTORY "${PLASTIK_ASSET_DIR}")
    if(EMSCRIPTEN OR NOT PLASTIK_ASSET_DIR STREQUAL "${CMAKE_CURRENT_SOURCE_DIR}/assets")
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

# Only reviewed runtime files belong in the build. Extraction is an offline step.
execute_process(
    COMMAND "${Python3_EXECUTABLE}" "${catalog}" --list
    OUTPUT_VARIABLE multiplayer_maps OUTPUT_STRIP_TRAILING_WHITESPACE
    COMMAND_ERROR_IS_FATAL ANY
)
set(map_assets maps/range.txt)
foreach(field IN LISTS multiplayer_maps)
    list(APPEND map_assets "maps/${field}.glb" "maps/${field}.txt")
endforeach()
set(models
    watergun.glb megarobo.glb walkietalkie.glb dogbowl.glb battery.glb
    watch.glb watchdigital.glb gnome.glb lamp.glb
    9volt.glb 9volt_standing.glb blocko_building1.glb bonetrain.glb captdan_lie.glb captdan_sit.glb
    chewtoy.glb controller.glb crates_group.glb dogbone.glb drum_group.glb flashlight.glb
    jerrycans_group.glb measuringcups.glb peacepeachy.glb remotecontrol.glb sandbucket_down.glb
    sandbucket_side.glb sandshovelshort.glb solderingiron.glb zorglie.glb zorgside.glb zorgsit.glb
    unit_radio.glb unit_paratroop.glb parachute.glb air_support.glb
    unit_grunt.glb unit_grenadier.glb unit_minesweeper.glb unit_bazooka.glb
    unit_machinegunner.glb unit_sniper.glb unit_mortar.glb unit_sarge.glb unit_scorch.glb
    tank.glb bulldozer.glb dumptruck.glb medic.glb huey.glb plane.glb jeep.glb
    halftrack.glb dumdum.glb
    clinic.glb ammo_tent.glb wall.glb door.glb hq.glb hq2.glb hq3.glb turret.glb pillbox.glb
    guard_tower.glb radar.glb generator.glb barracks.glb garage.glb airfield.glb upgrades.glb
    wirepost.glb wire.glb
    marker.glb ordnance.glb mine.glb gluemine.glb tackmine.glb salvage.glb)
list(TRANSFORM models PREPEND "models/")
set(game_assets ${models}
    menu/if_background1.tga menu/if_interface_shell.tga menu/if_interfacealpha_shell.tga
    menu/if_interfacealpha_game.tga menu/if_game_portraits.tga
    menu/if_cursors.tga
    ${map_assets}
    fonts/army_rust.ttf fonts/BarlowCondensed-SemiBold.ttf fonts/Barlow-OFL.txt
    music/attack.flac sound/sfx_gunshot.wav sound/sfx_019.wav)
foreach(sound melee_swing melee_thud melee_clack melee_knock
    largebuilding_death smallbuilding_death dumdum_explosion
    dumptruck_collect unload_plastic barracks_finish tank_death mine-construct mine_spotted
    tank_fire bazooka_fire mortar_fire mortar_exp chopper_fire machinegun_fire sarge_fire sniper_fire flame_fire
    grunt_move-0 grunt_move-1 grunt_attack-0 grunt_attack-1 sarge_move-0 sarge_attack-1 scorch_move-0 scorch_attack-0
    dumptruck_move-1 bulldozer_move-0 tank_move-1
    bulldozer_attacked-0 dumptruck_attacked-0 baseunderattack)
    list(APPEND game_assets "sound/rts_${sound}.wav")
endforeach()
foreach(variant 01 02 03)
    list(APPEND game_assets "sound/sfx_bullet_impact_${variant}.wav" "sound/sfx_armymen_hurt_${variant}.wav")
endforeach()
# The original test field is generated independently of the other maps.
set(runtime_assets "${game_runtime_dir}/assets")
set(range_asset "${runtime_assets}/maps/range.glb")
add_custom_command(
    OUTPUT "${range_asset}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${runtime_assets}/maps"
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/range.py" "${range_asset}"
    DEPENDS tools/range.py
    COMMENT "Building Test Range"
    VERBATIM
)
set(model_dir "${runtime_assets}/models")
set(toys brick robot racer die tokens handheld)
list(TRANSFORM toys PREPEND "${model_dir}/")
list(TRANSFORM toys APPEND ".glb")
add_custom_command(
    OUTPUT ${toys}
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/toys.py" "${model_dir}"
    DEPENDS tools/toys.py tools/range.py
    COMMENT "Building collectible toys"
    VERBATIM
)
set(staged_assets "${range_asset}" ${toys})
foreach(asset IN LISTS game_assets)
    set(source "${PLASTIK_ASSET_DIR}/${asset}")
    if(asset STREQUAL "maps/range.txt" AND NOT EXISTS "${source}")
        set(source "${CMAKE_CURRENT_SOURCE_DIR}/data/range.txt")
    endif()
    if(NOT EXISTS "${source}")
        message(FATAL_ERROR "Missing runtime asset ${source}. See docs/TESTING.md.")
    endif()
    set(destination "${runtime_assets}/${asset}")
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
# Tiny relief maps keep the briefing independent of world loading.
foreach(field range ${multiplayer_maps})
    set(scene "${runtime_assets}/maps/${field}.glb")
    set(preview "${runtime_assets}/maps/${field}.png")
    add_custom_command(
        OUTPUT "${preview}"
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/preview.py" "${scene}" "${preview}"
        DEPENDS tools/preview.py "${catalog}" "${scene}"
        COMMENT "Drawing ${field} briefing map"
        VERBATIM
    )
    list(APPEND staged_assets "${preview}")
endforeach()
add_custom_target(plastik_army_assets DEPENDS ${staged_assets})
add_dependencies(plastik_army plastik_army_assets)

if(EMSCRIPTEN)
    include(cmake/Web.cmake)
else()
    simplegl_add_wasm_target("-DSIMPLEGL_SOURCE_DIR=${SIMPLEGL_SOURCE_DIR}"
                            "-DPLASTIK_ASSET_DIR=${PLASTIK_ASSET_DIR}")
    include(cmake/Android.cmake)
endif()
