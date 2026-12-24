execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/reference.py"
    "${ysfx_SOURCE_DIR}" WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}" COMMAND_ERROR_IS_FATAL ANY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS reference.py engine.golden.eel)
add_executable(sfs_reference render.cpp "${CMAKE_CURRENT_BINARY_DIR}/golden.cpp")
target_include_directories(sfs_reference PRIVATE $<TARGET_PROPERTY:ysfx-private,INCLUDE_DIRECTORIES>)
target_compile_definitions(sfs_reference PRIVATE BASELINE $<TARGET_PROPERTY:ysfx-private,COMPILE_DEFINITIONS>)
target_link_libraries(sfs_reference PRIVATE ysfx::ysfx)
add_executable(sfs_js render.cpp "${CMAKE_CURRENT_BINARY_DIR}/standalone.cpp")
target_include_directories(sfs_js PRIVATE $<TARGET_PROPERTY:ysfx-private,INCLUDE_DIRECTORIES>)
target_compile_definitions(sfs_js PRIVATE STANDALONE $<TARGET_PROPERTY:ysfx-private,COMPILE_DEFINITIONS>)
add_executable(sfs_embedded render.cpp)
target_link_libraries(sfs_embedded PRIVATE ysfx::ysfx)
target_link_libraries(sfs_js PRIVATE ysfx::ysfx)
add_executable(sfs_native render.cpp)
target_compile_definitions(sfs_native PRIVATE NATIVE $<TARGET_PROPERTY:Shaper,COMPILE_DEFINITIONS>)
target_include_directories(sfs_native PRIVATE $<TARGET_PROPERTY:Shaper,INCLUDE_DIRECTORIES>)
target_link_libraries(sfs_native PRIVATE Shaper ysfx::ysfx)
add_test(NAME reference COMMAND sfs_reference)
set_tests_properties(reference PROPERTIES FIXTURES_SETUP golden)
foreach(engine IN ITEMS js embedded native)
    add_test(NAME ${engine}_audio COMMAND sfs_${engine})
    set_tests_properties(${engine}_audio PROPERTIES FIXTURES_REQUIRED golden)
endforeach()
# The resizable window: three sizes against the JSFX drawn at the same size, limits, size in state.
add_executable(sfs_resize resize.cpp)
target_compile_definitions(sfs_resize PRIVATE $<TARGET_PROPERTY:Shaper,COMPILE_DEFINITIONS>)
target_include_directories(sfs_resize PRIVATE $<TARGET_PROPERTY:Shaper,INCLUDE_DIRECTORIES>)
target_link_libraries(sfs_resize PRIVATE Shaper ysfx::ysfx)
add_test(NAME resize COMMAND sfs_resize "${PROJECT_SOURCE_DIR}/Effects/Spectral Flex Shaper.jsfx")
add_test(NAME help COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/help.py")
# Release gate: the attested tree, and what tools/release and auto-release.yml refuse.
add_test(NAME attest COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/attest_test.py")
# Main moves last: the real tools/release and workflow steps against a pretend GitHub.
add_test(NAME release_flow COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/release_test.py")
add_test(NAME reuse COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/reuse_test.py")
add_test(NAME public_text COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/public_text_test.py")
add_test(NAME win_imports_selftest COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/packaging/check-win-imports.py" --selftest)
add_executable(sfs_hover hover.cpp)
target_link_libraries(sfs_hover PRIVATE ysfx::ysfx)
add_test(NAME hover COMMAND sfs_hover)
add_executable(sfs_redraw redraw.cpp)
target_link_libraries(sfs_redraw PRIVATE ysfx::ysfx)
add_test(NAME redraw COMMAND sfs_redraw)

# Test engine shared libraries for real dlopen/dlclose in-place swap and update tests.
set(SFS_TEST_NEW_VER "99.0.0")
foreach(spec IN ITEMS
    "SfsEngineTestNew;${SFS_TEST_NEW_VER};0;SFS_SHIM_ABI"
    "SfsEngineTestSlow;${SFS_TEST_NEW_VER};64;SFS_SHIM_ABI"
    "SfsEngineTestBadAbi;${SFS_TEST_NEW_VER};0;99")
    list(GET spec 0 tgt)
    list(GET spec 1 ver)
    list(GET spec 2 lat)
    list(GET spec 3 abi)
    add_library(${tgt} SHARED ../src/EngineLib.cpp)
    target_compile_definitions(${tgt} PRIVATE SFS_VERSION="${ver}" SFS_EXTRA_LATENCY=${lat} SFS_TEST_SHIM_ABI=${abi})
    target_link_libraries(${tgt} PRIVATE ysfx::ysfx)
    set_target_properties(${tgt} PROPERTIES
        PREFIX ""
        C_VISIBILITY_PRESET hidden
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
            target_compile_options(${tgt} PRIVATE "-fno-gnu-unique")
        endif()
        target_link_options(${tgt} PRIVATE "-Wl,--exclude-libs,ALL")
    endif()
endforeach()

# Updates: unit checks, then a fake GitHub release served on 127.0.0.1 and a headless host start.
juce_add_console_app(sfs_update PRODUCT_NAME sfs_update)
target_sources(sfs_update PRIVATE update.cpp)
target_include_directories(sfs_update PRIVATE ../src "${CMAKE_BINARY_DIR}")
target_compile_definitions(sfs_update PRIVATE JUCE_USE_CURL=1 JUCE_LOAD_CURL_SYMBOLS_LAZILY=1 JUCE_WEB_BROWSER=0)
target_link_libraries(sfs_update PRIVATE juce::juce_core juce::juce_cryptography ${CMAKE_DL_LIBS} juce::juce_recommended_config_flags)
juce_add_console_app(sfs_host PRODUCT_NAME sfs_host)
target_sources(sfs_host PRIVATE host.cpp)
target_compile_definitions(sfs_host PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(sfs_host PRIVATE juce::juce_audio_processors juce::juce_recommended_config_flags)
add_dependencies(sfs_host Shaper_VST3 Shaper_CLAP)
add_test(NAME update_unit COMMAND sfs_update unit)
# The built CLAP in a host that follows its notices: every filter change arrives, with the delay the host was told.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(sfs_clap_delay clap_delay.cpp)
    target_compile_features(sfs_clap_delay PRIVATE cxx_std_20)
    target_link_libraries(sfs_clap_delay PRIVATE clap ${CMAKE_DL_LIBS})
    add_dependencies(sfs_clap_delay Shaper_CLAP)
    add_test(NAME clap_delay COMMAND sfs_clap_delay "$<TARGET_FILE:Shaper_CLAP>")
endif()
# In-place engine updates: EngineSwap with fake engines, real shared-library EngineStore and EngineHub.
juce_add_console_app(sfs_swap PRODUCT_NAME sfs_swap)
target_sources(sfs_swap PRIVATE swap.cpp)
target_include_directories(sfs_swap PRIVATE ../src)
target_compile_definitions(sfs_swap PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(sfs_swap PRIVATE juce::juce_events juce::juce_cryptography ${CMAKE_DL_LIBS} juce::juce_recommended_config_flags)
add_dependencies(sfs_swap SfsEngine SfsEngineTestNew SfsEngineTestBadAbi)
add_test(NAME engine_swap COMMAND sfs_swap
    "$<TARGET_FILE:SfsEngine>" "$<TARGET_FILE:SfsEngineTestNew>" "$<TARGET_FILE:SfsEngineTestBadAbi>" "${SFS_VERSION}" "${SFS_TEST_NEW_VER}")
# Two running instances of the built VST3 take an installed engine library in place (real time, about 20 s).
juce_add_console_app(sfs_swap_host PRODUCT_NAME sfs_swap_host)
target_sources(sfs_swap_host PRIVATE swap_host.cpp)
target_include_directories(sfs_swap_host PRIVATE ../src)
target_compile_definitions(sfs_swap_host PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(sfs_swap_host PRIVATE juce::juce_audio_processors juce::juce_cryptography ${CMAKE_DL_LIBS} juce::juce_recommended_config_flags)
add_dependencies(sfs_swap_host Shaper_VST3 SfsEngineTestNew SfsEngineTestSlow)
add_test(NAME engine_swap_host COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/swap_host.py"
    "$<TARGET_FILE:sfs_swap_host>" "$<TARGET_FILE_DIR:Shaper>/VST3/Spectral Temper.vst3"
    "$<TARGET_FILE:SfsEngineTestNew>" "$<TARGET_FILE:SfsEngineTestSlow>" "${SFS_TEST_NEW_VER}")
add_test(NAME engine_abi COMMAND "${Python3_EXECUTABLE}" -B "${PROJECT_SOURCE_DIR}/src/engine_abi.py" check)
add_test(NAME update_e2e COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/update.py"
    "$<TARGET_FILE:sfs_update>" "$<TARGET_FILE:sfs_host>" "$<TARGET_FILE_DIR:Shaper>"
    "$<TARGET_FILE:SfsEngineTestNew>" "$<TARGET_FILE:SfsEngineTestBadAbi>" "${SFS_TEST_NEW_VER}")
add_subdirectory(e2e)
# Crashes, races, bad input, damaged states and forbidden work on the audio thread. See crash/crash.cpp.
# Not in e2e: the gate builds that folder against older versions too, which have no such test.
add_executable(sfs_crash crash/crash.cpp)
set_target_properties(sfs_crash PROPERTIES ENABLE_EXPORTS ON)
target_compile_definitions(sfs_crash PRIVATE $<TARGET_PROPERTY:Shaper,COMPILE_DEFINITIONS>)
target_include_directories(sfs_crash PRIVATE $<TARGET_PROPERTY:Shaper,INCLUDE_DIRECTORIES>)
target_link_libraries(sfs_crash PRIVATE Shaper ysfx::ysfx)
add_test(NAME crash_drive COMMAND sfs_crash drive 1 20)
add_test(NAME crash_many COMMAND sfs_crash many 1 25 32)
add_test(NAME crash_bad_input COMMAND sfs_crash bad 1 11)
add_test(NAME crash_state COMMAND sfs_crash state 1 1000)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME crash_play_start COMMAND sfs_crash playstart 1 4)
    add_test(NAME crash_no_engine COMMAND sfs_crash noengine)
endif()
