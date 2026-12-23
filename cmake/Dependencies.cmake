set(SIMPLEGL_SOURCE_DIR "${PROJECT_SOURCE_DIR}/../simplegl" CACHE PATH
    "Path to the simplegl source tree")

if(NOT EXISTS "${SIMPLEGL_SOURCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "Set SIMPLEGL_SOURCE_DIR to the simplegl source tree")
endif()

# simplegl manages SDL3 and its other dependencies through its own CMake build.
set(SIMPLEGL_BUILD_EXAMPLES OFF)
set(SIMPLEGL_BUILD_TESTS OFF)
set(SIMPLEGL_BUILD_AUDIO ON)
set(SIMPLEGL_BUILD_TEXT ON)
set(SIMPLEGL_BUILD_3D ON)
set(SIMPLEGL_BUILD_PHYSICS ON)
set(SIMPLEGL_BUILD_NETWORK ON)
set(SIMPLEGL_OPTIMIZE_SIZE ON)

add_subdirectory("${SIMPLEGL_SOURCE_DIR}" "${PROJECT_BINARY_DIR}/simplegl" EXCLUDE_FROM_ALL)

# Jolt's character sweeps depend on inlining. Keep its checks and symbols
# in Debug, but leave unoptimized stepping to the game code.
target_compile_options(Jolt PRIVATE $<$<CONFIG:Debug>:-O2>)
