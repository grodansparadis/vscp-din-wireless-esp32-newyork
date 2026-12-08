# New York LCD display module for the ESP32

**Document version:** ${/var/document-version} - ${/var/creation-time}
[HISTORY](./history.md)

New York is a general text display node. It shows text on any character LCD that uses the Hitachi HD44780 controller, from one line up to four lines, and handles four buttons and two LEDs.

- The text is kept in **buffer lines** in the module. A line can hold **escapes** that are replaced by live values when the line is shown, for example `Temp %rn23 C`.
- `%r` escapes show **display registers**. The **decision matrix** stores measurement events from other nodes in them, so the display always shows the last temperature, humidity or any other measurement.
- `%p` escapes show **display parameters**, set by a server or another node with [CLASS1.DISPLAY, Set Display Buffer Parameter](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.display?id=type6).
- The display shows the buffer from a **buffer index**, or **page by page (round robin)**, or text written straight to it with [CLASS1.DISPLAY](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.display) events. Each line has **its own subzone**.
- **Four buttons** send On/Off events, and **two LEDs** can be set on, off or blinking.

This is the ESP32 version of the [CAN4VSCP New York LCD display node](https://github.com/grodansparadis/can4vscp-newyork-lcd-display-controller). It has the same registers, events and decision matrix as the New York specification (see [the differences](./differences.md)). The module talks VSCP over one of two transports:

| Transport | VSCP level | How |
| --------- | ---------- | --- |
| **CAN** | Level I | On a CAN4VSCP bus at 125 kbit/s, like all CAN4VSCP modules. The module gets its nickname by nickname discovery. |
| **Wi-Fi** | Level II | VSCP link protocol (TCP/IP), UDP, multicast and MQTT, all at the same time. |

You choose the transport in a register, with the init button, or when you build the firmware. See [Transports](./transports.md).

* [Repository for the module](https://github.com/grodansparadis/vscp-din-wireless-esp32-newyork)
  * This manual is available [here](https://grodansparadis.github.io/vscp-din-wireless-esp32-newyork/)
  * Firmware source is in the [firmware](https://github.com/grodansparadis/vscp-din-wireless-esp32-newyork/tree/main/firmware) folder
  * [MDF for the module](https://github.com/grodansparadis/vscp-din-wireless-esp32-newyork/tree/main/mdf)

## The raw facts

| Parameter | Value |
| --------- | ----- |
| Hardware | ESP32-S3-WROOM-1. The firmware also runs on the ESP32, the ESP32-C3 and other ESP32 chips with a TWAI (CAN) controller |
| Firmware version | 1.0.0 |
| Supply voltage | +9 to +28 V DC |
| Display | HD44780 compatible character LCD, 8-40 characters, 1-4 lines, at most 80 characters (16x2 by default). 4-bit parallel or I2C (PCF8574 backpack) |
| Buffer | 16 lines (1-64 in menuconfig), saved in flash |
| Values | 32 display registers (`%r`), 32 display parameters (`%p`) |
| Buttons | Four inputs, active low or high, On/Off events |
| LEDs | Two outputs: off, on or blinking |
| CAN | CAN4VSCP, 125 kbit/s, 29-bit identifiers, VSCP Level I |
| Wi-Fi | 2.4 GHz, VSCP Level II: link protocol (port 9598), UDP (port 33333), multicast (224.0.23.158:44444), MQTT |
| Decision matrix | Seven rows (Level I format) at register 72 |

## VSCP

![VSCP logo](./images/logo_100.png)

VSCP is a free and open automation protocol for IoT and m2m devices. Visit [the VSCP site](https://www.vscp.org) for more information.

**VSCP is free.** Placed in the **public domain**. Free to use. Free to change. Free to do whatever you want to do with it. VSCP is not owned by anyone. VSCP will stay free and gratis forever.

The specification for the VSCP protocol is [here](https://grodansparadis.github.io/vscp-doc-spec/#/).

VSCP documentation for various parts can be found [here](https://docs.vscp.org/).

If you use VSCP please consider contributing resources or time to the project ([https://github.com/sponsors/grodansparadis](https://github.com/sponsors/grodansparadis)).

## Buy a module

<img src="./images/grodan_logo.png" alt="Grodans Paradis AB" width="200"/>

Ready made modules can be bought from [Grodans Paradis AB](https://www.grodansparadis.com).

## Document license

This document is licensed under [Creative Commons BY 4.0](https://creativecommons.org/licenses/by/4.0/) and can be freely copied, redistributed, remixed, transformed, built upon as long as you give credits to the author.

[filename](./bottom-copyright.md ':include')
