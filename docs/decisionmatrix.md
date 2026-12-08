# Decision matrix

The decision matrix lets other nodes' events fill the display: it stores measurements in display registers and parameters, and picks which part of the buffer is shown. The full description of the decision matrix is [in the specification](https://grodansparadis.github.io/vscp-doc-spec/#/./vscp_decision_matrix).

The New York has a Level I decision matrix with **seven rows** at registers 72-127 (row 1 at 72-79, row 2 at 80-87 ... row 7 at 120-127). Each row is eight bytes:

| Byte | Name | Description |
| ---- | ---- | ----------- |
| 0 | Oaddr | Originating address: the nickname of the node that may trigger the row, if bit 6 of the flags is set. On Wi-Fi the last byte of the sender GUID. |
| 1 | Flags | See below. |
| 2 | Class mask | Low eight bits of the class mask. Bit 8 is bit 1 of the flags. |
| 3 | Class filter | Low eight bits of the class filter. Bit 8 is bit 0 of the flags. |
| 4 | Type mask | |
| 5 | Type filter | |
| 6 | Action | What to do, see the table below. |
| 7 | Action parameter | The display register, parameter or buffer index the action is for. |

## Flags

| Bit | Description |
| --- | ----------- |
| 7 | Enable the row. Clear it while you edit a row. |
| 6 | Check the originating address. |
| 5 | Hardcoded. Not used. |
| 4 | Check the zone: byte 1 of the event must be the module zone (register 0), or 255. |
| 3 | Check the subzone: byte 2 of the event must be the subzone of one of the lines (registers 1-4), or 255. |
| 2 | Reserved. |
| 1 | Bit 8 of the class mask. |
| 0 | Bit 8 of the class filter. |

An event with fewer data bytes than the zone or subzone check needs does not match. Do not set the zone and subzone flags for CLASS1.MEASUREMENT events: they have no zone, and bytes 1 and 2 are part of the value.

## Masks and filters

An event matches a row when, for each bit where the mask is one, the event has the same value as the filter:

| Mask bit | Filter bit | Event bit | Result |
| -------- | ---------- | --------- | ------ |
| 0 | x | x | Accept |
| 1 | 0 | 0 | Accept |
| 1 | 0 | 1 | Reject |
| 1 | 1 | 0 | Reject |
| 1 | 1 | 1 | Accept |

- To match one class, set all class mask bits to one (255, and bit 1 of the flags) and put the class in the filter.
- To match all classes, set the class mask to 0. The same goes for the type.

## Actions

| Code | Action | Parameter | Description |
| ---- | ------ | --------- | ----------- |
| 0 (0x00) | NOOP | | Do nothing. |
| 1 (0x01) | Store data in display register | Display register 0-31 | The data of a [CLASS1.MEASUREMENT](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.measurement) event (coding byte and value) is stored in the display register, and every escape that shows it (`%rn23` ...) is updated. Other classes are ignored. |
| 2 (0x02) | Store data in parameter | Parameter 0-31 | As action 1, into a display parameter (`%pn1` ...). |
| 3 (0x03) | Set display base index | Buffer index | Sets the buffer index (register 32), so the display shows other buffer lines in static mode. Leaves direct mode. Not saved. |

Protocol events (CLASS1.PROTOCOL) never trigger a row. All rows are checked for each event, so several rows can act on the same event. A measurement can for example go to a display register and a parameter.

Level II events in CLASS2.LEVEL1 (512-1023, a Level I event with a GUID in the first 16 data bytes) are matched as the Level I event they carry, so a CLASS2.LEVEL1 measurement (522) matches a row for CLASS1.MEASUREMENT (10).

## Examples

### Outdoor temperature from one sensor

A temperature node with nickname 0x23 sends [CLASS1.MEASUREMENT, Temperature (10, 6)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.measurement?id=type6). Store it in display register 1:

| Byte | Value | |
| ---- | ----- | - |
| Oaddr | 0x23 | |
| Flags | 0xC0 | Enabled, check originating address |
| Class mask, filter | 0xFF, 10 | CLASS1.MEASUREMENT |
| Type mask, filter | 0xFF, 6 | Temperature |
| Action | 0x01 | Store in display register |
| Parameter | 1 | Display register 1 |

and put `Out %rn1 C` in a buffer line.

The decision matrix does not look at the sensor index (bits 0-2 of the coding byte). Use the originating address to tell nodes apart; a node that sends several temperatures (one for each sensor index) fills the same display register with each of them, so the display shows the last one.

### Show other texts with the buttons of another module

Buffer lines 0-1 hold a status page and lines 2-3 a temperature page. A wall switch module (nickname 0x30) sends CLASS1.CONTROL, TurnOn (30, 5) and TurnOff (30, 6):

| Row | Oaddr | Flags | Class mask/filter | Type mask/filter | Action | Parameter |
| --- | ----- | ----- | ----------------- | ---------------- | ------ | --------- |
| 1 | 0x30 | 0xC0 | 0xFF / 30 | 0xFF / 5 (TurnOn) | 0x03 | 2 |
| 2 | 0x30 | 0xC0 | 0xFF / 30 | 0xFF / 6 (TurnOff) | 0x03 | 0 |

[filename](./bottom-copyright.md ':include')
