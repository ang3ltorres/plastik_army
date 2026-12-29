# Derive the download groups from the same reviewed files staged on Linux.
# Only menu art, fonts and the small relief previews are needed on startup.
foreach(path IN LISTS staged_assets)
    file(RELATIVE_PATH name "${runtime_assets}" "${path}")
    if(name MATCHES "^(menu|fonts)/|[.]png$")
        list(APPEND web_menu "${name}")
    elseif(name MATCHES "^models/")
        list(APPEND web_models "${name}")
    elseif(name MATCHES "^(sound|music)/")
        list(APPEND web_audio "${name}")
    endif()
endforeach()

set(web_loader "${CMAKE_CURRENT_BINARY_DIR}/loader.js")
configure_file(web/loader.js.in "${web_loader}" @ONLY)
configure_file(web/index.html "${game_runtime_dir}/index.html" COPYONLY)
set_property(TARGET plastik_army APPEND PROPERTY LINK_DEPENDS "${web_loader}")
# Give the full game room for the first Jolt world and decoded models.
# Small simplegl programs can start with Emscripten's default memory size.
target_link_options(plastik_army PRIVATE
    -sINITIAL_MEMORY=134217728 -sENVIRONMENT=web -sFORCE_FILESYSTEM=1 -lidbfs.js
    --pre-js "${web_loader}")
