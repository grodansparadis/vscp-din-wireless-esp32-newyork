# Recipes

## Indoor and outdoor temperature

A 16x2 display shows the indoor temperature (node 0x21) on line 0 and the outdoor temperature (node 0x22) on line 1. Both nodes send [CLASS1.MEASUREMENT, Temperature (10, 6)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.measurement?id=type6).

| Register | Value | |
| -------- | ----- | - |
| 72-79 | 0x21, 0xC0, 0xFF, 10, 0xFF, 6, 0x01, 0 | Row 1: temperature from 0x21 → display register 0 |
| 80-87 | 0x22, 0xC0, 0xFF, 10, 0xFF, 6, 0x01, 1 | Row 2: temperature from 0x22 → display register 1 |
| Buffer line 0 | `In  %rf0 C` | |
| Buffer line 1 | `Out %rf1 C` | |

`%rf` shows one decimal whatever the coding of the measurement. Until the first measurement comes the lines show `--`.

## A page for each room, shown in turn

Put two lines of text for each room in the buffer: lines 0-1 the kitchen, lines 2-3 the living room, lines 4-5 the bedroom, with escapes for the values stored by the decision matrix. Set the mode (register 18) to 1 and the round robin time (register 19) to 4. The display shows each room for four seconds. Pages with no text are skipped, so add a room by writing its two lines.

## Messages from a server

A server writes messages to line 1 with [Write Display](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.display?id=type3) events to the subzone of line 1, while line 0 keeps the buffer text. When the message is no longer needed it sends [Show Display Buffer](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.display?id=type5), and the buffer is shown again.

For values that change often, use a parameter instead: put `Power %pn5 kW` in the buffer and let the server send [Set Display Buffer Parameter](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.display?id=type6) for parameter 5 when the value changes. Parameter numbers are for the whole system (the event has no zone), so every display that shows `%p5` is updated by one event.

## Status LEDs for a heater

LED 0 should be lit while a heater runs, and LED 1 blink while there is an alarm. The heater controller sends Set LED events: `0, zone, 255, 1` and `0, zone, 255, 0` for LED 0, `1, zone, 255, 2, 0x01, 0xF4, 0x01, 0xF4` (500 ms on and off) and `1, zone, 255, 0` for LED 1.

## Acknowledge button

Button 0 is next to the display. Register 15 = 0x01: On when button 0 is pressed, no Off. An alarm handler in another node (or the VSCP daemon) takes the [CLASS1.INFORMATION, On (20, 3)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.information?id=type3) with index 0 from this module as the acknowledgement, and clears the alarm text with Show Display Buffer.

[filename](./bottom-copyright.md ':include')
