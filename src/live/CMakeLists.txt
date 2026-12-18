include(FetchContent)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(AMD64|amd64|x86_64|X86_64)$")
    message(FATAL_ERROR "The live plugin packages currently target x86-64.")
endif()
if(WIN32)
    set(vst_arch x86_64-win)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(vst_arch x86_64-linux)
else()
    message(FATAL_ERROR "Live plugin bundles currently support Windows and Linux.")
endif()

# Only consume the public interface headers. Never run third-party build scripts.
function(live_headers id url hash notice)
    FetchContent_Declare(st_${id}
        URL "${url}" URL_HASH "SHA256=${hash}" SOURCE_SUBDIR soundtaker-no-subproject)
    FetchContent_MakeAvailable(st_${id})
    set(root "${st_${id}_SOURCE_DIR}")
    install(FILES "${root}/${notice}" DESTINATION licenses RENAME "${id}-LICENSE.txt")
    set(${id}_root "${root}" PARENT_SCOPE)
endfunction()

live_headers(lv2 https://lv2plug.in/spec/lv2-1.18.10.tar.xz
    78c51bcf21b54e58bb6329accbb4dae03b2ed79b520f9a01e734bd9de530953f COPYING)
live_headers(clap https://codeload.github.com/free-audio/clap/zip/refs/tags/1.2.9
    0f8485865bce8a42e4928f806d49bbb9d9197f1bfd78784f2eab07a36844b951 LICENSE)
live_headers(vst3 https://codeload.github.com/steinbergmedia/vst3_pluginterfaces/zip/refs/tags/v3.8.1_build_84
    1822ab6940b9b3be9a95b58b758710c7ac564c74ec0ec820fd8140639413fe8b LICENSE.txt)
# The upstream LV2 COPYING file predates some individual header credits.
set(credits "")
foreach(header IN ITEMS core/lv2 core/attributes atom/atom atom/util midi/midi urid/urid)
    file(STRINGS "${lv2_root}/include/lv2/${header}.h" lines REGEX "^// Copyright")
    list(APPEND credits ${lines})
endforeach()
list(REMOVE_DUPLICATES credits)
list(JOIN credits "\n" credits)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/lv2-authors.txt" "${credits}\n")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/lv2-authors.txt" DESTINATION licenses)
file(COPY "${vst3_root}/" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/pluginterfaces"
    FILES_MATCHING PATTERN "*.h")

function(live_target target)
    target_compile_features(${target} PRIVATE cxx_std_20)
    target_include_directories(${target} PRIVATE "${PROJECT_SOURCE_DIR}/include")
    target_include_directories(${target} SYSTEM PRIVATE
        "${lv2_root}/include" "${clap_root}/include" "${CMAKE_CURRENT_BINARY_DIR}")
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

function(live_module format suffix folder)
    set(target soundtaker-${format})
    add_library(${target} MODULE ${format}.cpp)
    live_target(${target})
    set_target_properties(${target} PROPERTIES
        PREFIX "" OUTPUT_NAME SoundTaker SUFFIX "${suffix}"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${format}"
        ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${format}"
        CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
    install(TARGETS ${target} LIBRARY DESTINATION "${folder}" RUNTIME DESTINATION "${folder}")
endfunction()

live_module(lv2 "${CMAKE_SHARED_MODULE_SUFFIX}" "LV2/SoundTaker.lv2")
configure_file(manifest.ttl.in manifest.ttl @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/manifest.ttl" soundtaker.ttl DESTINATION LV2/SoundTaker.lv2)
live_module(clap .clap CLAP)
if(WIN32)
    # This effect has no external resources. A single module also works with
    # hosts that only scan VST3 files on Windows.
    live_module(vst3 .vst3 VST3)
else()
    live_module(vst3 .so "VST3/SoundTaker.vst3/Contents/${vst_arch}")
endif()

if(BUILD_TESTING)
    add_executable(verify_live "${PROJECT_SOURCE_DIR}/tests/verify_live.cpp")
    live_target(verify_live)
    target_link_libraries(verify_live PRIVATE ${CMAKE_DL_LIBS})
    add_test(NAME live-plugins COMMAND verify_live "$<TARGET_FILE:soundtaker-lv2>"
        "$<TARGET_FILE:soundtaker-clap>" "$<TARGET_FILE:soundtaker-vst3>")
endif()
