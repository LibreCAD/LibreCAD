# Windows Explorer thumbnails for .dxf and .dwg files.
#
# Builds lcthumbnailer.dll, an IThumbnailProvider COM server, and lcthumb.exe,
# a command-line tool that renders a drawing to PNG with the same code. Both
# use only libdxfrw, GDI+ and the Windows SDK: no Qt.
#
# Built from the top-level CMakeLists.txt (option BUILD_THUMBNAILER), or on
# its own:
#   cmake -S tools/thumbnailer -B build-thumbnailer
#   cmake --build build-thumbnailer --config Release

cmake_minimum_required(VERSION 3.16)

if (CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(LibreCADThumbnailer LANGUAGES CXX)
    set(CMAKE_CXX_STANDARD 17)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
endif ()

if (NOT WIN32 AND NOT (BUILD_TESTING OR BUILD_TESTS))
    message(FATAL_ERROR "The DXF/DWG thumbnailer is a Windows Explorer extension.")
endif ()

set(LC_THUMB_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")
include("${LC_THUMB_ROOT}/libraries/libdxfrw/libdxfrw_sources.cmake")

# libdxfrw plus the scene builder, shared by the DLL and the CLI.
add_library(lcthumbcore STATIC
    ${LIBDXFRW_SOURCES}
    lc_thumbscene.cpp
    lc_thumbscene.h
)
target_include_directories(lcthumbcore PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${LC_THUMB_ROOT}/libraries/libdxfrw/src"
    "${LC_THUMB_ROOT}/libraries/libdxfrw/src/intern"
)
target_compile_definitions(lcthumbcore PUBLIC
    UNICODE _UNICODE NOMINMAX _USE_MATH_DEFINES
    _CRT_SECURE_NO_WARNINGS
)
target_compile_features(lcthumbcore PUBLIC cxx_std_17)
if (MSVC)
    target_compile_options(lcthumbcore PRIVATE /bigobj /utf-8)
    # Explorer loads the DLL into a surrogate that has no VC runtime of
    # LibreCAD's on its path, so link the runtime statically.
    set_property(TARGET lcthumbcore PROPERTY
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif ()

# Nothing here uses Qt, whatever the parent project turned on.
set_target_properties(lcthumbcore PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

# Scene tests need only the portable parser. Keep test targets out of the
# application output directory, which is copied wholesale by the installer.
if (BUILD_TESTING OR BUILD_TESTS)
    enable_testing()
    add_executable(lcthumb_scene_tests tests/scene_tests.cpp)
    set_target_properties(lcthumb_scene_tests PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_link_libraries(lcthumb_scene_tests PRIVATE lcthumbcore)
    if (MSVC)
        set_property(TARGET lcthumb_scene_tests PROPERTY
            MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif ()
    add_test(NAME thumbnailer_scene COMMAND lcthumb_scene_tests)
endif ()
if (NOT WIN32)
    return()
endif ()

target_sources(lcthumbcore PRIVATE lc_thumbrender.cpp lc_thumbrender.h)
target_link_libraries(lcthumbcore PUBLIC gdiplus)

add_library(lcthumbnailer SHARED
    lc_thumbprovider.cpp
    lcthumbnailer.def
)
set_target_properties(lcthumbnailer PROPERTIES PREFIX "")
target_link_libraries(lcthumbnailer PRIVATE lcthumbcore shlwapi shell32 ole32 advapi32)
if (MSVC)
    target_compile_options(lcthumbnailer PRIVATE /utf-8)
    set_property(TARGET lcthumbnailer PROPERTY
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif ()

add_executable(lcthumb lcthumb.cpp)
set_target_properties(lcthumbnailer lcthumb PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
target_link_libraries(lcthumb PRIVATE lcthumbcore)
if (MSVC)
    target_compile_options(lcthumb PRIVATE /utf-8)
    set_property(TARGET lcthumb PROPERTY
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif ()
if (MINGW)
    target_link_options(lcthumb PRIVATE -municode)
endif ()

if (NOT CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    # Put the DLL beside LibreCAD.exe, which the Windows packaging copies whole.
    get_property(LC_THUMB_MULTI_CONFIG GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    if (LC_THUMB_MULTI_CONFIG)
        set(LC_THUMB_OUT "${CMAKE_BINARY_DIR}/$<CONFIG>")
    else ()
        set(LC_THUMB_OUT "${CMAKE_BINARY_DIR}")
    endif ()
    set_target_properties(lcthumbnailer PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${LC_THUMB_OUT}"
        LIBRARY_OUTPUT_DIRECTORY "${LC_THUMB_OUT}"
    )
    install(TARGETS lcthumbnailer RUNTIME DESTINATION bin LIBRARY DESTINATION bin)
endif ()

if (BUILD_TESTING OR BUILD_TESTS)
    add_executable(lcthumb_provider_tests tests/provider_tests.cpp)
    set_target_properties(lcthumb_provider_tests PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_link_libraries(lcthumb_provider_tests PRIVATE ole32)
    if (MINGW)
        target_link_options(lcthumb_provider_tests PRIVATE -municode)
    endif ()
    add_dependencies(lcthumb_provider_tests lcthumbnailer)
    add_test(NAME thumbnailer_provider COMMAND lcthumb_provider_tests $<TARGET_FILE:lcthumbnailer>)
    add_test(NAME thumbnailer_dim_sample
        COMMAND lcthumb "${LC_THUMB_ROOT}/librecad/res/dxf/dim_sample.dxf"
                "${CMAKE_CURRENT_BINARY_DIR}/dim_sample.png" 256)
endif ()
