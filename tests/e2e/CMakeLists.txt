# The end-to-end checks that tools/gate runs. See docs/TESTING.md.
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/engine.py" "${ysfx_SOURCE_DIR}"
    "${CMAKE_CURRENT_BINARY_DIR}/sfs_lab.cpp" COMMAND_ERROR_IS_FATAL ANY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS engine.py)
foreach(tool IN ITEMS sweep twin contract)
    add_executable(sfs_${tool} EXCLUDE_FROM_ALL ${tool}.cpp "${CMAKE_CURRENT_BINARY_DIR}/sfs_lab.cpp" "${CMAKE_CURRENT_BINARY_DIR}/sfs_lab_file.cpp")
    target_include_directories(sfs_${tool} PRIVATE $<TARGET_PROPERTY:ysfx-private,INCLUDE_DIRECTORIES>)
    target_compile_definitions(sfs_${tool} PRIVATE $<TARGET_PROPERTY:ysfx-private,COMPILE_DEFINITIONS>)
    target_link_libraries(sfs_${tool} PRIVATE ysfx::ysfx)
endforeach()
target_link_libraries(sfs_contract PRIVATE PFFFT)
# The native shell: the processor and editor the VST3 and CLAP ship, linked directly.
add_executable(sfs_shell EXCLUDE_FROM_ALL shell.cpp)
set_target_properties(sfs_shell PROPERTIES ENABLE_EXPORTS ON)
target_compile_definitions(sfs_shell PRIVATE $<TARGET_PROPERTY:Shaper,COMPILE_DEFINITIONS>)
target_include_directories(sfs_shell PRIVATE $<TARGET_PROPERTY:Shaper,INCLUDE_DIRECTORIES>)
target_link_libraries(sfs_shell PRIVATE Shaper ysfx::ysfx)
