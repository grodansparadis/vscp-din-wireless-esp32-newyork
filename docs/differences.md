# Differences from the CAN4VSCP New York

The ESP32 module has the register map, events and decision matrix of the [CAN4VSCP New York LCD display node](https://github.com/grodansparadis/can4vscp-newyork-lcd-display-controller) (hardware 0.0.1). The CAN4VSCP New York was specified, but its firmware was never released, so the specification is all there is to be the same as. On a CAN4VSCP bus the ESP32 module works as that specification says. These are the differences, and the places where the specification left something open and how the ESP32 firmware fills it in.

## New

| | |
| - | - |
| Wi-Fi | VSCP Level II over the link protocol, UDP, multicast and MQTT, as an alternative to CAN. See [Transports](./transports.md). |
| Registers 43 and 44 | Data of the active display register and parameter. The specification has registers to select a display register (38) and a byte in it (39), and the same for parameters (41, 42), but no register to read or write the byte. These registers were not used. |
| Register 66 | Transport (0 = CAN, 1 = Wi-Fi). Register 66 was not used. |
| Init button held 10 s | Changes the transport and restarts. |
| I2C LCD | An LCD with a PCF8574 I2C backpack can be used instead of the 4-bit parallel interface. |
| Display size | Set in menuconfig: 8-40 characters, 1-4 lines (at most 80 characters), 1-64 buffer lines. |
| CLASS1.DISPLAY | All display events of the [current specification](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.display) are handled: Clear Display, Position Cursor, Write Display, Write Display Buffer, Show Display Buffer, Set Display Buffer Parameter, Show Text and Set LED. |
| MDF | `newyork_esp32.xml` in the [mdf](https://github.com/grodansparadis/vscp-din-wireless-esp32-newyork/tree/main/mdf) folder. |

## Filled in

| The specification | ESP32 |
| ----------------- | ----- |
| Decision matrix at "register 71 (0x47) - 127 (0x7F)", with "eight elements" and "seven entries". 71-127 is 57 bytes, which is not a whole number of eight byte rows. | Seven rows at 72-127, as the "seven entries" and as the other CAN4VSCP modules. Register 71 is reserved. |
| Register 12, "character matrix width", has no value given. | 5: the characters are 5 × 8 dots. |
| Escapes: the spec shows `%rn23` and `%pn1`, the CLASS1.DISPLAY specification `%p001`, and a list of type characters. | `%` + `r` or `p` + an optional type + one to three digits. The types are those of the CLASS1.DISPLAY list. See [Escapes](./display.md#escapes). |
| How the buffer and Write Display Buffer events go together, and what the subzone of a line does for events. | Events act on the lines whose subzone they have (255 = all). Write Display Buffer writes to the buffer lines that are on those lines. Text goes at column index × 5. See [The display](./display.md#class1display-events). |
| The subzone for the character matrix (register 9) is not described further. | Write Display Buffer events with that subzone write the custom character data (CGRAM), five bytes for each index. |
| Write lock (register 17). | Kept as a register for the nodes that set up the module; the module does not check it. |
| Button events "can be sent on configurable intervals or on state transitions". | On state transitions. There is no register for an interval. |
| Default values are not given. | Zone 0, line subzones 0-3, character matrix subzone 4, buttons active low with On and Off events, static mode, five seconds round robin time, the first buffer line `VSCP New York`. |
| What is saved is not said. | Configuration registers and the buffer are saved. LED state, write lock, the pointers (34, 35, 38, 39, 41, 42), the display registers and parameters, and text written with events are not. |

## Not the same

- **No events before the module has a nickname.** On CAN the module does not send button events until nickname discovery is done.
- **No auto-increment.** Registers 36, 43 and 44 do not move the position on. (After a register write the VSCP firmware reads the register back for the reply, so a moving position would give the wrong reply.)
- **No alarms.** The alarm status register is not used, as in the specification.
- **No VSCP bootloader.** The firmware is updated over USB or serial (`idf.py flash`). The bootloader algorithm register reads 0xFF.
- **GUID** is made from the Wi-Fi MAC address instead of being programmed.
- **The `%e` escape** (event data, `%eclass,type,...`) from the early display class proposal is not supported; it is shown as text. Use the decision matrix to store events in display registers.

[filename](./bottom-copyright.md ':include')
