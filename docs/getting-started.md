# Getting started

## You need

- The New York board, or an ESP32-S3 (or ESP32) DevKit with an HD44780 character LCD (16x2 by default), and a CAN transceiver (CAN) or not (Wi-Fi only). Buttons and LEDs are optional.
- A +9 to +28 V DC power source. On a CAN4VSCP bus the module is powered over the bus. A DevKit on the bench can be powered over USB; the LCD needs 5 V (see [Hardware](./hardware.md)).
- For CAN: at least one more CAN4VSCP node or a CAN interface on the bus, for example a [Frankfurt](https://github.com/grodansparadis/can4vscp-frankfurt-wifi) gateway or a USB CAN adapter. A single node can not talk by itself on a CAN bus.
- For Wi-Fi: a 2.4 GHz Wi-Fi network.
- A computer with [VSCP Works](https://github.com/grodansparadis/vscp-works-qt), the VSCP daemon or just `telnet`/`nc` (Wi-Fi).

## First start

1. [Build and flash the firmware](./firmware.md). Set the display size, and the Wi-Fi network if you want to use Wi-Fi.
2. Power the module. The display shows `VSCP New York` on the first line. Turn the contrast potentiometer until the text is clear. The status LED shows what the module does:

   | LED | CAN | Wi-Fi |
   | --- | --- | ----- |
   | Fast blink (100 ms) | Looking for a nickname | |
   | Slow blink (500 ms) | | Connecting to the Wi-Fi network |
   | On | Running | Connected |
   | Very fast blink (50 ms) | Init button held more than 10 s: release to change transport | same |

3. On **CAN** the module starts with nickname discovery the first time, as all CAN4VSCP modules. It keeps the nickname it gets.
4. On **Wi-Fi** the serial monitor shows the IP address, and the module answers on port 9598 (VSCP link protocol).

After the first start the zone is 0, line 0 has subzone 0, line 1 subzone 1 (and lines 2 and 3 subzone 2 and 3), the display shows the buffer from line 0, and the decision matrix is empty.

## Try it over Wi-Fi

```
$ telnet 192.168.1.50 9598
Welcome to the VSCP New York LCD display module (ESP32)
...
+OK
user vscp
+OK - User name accepted, password please
pass secret
+OK - Ready to work.
```

### Write text on the display

Send a [CLASS1.DISPLAY, Write Display](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.display?id=type3) (102, 3) to zone 0, subzone 1 (line 1). Byte 0 is the index (0 for the first five characters), then zone, subzone and up to five characters:

```
send 0,102,3,0,,0,-,0,0,1,0x48,0x65,0x6C,0x6C,0x6F
+OK - Success.
```

`Hello` is on line 1. An event with fewer than five characters ends the text and clears the rest of the line, so send one more, with no characters, at index 1:

```
send 0,102,3,0,,0,-,1,0,1
```

### Show a live temperature

Put `Temp %rn0 C` in buffer line 1 with [Write Display Buffer](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.display?id=type4) (102, 4) events, five characters at a time (index 0, 1, 2), and show the buffer with [Show Display Buffer](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.display?id=type5) (102, 5):

```
send 0,102,4,0,,0,-,0,0,1,0x54,0x65,0x6D,0x70,0x20
send 0,102,4,0,,0,-,1,0,1,0x25,0x72,0x6E,0x30,0x20
send 0,102,4,0,,0,-,2,0,1,0x43
send 0,102,5,0,,0,-,0,0,255
```

Line 1 shows `Temp -- C`: display register 0 has no value yet. Set row 1 of the decision matrix (registers 72-79) to store CLASS1.MEASUREMENT, Temperature (10, 6) events in display register 0. The module answers register writes to nickname 0x10 on Wi-Fi:

```
send 0,0,11,0,,0,-,0x10,72,0
send 0,0,11,0,,0,-,0x10,73,0x80
send 0,0,11,0,,0,-,0x10,74,0xff
send 0,0,11,0,,0,-,0x10,75,10
send 0,0,11,0,,0,-,0x10,76,0xff
send 0,0,11,0,,0,-,0x10,77,6
send 0,0,11,0,,0,-,0x10,78,1
send 0,0,11,0,,0,-,0x10,79,0
```

Row flags 0x80 = enabled. Action 1 stores the measurement in the display register in the parameter (0). Now send a temperature, 21.5 °C as a normalized integer (coding 0x88, decimal point one step left, 215):

```
send 0,10,6,0,,0,-,0x88,0x81,0x00,0xD7
```

and the display shows `Temp 21.5 C`. Every new temperature event updates it. See [The display](./display.md) for all escapes and [Decision matrix](./decisionmatrix.md) for the actions.

> Text written with events is not saved. To keep a text after a restart, write it to the buffer through registers 34-36, for example with VSCP Works. See [Registers](./registers.md).

## Try it on CAN

Use VSCP Works with a CAN interface (or a Frankfurt gateway). *Scan* finds the module and loads the [MDF](https://github.com/grodansparadis/vscp-din-wireless-esp32-newyork/tree/main/mdf), so registers can be read and set by name. The node is a normal CAN4VSCP Level I node; the events above work the same on CAN.

## Change the transport

Hold the init button for more than ten seconds (the LED blinks very fast) and release it. The module saves the other transport and restarts. Or write 0 (CAN) or 1 (Wi-Fi) to register 66 and restart the module. See [Transports](./transports.md).

[filename](./bottom-copyright.md ':include')
