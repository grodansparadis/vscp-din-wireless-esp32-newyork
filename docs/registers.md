# Registers

All VSCP modules have a set of 8-bit registers. Registers 128-255 are the standard registers; their content is the same for all VSCP modules (GUID, MDF URL, nickname, alarm status, ...). See the [VSCP specification](https://grodansparadis.github.io/vscp-doc-spec/#/./vscp_register_abstraction_model).

The lower 128 registers are for the module. The New York has one page (page 0). The register map is the one of the [CAN4VSCP New York](https://github.com/grodansparadis/can4vscp-newyork-lcd-display-controller); registers 43, 44 and 66 are new (see [the differences](./differences.md)).

Registers marked *saved* are kept in flash and used after a restart. *Read only* registers and the reserved registers refuse writes. The reserved registers read 0.

## Overview

| Register | Description | Access | Saved |
| -------- | ----------- | ------ | ----- |
| 0 | Zone | rw | yes |
| 1-4 | Subzone of line 0-3 | rw | yes |
| 5-8 | Reserved | | |
| 9 | Subzone for the character matrix | rw | yes |
| 10 | Line width | r | |
| 11 | Number of lines | r | |
| 12 | Character matrix width | r | |
| 13 | Button states | r | |
| 14 | Button active states | rw | yes |
| 15 | Buttons enable | rw | yes |
| 16 | LED state | rw | no |
| 17 | Write lock | rw | no |
| 18 | Mode | rw | yes |
| 19 | Round robin time | rw | yes |
| 20-31 | Reserved | | |
| 32 | Buffer index | rw | yes |
| 33 | Number of buffer lines | r | |
| 34 | Active buffer line | rw | no |
| 35 | Active buffer position | rw | no |
| 36 | Data at position | rw | yes (the buffer) |
| 37 | Number of display registers | r | |
| 38 | Active display register | rw | no |
| 39 | Index in the active display register | rw | no |
| 40 | Number of parameter registers | r | |
| 41 | Active parameter register | rw | no |
| 42 | Index in the active parameter register | rw | no |
| 43 | Display register data (ESP32) | rw | no |
| 44 | Parameter register data (ESP32) | rw | no |
| 45-65 | Reserved | | |
| 66 | Transport (ESP32) | rw | yes |
| 67-71 | Reserved | | |
| 72-127 | Decision matrix, 7 rows | rw | yes |

## Configuration (0-12)

| Register | Description | Default |
| -------- | ----------- | ------- |
| 0 | Zone of the module. Display events must have this zone (or 255). Sent in the button events. | 0 |
| 1 | Subzone of line 0. Also the module subzone, sent in the button events. | 0 |
| 2 | Subzone of line 1 | 1 |
| 3 | Subzone of line 2 | 2 |
| 4 | Subzone of line 3 | 3 |
| 9 | Subzone for character matrix (custom character) data. Use a subzone no line has: Write Display Buffer events to this subzone define custom characters and do not write text. See [The display](./display.md#custom-characters). | 4 |
| 10 | Line width: characters on a line, from menuconfig. Read only. | 16 |
| 11 | Number of lines (1-4), from menuconfig. Read only. | 2 |
| 12 | Character matrix width: 5 (5 × 8 dot characters). Read only. | 5 |

Display events with the subzone of a line act on that line; 255 is all lines. Lines can share a subzone. The subzone registers for lines the display does not have are kept but not used.

## Buttons (13-15)

| Register | Description | Default |
| -------- | ----------- | ------- |
| 13 | Button state, bit 0-3: 1 = active. Read only. | |
| 14 | Active level, bit 0-3: 0 = low is active, 1 = high is active. | 0 |
| 15 | Events: bit 2n = On when button n becomes active, bit 2n+1 = Off when it is released. | 0xFF |

See [Buttons and LEDs](./buttons-leds.md).

## LEDs (16)

| Bits | Description |
| ---- | ----------- |
| 0-1 | LED 0: 0 = off, 1 = on, 2 = blink |
| 2-3 | LED 1: 0 = off, 1 = on, 2 = blink |

Not saved: the LEDs are off after a restart.

## Write lock (17)

When several nodes set up this module, they can use this register as a lock: a node writes a non-zero value (its nickname, say) before it writes other registers and zero when it is done, and other nodes wait while it is not zero. The module does not check it. Zero after a restart.

## Display behaviour (18-19)

| Register | Description | Default |
| -------- | ----------- | ------- |
| 18 | Mode. 0 = static: the buffer from the buffer index. 1 = round robin: one page after the other. | 0 |
| 19 | Round robin time: seconds each page is shown (0 = 1 second). | 5 |

Writing register 18 starts round robin from page 0, and shows the buffer if the display was in direct mode. See [The display](./display.md#what-is-shown).

## Display line data (32-36)

| Register | Description |
| -------- | ----------- |
| 32 | Buffer index: the first buffer line shown in static mode. Writing it shows the buffer if the display was in direct mode. The decision matrix action *set display base index* changes it until the next restart (it reads the new value, but the saved value is not changed). |
| 33 | Number of buffer lines (16, set in menuconfig). Read only. |
| 34 | Active buffer line, 0 to number of buffer lines - 1. |
| 35 | Active buffer position, 0 to line width - 1. |
| 36 | The character at the active buffer line and position. |

To read or write a character, set the line and the position, then read or write register 36. The position does not move by itself. The buffer is saved about a second after the last write.

There can be more buffer lines than the display has. The extra lines are shown by changing the buffer index, or in round robin mode.

## Display registers (37-39, 43)

| Register | Description |
| -------- | ----------- |
| 37 | Number of display registers (32). Read only. |
| 38 | Active display register, 0-31. |
| 39 | Index in the active display register, 0-7. Index 0 is the data coding byte. |
| 43 | The byte at the index of the active display register (ESP32). |

A display register holds a value as in a CLASS1.MEASUREMENT event: the [data coding](https://grodansparadis.github.io/vscp-doc-spec/#/./vscp_measurements) byte and up to seven data bytes. Normally the decision matrix fills them from measurement events. To write one by hand, write the coding byte (index 0) first and then the data bytes in order: writing index 0 starts a new value, and the value is as long as the last index written. Display registers are not saved.

## Parameter registers (40-42, 44)

| Register | Description |
| -------- | ----------- |
| 40 | Number of display parameters (32). Read only. |
| 41 | Active parameter, 0-31. |
| 42 | Index in the active parameter, 0-7. Index 0 is the data coding byte. |
| 44 | The byte at the index of the active parameter (ESP32). |

As the display registers. Parameters are normally set with [CLASS1.DISPLAY, Set Display Buffer Parameter](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.display?id=type6). Not saved.

## Transport (66, ESP32)

| Value | Transport |
| ----- | --------- |
| 0 | CAN (CAN4VSCP, Level I) |
| 1 | Wi-Fi (Level II: link protocol, UDP, multicast, MQTT) |

Used after the next restart. See [Transports](./transports.md).

## Decision matrix (72-127)

Seven rows of eight bytes: row 1 at 72-79, row 2 at 80-87 ... row 7 at 120-127. See [Decision matrix](./decisionmatrix.md).

## Standard registers

The standard registers are as in the [VSCP specification](https://grodansparadis.github.io/vscp-doc-spec/#/./vscp_register_abstraction_model). Some notes:

- **Alarm status (0x80)**: not used; the module has no alarms.
- **Firmware version (0x94-0x96)**: 1.0.0.
- **Bootloader algorithm (0x97)**: 0xFF, no VSCP bootloader.
- **Buffer size (0x98)** and **pages used (0x99)**: 0. These registers are deprecated in the VSCP specification.
- **GUID (0xD0-0xDF)**: made from the Wi-Fi MAC address.
- **MDF URL (0xE0-0xFF)**: `eurosource.se/newyork_esp32.xml` (can be changed in menuconfig).

[filename](./bottom-copyright.md ':include')
