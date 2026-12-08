# Events

## Events sent by the module

| Event | When | Priority |
| ----- | ---- | -------- |
| [CLASS1.INFORMATION (20), Type=3, On](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.information?id=type3) | A button goes from inactive to active, if its On bit in register 15 is set. | 3 |
| [CLASS1.INFORMATION (20), Type=4, Off](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.information?id=type4) | A button goes from active to inactive, if its Off bit in register 15 is set. | 3 |

| Byte | Content |
| ---- | ------- |
| 0 | Index: the button, 0-3 |
| 1 | Zone of the module (register 0) |
| 2 | Subzone of the module, the subzone of line 0 (register 1) |

On Wi-Fi the events have the GUID of the module and, with SNTP, the time. On CAN they are CAN4VSCP frames from the nickname of the module.

The module also sends the standard VSCP protocol events: replies to register reads and writes, the new node online event at nickname discovery, and a heartbeat every minute ([Transports](./transports.md)).

## Events the module acts on

- **CLASS1.PROTOCOL** (0): register read/write, page read/write, *who is there*, decision matrix info, set/drop nickname, GUID reset sequence, reset device. On Wi-Fi also **CLASS2.PROTOCOL** (1024) register read/write.
- **CLASS1.DISPLAY** (102): Clear Display (1), Position Cursor (2), Write Display (3), Write Display Buffer (4), Show Display Buffer (5), Set Display Buffer Parameter (6), Show Text (32) and Set LED (48). See [The display](./display.md#class1display-events). General (0) and Set RGB Color (49) are not used.
- **Any event** that matches a row of the [decision matrix](./decisionmatrix.md), normally [CLASS1.MEASUREMENT](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.measurement) events to show.

On Wi-Fi the same events in CLASS2.LEVEL1 (512-1023, with a GUID first in the data) are handled as the Level I event they carry.

[filename](./bottom-copyright.md ':include')
