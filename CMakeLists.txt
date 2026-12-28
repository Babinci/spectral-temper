cmake_minimum_required(VERSION 3.22)
if(POLICY CMP0091)
  cmake_policy(SET CMP0091 NEW)
endif()
# Link the MSVC C/C++ runtime statically (/MT in Release, /MTd in Debug) across
# the plug-in binaries, engine DLL, and fetched subprojects so Windows builds run
# on a clean OS without a separate Visual C++ Redistributable install.
set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
project(SpectralTemper VERSION 1.6.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
include(FetchContent)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
FetchContent_Declare(juce GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 7.0.12 GIT_SHALLOW TRUE
  PATCH_COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/packaging/mac-sdk.py")
FetchContent_Declare(clapext GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git GIT_TAG cacbc07d54a86f35c2c4430ab37cdb57b6b746da)
FetchContent_Declare(ysfx GIT_REPOSITORY https://github.com/jpcima/ysfx.git GIT_TAG 8077347ccf4115567aed81400281dca57acbb0cc GIT_SUBMODULES thirdparty/dr_libs GIT_SUBMODULES_RECURSE FALSE)
set(YSFX_PLUGIN OFF CACHE BOOL "")
set(YSFX_SKIP_CHECKSUM ON CACHE BOOL "")
if(APPLE OR WIN32)
  set(YSFX_PORTABLE ON CACHE BOOL "")
endif()
# Double-precision SIMD FFT for the native kernels (BSD-style licence, see CREDITS.md).
FetchContent_Declare(pffft GIT_REPOSITORY https://github.com/marton78/pffft.git GIT_TAG 4d219e1fa29609b74b6026aa41b902b91d67db1c)
set(PFFFT_USE_TYPE_FLOAT OFF CACHE BOOL "")
set(PFFFT_BUILD_TESTS OFF CACHE BOOL "")
set(PFFFT_BUILD_BENCHMARKS OFF CACHE BOOL "")
set(PFFFT_BUILD_EXAMPLES OFF CACHE BOOL "")
set(INSTALL_PFFFT OFF CACHE BOOL "")
FetchContent_MakeAvailable(juce clapext ysfx pffft)
# Keep local checkout paths out of FFT diagnostics in distributed binaries.
if(MSVC)
  target_compile_options(PFFFT PRIVATE "/pathmap:${pffft_SOURCE_DIR}=pffft")
elseif(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(PFFFT PRIVATE "-ffile-prefix-map=${pffft_SOURCE_DIR}=pffft")
endif()
file(STRINGS version.txt SFS_VERSION LIMIT_COUNT 1)
# Builds from main carry +main.<commit count> so the updater can order them.
set(SFS_VERSION_SUFFIX "" CACHE STRING "Build metadata for rolling main builds, e.g. +main.123")
if(SFS_VERSION_SUFFIX AND NOT SFS_VERSION_SUFFIX MATCHES "^\\+main\\.[0-9]+$")
  message(FATAL_ERROR "SFS_VERSION_SUFFIX must look like +main.123")
endif()
string(APPEND SFS_VERSION "${SFS_VERSION_SUFFIX}")
string(REPLACE "+" "_" SFS_ENGINE_SAFE_VER "${SFS_VERSION}")
string(REGEX REPLACE "[^A-Za-z0-9]" "_" SFS_VERSION_IDENT "${SFS_VERSION}")
set(effect "${CMAKE_CURRENT_SOURCE_DIR}/Effects/Spectral Flex Shaper.jsfx")
# A test build with its own name, IDs and settings folder, so it can stand beside the released plug-in. It never updates itself.
set(SFS_TEST_EDITION "" CACHE STRING "Word added to the name of a test build, e.g. Lift. Empty for a release")
set(product "Spectral Temper")
set(plugin_code Sfsh)
set(plugin_id com.babinci.spectralflexshaper)
if(SFS_TEST_EDITION)
  string(APPEND product " ${SFS_TEST_EDITION}")
  string(TOLOWER "${SFS_TEST_EDITION}" edition)
  string(SUBSTRING "${SFS_TEST_EDITION}" 0 1 initial)
  set(plugin_code "Sf${initial}t")
  set(plugin_id "com.babinci.spectraltemper.test.${edition}")
  set(released_effect "${effect}")
  set(effect "${CMAKE_BINARY_DIR}/${product}.jsfx")
  execute_process(COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/packaging/test_edition.py"
    "${released_effect}" "${SFS_TEST_EDITION}" "${effect}" COMMAND_ERROR_IS_FATAL ANY)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${released_effect}" packaging/test_edition.py)
endif()
file(GLOB_RECURSE shell_sources CONFIGURE_DEPENDS src/*)
list(FILTER shell_sources EXCLUDE REGEX "__pycache__")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${effect}" ${shell_sources}
  "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/IBMPlexSans-Regular.ttf"
  "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/IBMPlexSans-Bold.ttf"
  CMakeLists.txt version.txt)
execute_process(COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/src/embed.py" "${ysfx_SOURCE_DIR}" "${effect}"
  "${CMAKE_BINARY_DIR}" "${SFS_VERSION}" COMMAND_ERROR_IS_FATAL ANY)
target_sources(ysfx-private PRIVATE src/native/sfs_native.cpp src/native/ft_engine.h)
target_include_directories(ysfx-private PRIVATE src/native)
target_link_libraries(ysfx-private PRIVATE PFFFT)

# Allow Linux engine shared libraries to unload completely via dlclose (no STB_GNU_UNIQUE pinning).
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  foreach(t IN ITEMS ysfx ysfx-private PFFFT lice wdl-base eel2)
    if(TARGET ${t})
      target_compile_options(${t} PRIVATE "-fno-gnu-unique")
    endif()
  endforeach()
endif()
# Give each versioned macOS engine library unique Objective-C class names in WDL SWELL.
if(APPLE AND TARGET lice)
  target_compile_definitions(lice PRIVATE "SWELL_APP_PREFIX=SfsEng_${SFS_VERSION_IDENT}")
endif()

# Versioned hot-swappable DSP + UI engine shared library (engine-<version>.so/.dll/.dylib).
if(WIN32)
  configure_file("${CMAKE_CURRENT_SOURCE_DIR}/packaging/engine-version.rc.in"
    "${CMAKE_BINARY_DIR}/engine-version.rc" @ONLY)
  add_library(SfsEngine SHARED src/EngineLib.cpp "${CMAKE_BINARY_DIR}/engine-version.rc")
else()
  add_library(SfsEngine SHARED src/EngineLib.cpp)
endif()
target_compile_definitions(SfsEngine PRIVATE SFS_VERSION="${SFS_VERSION}")
target_link_libraries(SfsEngine PRIVATE ysfx::ysfx)
set_target_properties(SfsEngine PROPERTIES
  PREFIX ""
  OUTPUT_NAME "engine-${SFS_ENGINE_SAFE_VER}"
  C_VISIBILITY_PRESET hidden
  CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN ON
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/engine-out"
  RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/engine-out"
  RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/engine-out"
  LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/engine-out"
  LIBRARY_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/engine-out"
  LIBRARY_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/engine-out")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(SfsEngine PRIVATE "-fno-gnu-unique")
  endif()
  target_link_options(SfsEngine PRIVATE "-Wl,--exclude-libs,ALL")
elseif(APPLE)
  set_target_properties(SfsEngine PROPERTIES INSTALL_NAME_DIR "@loader_path")
  add_custom_command(TARGET SfsEngine POST_BUILD
    COMMAND codesign --force --sign - "$<TARGET_FILE:SfsEngine>"
    COMMENT "Ad-hoc sign bundled engine dylib")
endif()

# Compress the built engine library into a C++ fallback blob for single-file CLAP and headless tests.
set(SFS_BUNDLED_ENGINE_CPP "${CMAKE_BINARY_DIR}/sfs_bundled_engine.cpp")
add_custom_command(
  OUTPUT "${SFS_BUNDLED_ENGINE_CPP}"
  COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/src/pack_engine.py"
    "$<TARGET_FILE:SfsEngine>" "${SFS_BUNDLED_ENGINE_CPP}"
  DEPENDS SfsEngine "${CMAKE_CURRENT_SOURCE_DIR}/src/pack_engine.py"
  COMMENT "Pack bundled engine library")

# Thin, stable host-facing shim (VST3 + CLAP). Never links ysfx directly.
juce_add_plugin(Shaper COMPANY_NAME Babinci PLUGIN_MANUFACTURER_CODE Bbnc PLUGIN_CODE ${plugin_code}
  BUNDLE_ID ${plugin_id} FORMATS VST3 PRODUCT_NAME "${product}"
  VST3_CATEGORIES Fx Dynamics)
target_sources(Shaper PRIVATE src/Plugin.cpp "${SFS_BUNDLED_ENGINE_CPP}")
target_include_directories(Shaper PRIVATE "${CMAKE_BINARY_DIR}")
target_compile_definitions(Shaper PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=1 JUCE_LOAD_CURL_SYMBOLS_LAZILY=1 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0 JUCE_REPORT_APP_USAGE=0 SFS_VERSION="${SFS_VERSION}")
if(SFS_TEST_EDITION)
  target_compile_definitions(Shaper PUBLIC SFS_TEST_EDITION=1 "SFS_PRODUCT=\"${product}\"")
endif()
target_link_libraries(Shaper PRIVATE juce::juce_audio_processors juce::juce_cryptography ${CMAKE_DL_LIBS} PUBLIC juce::juce_recommended_config_flags)
clap_juce_extensions_plugin(TARGET Shaper CLAP_ID "${plugin_id}" CLAP_FEATURES audio-effect compressor stereo)

add_custom_command(TARGET Shaper_VST3 POST_BUILD
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:SfsEngine>" "$<TARGET_FILE_DIR:Shaper_VST3>/"
  COMMENT "Copy bundled engine library into VST3 bundle")
if(APPLE)
  add_custom_command(TARGET Shaper_CLAP POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:SfsEngine>" "$<TARGET_FILE_DIR:Shaper_CLAP>/"
    COMMENT "Copy bundled engine library into macOS CLAP bundle")
endif()

option(SFS_TESTS "Build headless regression tests" OFF)
if(SFS_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
