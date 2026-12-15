# vscp-din-wireless-esp32-newyork

[![Build](https://github.com/grodansparadis/vscp-din-wireless-esp32-newyork/actions/workflows/build.yml/badge.svg)](https://github.com/grodansparadis/vscp-din-wireless-esp32-newyork/actions/workflows/build.yml)

The New York LCD display module: the [CAN4VSCP New York](https://github.com/grodansparadis/can4vscp-newyork-lcd-display-controller) on an ESP32-S3, with CAN **or** Wi-Fi.

New York is a general text display node for HD44780 character LCDs (one to four lines), with four buttons and two LEDs. Text lines are kept in a buffer and can hold escapes (`%rn23`, `%pn1` ...) that show live values: display registers filled from measurement events by the decision matrix, and display parameters set with CLASS1.DISPLAY events. The display shows the buffer from an index or page by page (round robin), and CLASS1.DISPLAY events write to it directly; each line has its own subzone. It has the same registers, events and decision matrix as the CAN4VSCP New York.

The transport is selectable (register, init button or menuconfig):

- **CAN** - a VSCP Level I node on a CAN4VSCP bus (125 kbit/s, nickname discovery)
- **Wi-Fi** - a VSCP Level II node: VSCP link protocol (TCP/IP), UDP, multicast and MQTT

## Documentation

* [User manual](https://grodansparadis.github.io/vscp-din-wireless-esp32-newyork/) (the `docs` folder, made with [docsify](https://docsify.js.org))

## Project files

| Folder | |
| ------ | - |
| `firmware` | ESP-IDF (6.0 or later) firmware. See [Building and flashing](docs/firmware.md) |
| `mdf` | Module Description File, `newyork_esp32.xml` |
| `docs` | User manual (docsify) |

## Quick start

```bash
cd firmware
cp sdkconfig.defaults.local.example sdkconfig.defaults.local   # Wi-Fi: set SSID and password
idf.py set-target esp32s3
idf.py menuconfig    # VSCP New York LCD display module -> Display: size and LCD interface
idf.py build flash monitor
```

To view the manual locally: `npx docsify-cli serve docs`.

Part of the [VSCP Project](https://www.vscp.org).

Copyright 2012-2026 (C) Åke Hedman, [Grodans Paradis AB](https://www.grodansparadis.com).
Licensed under the MIT License. See the LICENSE file.

## Manual as PDF

The whole manual is available as a PDF:
[vscp-din-wireless-esp32-newyork.pdf](https://github.com/grodansparadis/vscp-din-wireless-esp32-newyork/releases/download/docs-latest/vscp-din-wireless-esp32-newyork.pdf) (latest, made from the docs on main).
Every release includes the PDF manual of its own version, made by the
**PDF manual** workflow; see [docs/tools/README.md](docs/tools/README.md).
