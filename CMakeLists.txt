cmake_minimum_required(VERSION 3.21)
project(SoundTaker VERSION 0.1.0 LANGUAGES CXX)

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

add_library(soundtaker_core STATIC src/wav.cpp src/transcription.cpp src/exports.cpp)
target_include_directories(soundtaker_core PUBLIC include)
target_compile_features(soundtaker_core PUBLIC cxx_std_20)
set_target_properties(soundtaker_core PROPERTIES CXX_EXTENSIONS OFF POSITION_INDEPENDENT_CODE ON)

add_executable(soundtaker src/main.cpp)
target_link_libraries(soundtaker PRIVATE soundtaker_core)
set_target_properties(soundtaker PROPERTIES CXX_EXTENSIONS OFF)

set(soundtaker_targets soundtaker_core soundtaker)
install(TARGETS soundtaker RUNTIME DESTINATION .)
install(FILES README.md LICENSE THIRD_PARTY_NOTICES.md DESTINATION .)
install(FILES docs/MANUAL.md DESTINATION docs)

option(SOUNDTAKER_BUILD_DESKTOP "Build the native Windows piano roll" ON)
if(WIN32 AND SOUNDTAKER_BUILD_DESKTOP)
    add_executable(SoundTakerDesktop WIN32
        src/desktop/main.cpp src/desktop/media.cpp src/desktop/windows_audio.cpp)
    target_link_libraries(SoundTakerDesktop PRIVATE soundtaker_core winmm comdlg32 shell32 gdi32 ole32 mfuuid)
    target_compile_definitions(SoundTakerDesktop PRIVATE UNICODE _UNICODE)
    list(APPEND soundtaker_targets SoundTakerDesktop)
    install(TARGETS SoundTakerDesktop RUNTIME DESTINATION .)
    set(SOUNDTAKER_FFMPEG_PACKAGE "" CACHE PATH
        "Prepared FFmpeg package with executables, DLLs and corresponding source")
    if(SOUNDTAKER_FFMPEG_PACKAGE)
        foreach(component ffmpeg.exe ffprobe.exe COPYING.LGPLv2.1 ffmpeg-9.1.tar.xz BUILD.txt)
            if(NOT EXISTS "${SOUNDTAKER_FFMPEG_PACKAGE}/${component}")
                message(FATAL_ERROR "The FFmpeg package is missing ${component}")
            endif()
        endforeach()
        add_custom_command(TARGET SoundTakerDesktop POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_directory
                "${SOUNDTAKER_FFMPEG_PACKAGE}" "$<TARGET_FILE_DIR:SoundTakerDesktop>/ffmpeg")
        install(DIRECTORY "${SOUNDTAKER_FFMPEG_PACKAGE}/" DESTINATION ffmpeg)
    endif()
endif()

option(SOUNDTAKER_BUILD_VAMP "Build the Vamp API v2 note-extraction adapter" ON)
if(SOUNDTAKER_BUILD_VAMP)
    include(FetchContent)
    if(POLICY CMP0135)
        cmake_policy(SET CMP0135 NEW)
    endif()
    FetchContent_Declare(soundtaker_vamp_sdk
        URL https://github.com/vamp-plugins/vamp-plugin-sdk/releases/download/vamp-plugin-sdk-v2.10/vamp-plugin-sdk-2.10.0.zip
        URL_HASH SHA256=ce551a706878529f8bac2ff6bd3901b600c85c3dbbd5b1b3e2badb668755e051
        SOURCE_SUBDIR soundtaker-no-subproject)
    FetchContent_MakeAvailable(soundtaker_vamp_sdk)

    add_library(soundtaker-vamp MODULE src/vamp/plugin.cpp
        "${soundtaker_vamp_sdk_SOURCE_DIR}/src/vamp-sdk/PluginAdapter.cpp"
        "${soundtaker_vamp_sdk_SOURCE_DIR}/src/vamp-sdk/RealTime.cpp")
    target_link_libraries(soundtaker-vamp PRIVATE soundtaker_core)
    target_include_directories(soundtaker-vamp SYSTEM PRIVATE "${soundtaker_vamp_sdk_SOURCE_DIR}")
    set_target_properties(soundtaker-vamp PROPERTIES PREFIX ""
        CXX_EXTENSIONS OFF CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
    if(MSVC)
        target_link_options(soundtaker-vamp PRIVATE /EXPORT:vampGetPluginDescriptor)
    endif()
    list(APPEND soundtaker_targets soundtaker-vamp)
    install(TARGETS soundtaker-vamp LIBRARY DESTINATION vamp RUNTIME DESTINATION vamp)
    install(FILES "${soundtaker_vamp_sdk_SOURCE_DIR}/COPYING" DESTINATION vamp
        RENAME VAMP-SDK-LICENSE.txt)
endif()

foreach(target IN LISTS soundtaker_targets)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endforeach()

include(CTest)
if(BUILD_TESTING)
    find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)
    add_test(NAME feasibility
        COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/verify.py"
            "$<TARGET_FILE:soundtaker>")
    if(TARGET SoundTakerDesktop)
        add_test(NAME desktop-workflow
            COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/verify.py"
                --verify-desktop "$<TARGET_FILE:SoundTakerDesktop>")
        set(SOUNDTAKER_MEDIA_FIXTURE_FFMPEG "" CACHE FILEPATH "FFmpeg with MP3 and AAC encoders for desktop media tests")
        if(SOUNDTAKER_FFMPEG_PACKAGE AND SOUNDTAKER_MEDIA_FIXTURE_FFMPEG)
            add_test(NAME desktop-media
                COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/verify_media.py"
                    "$<TARGET_FILE:SoundTakerDesktop>" "${SOUNDTAKER_MEDIA_FIXTURE_FFMPEG}")
        endif()
    endif()
    if(SOUNDTAKER_BUILD_VAMP)
        add_test(NAME vamp-parity
            COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/verify_vamp.py"
                "$<TARGET_FILE:soundtaker-vamp>" "$<TARGET_FILE:soundtaker>")
    endif()
endif()
