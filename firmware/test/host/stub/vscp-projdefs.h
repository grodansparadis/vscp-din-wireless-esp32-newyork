// vscp-projdefs.h for the host test: as main/vscp-projdefs.h, without the
// UDP frame and JSON (cJSON) support, which the test does not use.
#pragma once
#define LOGSTR(...) do {} while (0)
#define THIS_FIRMWARE_DEVICE_NAME     "New York LCD display (ESP32)"
#define THIS_FIRMWARE_MAJOR_VERSION   (1u)
#define THIS_FIRMWARE_MINOR_VERSION   (0u)
#define THIS_FIRMWARE_RELEASE_VERSION (0u)
#define THIS_FIRMWARE_BUILD_VERSION   (0u)
#define THIS_FIRMWARE_ENABLE_ERROR_REPORTING
