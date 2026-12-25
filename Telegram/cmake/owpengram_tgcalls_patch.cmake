# OwpenGram changes to the tgcalls submodule (screen sharing frame rate and
# size, the screen share's sound with the microphone muted or missing),
# kept as owpengram_tgcalls.patch so the submodule stays on its upstream
# commit. The patched copies are compiled instead of the originals; a patch
# that no longer applies after a tgcalls update fails the configure.
find_package(Git REQUIRED)
set(owpengram_tgcalls_patch "${CMAKE_CURRENT_SOURCE_DIR}/cmake/owpengram_tgcalls.patch")
set(owpengram_tgcalls_gen "${CMAKE_CURRENT_BINARY_DIR}/owpengram_tgcalls")
set(owpengram_tgcalls_files
    tgcalls/desktop_capturer/DesktopCaptureSourceHelper.cpp
    tgcalls/platform/tdesktop/VideoCapturerInterfaceImpl.cpp
    tgcalls/platform/tdesktop/VideoCapturerTrackSource.cpp
    tgcalls/v2/InstanceV2Impl.cpp
    tgcalls/v2/InstanceV2ReferenceImpl.cpp
)
# Files the patch adds, found beside the patched copies that include them.
set(owpengram_tgcalls_new_files
    tgcalls/v2/OwpengramCaptureFallbackAdm.h
    tgcalls/v2/OwpengramExternalAudio.h
)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${owpengram_tgcalls_patch}")
file(REMOVE_RECURSE "${owpengram_tgcalls_gen}/work")
foreach (file ${owpengram_tgcalls_files})
    configure_file("${tgcalls_dir}/${file}" "${owpengram_tgcalls_gen}/work/${file}" COPYONLY)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${tgcalls_dir}/${file}")
endforeach()
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env --unset=GIT_DIR --unset=GIT_WORK_TREE
        "GIT_CEILING_DIRECTORIES=${owpengram_tgcalls_gen}"
        "${GIT_EXECUTABLE}" apply --no-index --ignore-space-change -p1 "${owpengram_tgcalls_patch}"
    WORKING_DIRECTORY "${owpengram_tgcalls_gen}/work"
    COMMAND_ERROR_IS_FATAL ANY)
foreach (file ${owpengram_tgcalls_new_files})
    configure_file("${owpengram_tgcalls_gen}/work/${file}" "${owpengram_tgcalls_gen}/${file}" COPYONLY)
endforeach()
foreach (file ${owpengram_tgcalls_files})
    configure_file("${owpengram_tgcalls_gen}/work/${file}" "${owpengram_tgcalls_gen}/${file}" COPYONLY)
    get_source_file_property(owpengram_tgcalls_skipped "${tgcalls_dir}/${file}"
        TARGET_DIRECTORY lib_tgcalls HEADER_FILE_ONLY)
    if (NOT owpengram_tgcalls_skipped)
        set_source_files_properties("${tgcalls_dir}/${file}"
            TARGET_DIRECTORY lib_tgcalls
            PROPERTIES HEADER_FILE_ONLY ON)
        target_sources(lib_tgcalls PRIVATE "${owpengram_tgcalls_gen}/${file}")
        get_filename_component(owpengram_tgcalls_dir "${tgcalls_dir}/${file}" DIRECTORY)
        set_source_files_properties("${owpengram_tgcalls_gen}/${file}"
            TARGET_DIRECTORY lib_tgcalls
            PROPERTIES INCLUDE_DIRECTORIES "${owpengram_tgcalls_dir}")
    endif()
endforeach()
