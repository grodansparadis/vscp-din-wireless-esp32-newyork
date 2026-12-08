# Host test of main/newyork.c: registers, display buffer, escapes, display events, buttons, LEDs and the
# decision matrix, against the real vscp-firmware Level II code, with the
# ESP-IDF calls stubbed (stub/). Runs on a PC, no ESP-IDF needed.
#
#   cmake -S . -B build && cmake --build build && ctest --test-dir build
#
# Use -DFETCHCONTENT_SOURCE_DIR_VSCP_FIRMWARE=<path> for a local checkout.
cmake_minimum_required(VERSION 3.16)
project(newyork_host_test C)

# Same vscp-firmware version as the firmware (../../CMakeLists.txt)
include(FetchContent)
FetchContent_Declare(
    vscp_firmware
    URL https://codeload.github.com/grodansparadis/vscp-firmware/tar.gz/a56d64f1243214ac820f33ae546cf7a3852f45d5
    URL_HASH SHA256=a035d9479354d9ff302a639d6fb7214247e0215d183acee40940532f9e5ea7db
    SOURCE_SUBDIR __sources_only__
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(vscp_firmware)
set(VSCP_SRC "${vscp_firmware_SOURCE_DIR}/src")

# The test includes newyork.c. It is copied next to the test's own
# vscp-projdefs.h so that header is used, not the one in main/.
set(MAIN "${CMAKE_CURRENT_SOURCE_DIR}/../../main")
foreach(f newyork.c newyork.h lcd.h vscp-compiler.h)
    configure_file("${MAIN}/${f}" "${CMAKE_CURRENT_BINARY_DIR}/src/${f}" COPYONLY)
endforeach()
configure_file(stub/vscp-projdefs.h "${CMAKE_CURRENT_BINARY_DIR}/src/vscp-projdefs.h" COPYONLY)

add_executable(test_newyork
    test_newyork.c
    ${VSCP_SRC}/vscp-firmware-level2.c
    ${VSCP_SRC}/vscp-firmware-helper.c
    ${VSCP_SRC}/vscp-crc.c
    ${VSCP_SRC}/vscp-fifo.c
)
set_property(TARGET test_newyork PROPERTY C_STANDARD 11)
set_property(TARGET test_newyork PROPERTY C_EXTENSIONS ON)
target_include_directories(test_newyork PRIVATE
    "${CMAKE_CURRENT_BINARY_DIR}/src" stub "${VSCP_SRC}")
target_link_libraries(test_newyork PRIVATE m)

option(NEWYORK_TEST_SANITIZE "Build with AddressSanitizer and UBSan" ON)
if(NEWYORK_TEST_SANITIZE AND NOT MSVC)
    target_compile_options(test_newyork PRIVATE -g -fsanitize=address,undefined -fno-sanitize-recover=undefined)
    target_link_options(test_newyork PRIVATE -fsanitize=address,undefined)
endif()

enable_testing()
add_test(NAME newyork COMMAND test_newyork)
