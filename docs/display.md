# The display

You set up the module by writing to its [registers](./registers.md) and fill the display with [CLASS1.DISPLAY](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.display) events. [VSCP Works](https://grodansparadis.github.io/vscp-works-qt/#/) reads the [MDF](https://github.com/grodansparadis/vscp-din-wireless-esp32-newyork/tree/main/mdf) and shows every register by name.

## How it works

The module keeps three kinds of data for the display:

| | What | Saved | Set by |
| - | ---- | ----- | ------ |
| **Buffer** | 16 text lines (set in menuconfig), each as wide as the display | yes | Registers 34-36, or Write Display Buffer events (not saved) |
| **Display registers** | 32 values (`%r0`-`%r31`) | no | The decision matrix (measurement events), or registers 38, 39, 43 |
| **Display parameters** | 32 values (`%p0`-`%p31`) | no | Set Display Buffer Parameter events, the decision matrix, or registers 41, 42, 44 |

The display shows text from the buffer, or text written straight to it (*direct mode*). Either way, each line is drawn with its **escapes** replaced by the values they point to, and redrawn when a value changes. Only the characters that change are written to the LCD.

## Escapes

An escape starts with `%`. Use `%%` to show a `%`.

```
%<source><type><index>
```

| Part | | |
| ---- | - | - |
| source | `r` | A display register |
| | `p` | A display parameter |
| type | | Optional, how the value is shown. See below. |
| index | | The register or parameter, one to three digits (`%rn23`, `%p001`). Use three digits when a digit follows the escape. |

So `Current temperature is %rn23 C` shows display register 23, and `%pn1` and `%p001` both show parameter 1.

A value is stored as in a [CLASS1.MEASUREMENT](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.measurement) event: a [data coding byte](https://grodansparadis.github.io/vscp-doc-spec/#/./vscp_measurements) and up to seven data bytes. The type says how to show it:

| Type | Shown as | Example (value 21.5) |
| ---- | -------- | -------------------- |
| `n` or none | As the data coding says: integers as integers, normalized integers with their decimals, floats with up to two decimals, strings as text | `21.5` |
| `f` | Number with one decimal | `21.5` |
| `b` / `B` | Signed / unsigned 8-bit integer | `22` |
| `s` / `S` | Signed / unsigned 16-bit integer | `22` |
| `i` / `I` | Signed / unsigned 32-bit integer | `22` |
| `l` / `L` | Signed / unsigned 64-bit integer | `22` |
| `!` | `ON` if not zero, else `OFF` | `ON` |
| `$` | Text (string coding) | |
| `d` | Date, the value is seconds since 1970 (UTC) | |
| `t` | Time (hh:mm), the value is seconds since 1970 (UTC) | |

Integer types round the value and show it as that C type would hold it (-10 is `246` as `B`).

| Shown | Why |
| ----- | --- |
| `--` | The register or parameter has no value yet (nothing stored since the start). |
| `??` | There is no such register or parameter (index 32 or more). |

A `%` that does not start an escape (for example `%x`) is shown as it is.

> The escape takes its place in the buffer line, which is only as wide as the display. `%rn23` is five characters of the line, whatever the value is. On a 16 character display plan the text with that in mind.

### Data codings

| Coding (bits 7-5 of the coding byte) | Value |
| ------------------------------------ | ----- |
| 000 Bits, 001 Bytes | The data bytes as one unsigned number |
| 010 String | Up to seven characters |
| 011 Integer | Signed, big endian, as many bytes as there are |
| 100 Normalized integer | The first data byte moves the decimal point (bit 7 set: to the left), then a signed big endian integer |
| 101 Single precision float | IEEE 754, four bytes, big endian |

Example: `0x88, 0x81, 0x00, 0xD7` is a normalized integer (0x88: coding 100, unit 1 = Celsius, sensor 0), decimal point one step left (0x81), value 215: 21.5.

## The buffer

The buffer has 16 lines (1-64, set in menuconfig) of the line width (register 10). It is saved in flash, so the texts stay after a restart. The first line is `VSCP New York` after the first start.

To write the buffer with registers:

1. Write the line to register 34 (0-15).
2. Write the position to register 35 (0 to line width - 1).
3. Write the character to register 36.

Repeat 2 and 3 for each character. Register 36 reads the character at line/position. A 0 ends the text of a line; the rest is shown as spaces.

## What is shown

### Static mode (register 18 = 0)

The display shows the buffer from the **buffer index** (register 32): with index 0 on a two line display, buffer lines 0 and 1; with index 4, lines 4 and 5. A line past the end of the buffer is blank. Change the index to show other texts, by a register write or with the decision matrix action *set display base index*.

### Round robin mode (register 18 = 1)

The buffer is shown one page at a time; a page is as many lines as the display has. On a two line display page 0 is buffer lines 0 and 1, page 1 is lines 2 and 3, and so on. Each page is shown for the round robin time (register 19, seconds). Pages where all lines are blank are skipped.

### Direct mode

[Write Display](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.display?id=type3), [Show Text](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.display?id=type32) and [Clear Display](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.display?id=type1) events write straight to the display. The text shown at that moment is kept, and the event changes the lines it is for. The display stays in direct mode until

- a [Show Display Buffer](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.display?id=type5) event,
- a write to register 18 (mode) or 32 (buffer index), or
- the decision matrix action *set display base index*.

Escapes work in direct text too.

## CLASS1.DISPLAY events

All events, except Set Display Buffer Parameter, have the index in byte 0, the zone in byte 1 and the subzone in byte 2. The zone must be the module zone (register 0) or 255. The subzone picks the **lines**: each line has a subzone (registers 1-4, by default line 0 = 0, line 1 = 1, line 2 = 2, line 3 = 3), and 255 is all lines. Give two lines the same subzone to write both with one event.

| Event | What the module does |
| ----- | -------------------- |
| [Clear Display (102, 1)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.display?id=type1) | Clears the lines (direct mode). With subzone 255 the cursor is also hidden. |
| [Position Cursor (102, 2)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.display?id=type2) | Shows a blinking cursor at row (byte 3) and column (byte 4). |
| [Write Display (102, 3)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.display?id=type3) | Writes bytes 3-7 to the lines at column index × 5 (direct mode). |
| [Write Display Buffer (102, 4)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.display?id=type4) | Writes bytes 3-7 at column index × 5 to the buffer lines that are on those display lines (the buffer index, or the round robin page). Not saved. With the character matrix subzone: custom characters, see below. |
| [Show Display Buffer (102, 5)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.display?id=type5) | Shows the buffer again (leaves direct mode) and hides the cursor. |
| [Set Display Buffer Parameter (102, 6)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.display?id=type6) | Stores bytes 1-7 (coding byte and data) in the parameter in byte 0. No zone: parameter numbers are for the whole system. |
| [Show Text (102, 32)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.display?id=type32) | As Write Display. |
| [Set LED (102, 48)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.display?id=type48) | Sets LED 0 or 1 (byte 0). See [Buttons and LEDs](./buttons-leds.md). |

Text longer than five characters is sent in several events with the index 0, 1, 2 ... **An event with fewer than five characters (or a 0) ends the text**: the rest of the line is cleared. If the text is a multiple of five characters long, send one more event with no characters to clear the rest of the line.

## Custom characters

The HD44780 has eight characters you can design (5 × 8 dots). They are shown for the character codes 8-15 (and 0-7, but 0 ends a line in the buffer), so put byte 8 in a text for custom character 0.

Write the character data with Write Display Buffer events to the **character matrix subzone** (register 9, default 4). The data is 64 bytes, eight rows for each character (row 0 at the top, bit 4 the left dot), five bytes for each event: index 0 is bytes 0-4, index 1 bytes 5-9 and so on (index 12 is the last, bytes 60-63). The characters are not saved.

Example: a degree sign as custom character 0 (rows 0x0C, 0x12, 0x12, 0x0C, 0, 0, 0, 0), with the module in zone 0:

```
send 0,102,4,0,,0,-,0,0,4,0x0C,0x12,0x12,0x0C,0x00
send 0,102,4,0,,0,-,1,0,4,0x00,0x00,0x00
```

[filename](./bottom-copyright.md ':include')
