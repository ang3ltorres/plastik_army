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
set(SIMPLEGL_BUILD_COMPRESSION ON)
set(SIMPLEGL_OPTIMIZE_SIZE ON)

add_subdirectory("${SIMPLEGL_SOURCE_DIR}" "${PROJECT_BINARY_DIR}/simplegl" EXCLUDE_FROM_ALL)

# Jolt's character sweeps depend on inlining. Keep its checks and symbols
# in Debug while the game retains source-level debugging.
target_compile_options(Jolt PRIVATE $<$<CONFIG:Debug>:-O2>)

# Terrain sweeps dominate the cost of four full squads. Enable inlining in
# those Jolt files, without paying for code alignment or a larger solver.
get_target_property(collision_sources Jolt SOURCES)
list(FILTER collision_sources INCLUDE REGEX
    "/(CharacterVirtual|QuadTree|CastConvexVsTriangles|CollideConvexVsTriangles|MeshShape|RotatedTranslatedShape|TransformedShape)[.]cpp$")
# GCC cannot reuse Jolt's size-optimized precompiled header at -O2.
set_property(SOURCE ${collision_sources} TARGET_DIRECTORY Jolt PROPERTY SKIP_PRECOMPILE_HEADERS ON)
set_property(SOURCE ${collision_sources} TARGET_DIRECTORY Jolt APPEND PROPERTY COMPILE_OPTIONS
    "$<$<CONFIG:Release>:-O2>"
    "$<$<AND:$<CONFIG:Release>,$<CXX_COMPILER_ID:GNU>>:-fno-align-functions;-fno-align-loops;-fno-align-jumps;-fno-align-labels>")

# The matrix, pose and collision loops benefit from GCC's inlining and
# vectorization. Keep the larger third-party archives on the size profile.
foreach(runtime IN ITEMS simplegl simplegl_3d)
    target_compile_options(${runtime} PRIVATE
        $<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CONFIG:Release>>:-O2>
        $<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CONFIG:Debug>>:-Og>)
endforeach()
