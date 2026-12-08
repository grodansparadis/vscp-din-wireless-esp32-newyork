# Changes in vscp-din-wireless-esp32-newyork

Every change that goes into a release is listed here, newest release first.
Add each change under **Unreleased** when it is made. When a release is
tagged, rename **Unreleased** to the version and date, and start a new
**Unreleased** section above it.

## Unreleased

- Added a GitHub Actions build (firmware and host test) and its badge in the README.
- ESP32 firmware for the New York LCD display module, with selectable CAN
  (CAN4VSCP, Level I) or Wi-Fi (Level II: link protocol, UDP, multicast,
  MQTT) transport. Same register map, events and decision matrix as the
  CAN4VSCP New York specification; new registers 43/44 (display register
  and parameter data) and 66 (transport). Targets the ESP32-S3, with GPIO
  defaults also for the ESP32 and ESP32-C3.
- HD44780 character LCDs (8-40 characters, 1-4 lines) over 4-bit parallel
  or I2C (PCF8574 backpack). Saved text buffer with `%r`/`%p` escapes for
  display registers and parameters, static and round robin modes, and all
  CLASS1.DISPLAY events (clear, cursor, write display, write buffer, show
  buffer, set parameter, show text, set LED). Custom characters through the
  character matrix subzone. Four buttons (On/Off events) and two LEDs.
- Where the specification is open: decision matrix at 72-127 (seven rows),
  character matrix width 5, defaults and what is saved. See
  `docs/differences.md`.
- MDF `mdf/newyork_esp32.xml` and a docsify user manual in `docs`.
- Host test of the register, display, button, LED and decision matrix code
  (`firmware/test/host`, CMake/CTest, runs on a PC).
- Initial commit (1c5eed8)

No release has been tagged yet.
