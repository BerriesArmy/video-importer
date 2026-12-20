cmake_minimum_required(VERSION 3.21)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if (NOT GEODE_TARGET_PLATFORM STREQUAL "iOS")
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64")
endif()
set(CMAKE_CXX_VISIBILITY_PRESET hidden)

project(VideoImporter VERSION 0.2.0)

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS src/*.cpp)

add_library(${PROJECT_NAME} SHARED ${SOURCES})

if (NOT DEFINED ENV{GEODE_SDK})
    message(FATAL_ERROR "Unable to find Geode SDK! Please define GEODE_SDK environment variable to point to Geode")
else()
    message(STATUS "Found Geode: $ENV{GEODE_SDK}")
endif()

add_subdirectory($ENV{GEODE_SDK} ${CMAKE_CURRENT_BINARY_DIR}/geode)

CPMAddPackage(
    NAME openh264
    GITHUB_REPOSITORY cisco/openh264
    GIT_TAG v2.6.0
    DOWNLOAD_ONLY YES
)

set(OPENH264_CODEC ${openh264_SOURCE_DIR}/codec)
file(GLOB OPENH264_SOURCES CONFIGURE_DEPENDS
    ${OPENH264_CODEC}/common/src/*.cpp
    ${OPENH264_CODEC}/decoder/core/src/*.cpp
    ${OPENH264_CODEC}/decoder/plus/src/welsDecoderExt.cpp
)
add_library(openh264_decoder STATIC ${OPENH264_SOURCES})
set_target_properties(openh264_decoder PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
)
target_include_directories(openh264_decoder PUBLIC ${OPENH264_CODEC}/api)
target_include_directories(openh264_decoder PRIVATE
    ${OPENH264_CODEC}/api/wels
    ${OPENH264_CODEC}/common/inc
    ${OPENH264_CODEC}/decoder/core/inc
    ${OPENH264_CODEC}/decoder/plus/inc
)
target_compile_options(openh264_decoder PRIVATE -w)
if (WIN32)
    target_compile_definitions(openh264_decoder PRIVATE WIN32 _CRT_SECURE_NO_WARNINGS)
endif()

target_link_libraries(${PROJECT_NAME} openh264_decoder)

setup_geode_mod(${PROJECT_NAME})
