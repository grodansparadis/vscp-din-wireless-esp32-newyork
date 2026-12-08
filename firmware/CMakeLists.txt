# VSCP New York LCD display module for the ESP32 (CAN or Wi-Fi)
cmake_minimum_required(VERSION 3.16)

# vscp-firmware sources, fetched at configure time.
# Use -DFETCHCONTENT_SOURCE_DIR_VSCP_FIRMWARE=<path> for a local checkout.
include(FetchContent)
FetchContent_Declare(
    vscp_firmware
    URL https://codeload.github.com/grodansparadis/vscp-firmware/tar.gz/a56d64f1243214ac820f33ae546cf7a3852f45d5
    URL_HASH SHA256=a035d9479354d9ff302a639d6fb7214247e0215d183acee40940532f9e5ea7db
    SOURCE_SUBDIR __sources_only__
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(vscp_firmware)
set(VSCP_FIRMWARE_DIR "${vscp_firmware_SOURCE_DIR}" CACHE INTERNAL "vscp-firmware sources")

# Local settings that are not committed (Wi-Fi credentials, broker, ...)
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults.local")
    set(SDKCONFIG_DEFAULTS "sdkconfig.defaults;sdkconfig.defaults.local")
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(vscp-newyork-esp32)
