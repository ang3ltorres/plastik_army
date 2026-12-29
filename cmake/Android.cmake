simplegl_add_android_target(android_native "-DSIMPLEGL_SOURCE_DIR=${SIMPLEGL_SOURCE_DIR}")

# The same reviewed file list feeds both the desktop build and the APK.
set(apk_dir "${CMAKE_CURRENT_BINARY_DIR}/android")
set(apk_assets "")
foreach(path IN LISTS staged_assets)
    file(RELATIVE_PATH name "${runtime_assets}" "${path}")
    string(APPEND apk_assets "${name}\n")
endforeach()
file(GENERATE OUTPUT "${apk_dir}/assets.txt" CONTENT "${apk_assets}")

add_custom_target(android
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/package_android.py"
        --sdk "${SIMPLEGL_ANDROID_SDK}" --ndk "${SIMPLEGL_ANDROID_NDK}"
        --build "${apk_dir}" --assets "${runtime_assets}" --abis ${ANDROID_ABIS}
    BYPRODUCTS "${apk_dir}/plastik_army.apk"
    COMMENT "Packaging and verifying the debug-signed Android APK"
    USES_TERMINAL VERBATIM)
add_dependencies(android android_native plastik_army_assets)
