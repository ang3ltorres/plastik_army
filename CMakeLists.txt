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
    src/sfx.cpp
    src/crew.cpp
    src/world.cpp
    src/ai.cpp
    src/battle.cpp
    src/map.cpp
    src/remains.cpp
    src/table.cpp
    src/mission.cpp
    src/command.cpp
    src/panel.cpp
    src/armymen.cpp
    src/object.cpp
    src/vehicle.cpp
    src/weapon.cpp
    src/multiplayer.cpp
)
target_link_libraries(plastik_army PRIVATE simplegl::three_d simplegl::audio simplegl::text simplegl::network)
plastik_army_configure(plastik_army)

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

set(game_assets map_002.glb attack.flac sfx_gunshot.wav comic.ttf petrol_barrel.glb tank.glb sarge.glb)
foreach(variant 01 02 03)
    list(APPEND game_assets "sfx_bullet_impact_${variant}.wav" "sfx_armymen_hurt_${variant}.wav")
endforeach()
set(staged_assets)
foreach(asset IN LISTS game_assets)
    set(source "${CMAKE_CURRENT_SOURCE_DIR}/assets/${asset}")
    set(destination "${game_runtime_dir}/assets/${asset}")
    add_custom_command(
        OUTPUT "${destination}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${game_runtime_dir}/assets"
        COMMAND ${CMAKE_COMMAND} -E copy "${source}" "${destination}"
        DEPENDS "${source}"
        COMMENT "Staging ${asset}"
        VERBATIM
    )
    list(APPEND staged_assets "${destination}")
endforeach()
add_custom_target(plastik_army_assets DEPENDS ${staged_assets})
add_dependencies(plastik_army plastik_army_assets)

# Private prototype meshes are rebuilt locally from the supplied PS1 extract.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(model_source "${CMAKE_CURRENT_SOURCE_DIR}/assets/ripp/extracted/visuals")
set(model_inputs MV_HUYG MW_MGN0 MW_M160 MW_BAZ0 GRENADE MW_FLM0 MW_MRT0)
list(TRANSFORM model_inputs PREPEND "${model_source}/")
list(TRANSFORM model_inputs APPEND ".MDL")
set(arsenal_models rifle bazooka frag flame mortar m60 huey jeep plane)
list(TRANSFORM arsenal_models PREPEND "${game_runtime_dir}/assets/")
list(TRANSFORM arsenal_models APPEND ".glb")
add_custom_command(
    OUTPUT ${arsenal_models}
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/arsenal.py"
            "${model_source}" "${game_runtime_dir}/assets"
    DEPENDS tools/arsenal.py ${model_inputs}
    COMMENT "Building local vehicle and weapon meshes"
    VERBATIM
)
add_custom_target(arsenal DEPENDS ${arsenal_models})
add_dependencies(plastik_army arsenal)
