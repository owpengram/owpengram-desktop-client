# OwpenGram changes to the lib_webrtc submodule, kept as
# owpengram_lib_webrtc.patch so the submodule stays on its upstream commit,
# as owpengram_tgcalls_patch.cmake does for tgcalls: the patched copies are
# compiled instead of the originals, and a patch that no longer applies after
# a lib_webrtc update fails the configure.
#
# Windows: the shared screen sound comes from process loopback that leaves out
# the app's own sound (the call's playback) from Windows 10 2004 on, not only
# from build 20348; the whole output loopback before that put the other side's
# voice back into the shared sound.
find_package(Git REQUIRED)
get_filename_component(owpengram_lib_webrtc_dir "${CMAKE_CURRENT_SOURCE_DIR}/lib_webrtc" REALPATH)
set(owpengram_lib_webrtc_patch "${CMAKE_CURRENT_SOURCE_DIR}/cmake/owpengram_lib_webrtc.patch")
set(owpengram_lib_webrtc_gen "${CMAKE_CURRENT_BINARY_DIR}/owpengram_lib_webrtc")
set(owpengram_lib_webrtc_files
    webrtc/platform/win/webrtc_loopback_adm_win.cpp
)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${owpengram_lib_webrtc_patch}")
file(REMOVE_RECURSE "${owpengram_lib_webrtc_gen}/work")
foreach (file ${owpengram_lib_webrtc_files})
    configure_file("${owpengram_lib_webrtc_dir}/${file}" "${owpengram_lib_webrtc_gen}/work/${file}" COPYONLY)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${owpengram_lib_webrtc_dir}/${file}")
endforeach()
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env --unset=GIT_DIR --unset=GIT_WORK_TREE
        "GIT_CEILING_DIRECTORIES=${owpengram_lib_webrtc_gen}"
        "${GIT_EXECUTABLE}" apply --no-index --ignore-space-change -p1 "${owpengram_lib_webrtc_patch}"
    WORKING_DIRECTORY "${owpengram_lib_webrtc_gen}/work"
    COMMAND_ERROR_IS_FATAL ANY)
foreach (file ${owpengram_lib_webrtc_files})
    configure_file("${owpengram_lib_webrtc_gen}/work/${file}" "${owpengram_lib_webrtc_gen}/${file}" COPYONLY)
    set_source_files_properties("${owpengram_lib_webrtc_dir}/${file}"
        TARGET_DIRECTORY lib_webrtc
        PROPERTIES HEADER_FILE_ONLY ON)
    target_sources(lib_webrtc PRIVATE "${owpengram_lib_webrtc_gen}/${file}")
endforeach()
