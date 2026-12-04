cmake_minimum_required(VERSION 3.16)

# Separate build/config directories keep the original S3 defaults intact.
set(DASHKIT_BOARD "dashkit-s3" CACHE STRING "DashKit hardware: dashkit-s3 or car-light-sync-c6")
set_property(CACHE DASHKIT_BOARD PROPERTY STRINGS dashkit-s3 car-light-sync-c6)
if(DASHKIT_BOARD STREQUAL "car-light-sync-c6")
    set(IDF_TARGET "esp32c6" CACHE STRING "ESP-IDF target")
    if(NOT DEFINED SDKCONFIG_DEFAULTS)
        set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults.c6")
    endif()
    set(SDKCONFIG "${CMAKE_BINARY_DIR}/sdkconfig" CACHE FILEPATH "Per-build configuration")
elseif(NOT DASHKIT_BOARD STREQUAL "dashkit-s3")
    message(FATAL_ERROR "Unknown DASHKIT_BOARD: ${DASHKIT_BOARD}")
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(dashkit-firmware)

if(DASHKIT_BOARD STREQUAL "car-light-sync-c6" AND NOT CONFIG_IDF_TARGET_ESP32C6)
    message(FATAL_ERROR "car-light-sync-c6 requires IDF_TARGET=esp32c6 and a separate build directory")
endif()
