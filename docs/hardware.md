# Hardware

## Most current information

You find the most current information about the module in its repository <https://github.com/grodansparadis/vscp-din-wireless-esp32-newyork>.

> The New York board for the ESP32-S3 is to be designed. Until it is ready the firmware runs on an ESP32-S3 (or ESP32) DevKit with a character LCD, a few push buttons and LEDs, and a 3.3 V CAN transceiver such as the SN65HVD230/232.

## The board

The board is planned to have

- an ESP32-S3-WROOM-1 module (native USB for flashing and the log)
- a 3.3 V CAN transceiver with a bus protector and a 120 Ω terminator on a jumper
- a switching regulator for +9 to +28 V in, so the module can be powered over the CAN4VSCP bus, and a 5 V supply for the LCD
- a connector for an HD44780 character LCD (parallel and I2C), with a contrast potentiometer
- four button inputs and two LED outputs on a terminal block
- a status LED, a power LED and an init button

## GPIO use

These are the defaults in the firmware (`idf.py menuconfig` → *VSCP New York LCD display module* → *Display* and *Board*). Every pin can be changed there; a button or LED that is not used is set to -1.

| Use | ESP32-S3 (default) | ESP32 | ESP32-C3 |
| --- | ------------------ | ----- | -------- |
| LCD RS (parallel) | GPIO4 | GPIO19 | |
| LCD E (parallel) | GPIO5 | GPIO23 | |
| LCD D4 (parallel) | GPIO6 | GPIO18 | |
| LCD D5 (parallel) | GPIO7 | GPIO17 | |
| LCD D6 (parallel) | GPIO15 | GPIO16 | |
| LCD D7 (parallel) | GPIO16 | GPIO15 | |
| LCD SDA (I2C) | GPIO8 | GPIO13 | GPIO4 |
| LCD SCL (I2C) | GPIO9 | GPIO14 | GPIO5 |
| Button 0 | GPIO12 | GPIO26 | GPIO0 |
| Button 1 | GPIO13 | GPIO27 | GPIO1 |
| Button 2 | GPIO14 | GPIO32 | GPIO3 |
| Button 3 | GPIO21 | GPIO33 | GPIO10 |
| LED 0 | GPIO17 | GPIO25 | GPIO6 |
| LED 1 | GPIO18 | GPIO4 | not used |
| Status LED (lit when high) | GPIO2 | GPIO2 | GPIO7 |
| Init button (low when pressed) | GPIO0 | GPIO0 | GPIO9 |
| CAN TX (transceiver D) | GPIO10 | GPIO21 | GPIO21 (UART0 TX) |
| CAN RX (transceiver R) | GPIO11 | GPIO22 | GPIO20 (UART0 RX) |
| USB D-/D+ (flashing, log) | GPIO19/20 | | GPIO18/19 |

The parallel LCD pins are used when the LCD interface is *4-bit parallel* (default), the I2C pins when it is *I2C*.

### ESP32-S3

The pin choice keeps away from the strapping pins that matter (GPIO3, 45, 46), the USB pins (19, 20), UART0 (43, 44), the pins the flash and PSRAM use (26-37) and GPIO38/48 (the RGB LED on the DevKits). GPIO0 is the boot strapping pin: holding the init button while the module is reset starts the ROM download mode, as the BOOT button on the DevKits.

### ESP32

The parallel LCD pins are those of the common *ESP32 + 16x2 LCD* wiring (RS GPIO19, E GPIO23, D4-D7 GPIO18, 17, 16, 15). GPIO16 and 17 are used by the PSRAM on WROVER modules: use a WROOM module or move D5/D6. GPIO34-39 are input only and have no internal pull-up or pull-down; a button on them needs an external resistor. GPIO0, 2 and 15 are strapping pins.

### ESP32-C3

- CAN uses the UART0 pins, so the log is on the USB serial/JTAG port only (`sdkconfig.defaults.esp32c3`).
- The C3 has too few pins for a parallel LCD next to the buttons, LEDs and CAN, so the I2C LCD is the default for this target.
- GPIO2, GPIO8 and GPIO9 are strapping pins and are not used for buttons or LEDs (LED 1 is off by default). The init button is GPIO9, the BOOT button on the C3 DevKits: holding it at reset starts the ROM download mode.

## The LCD

Any character LCD with an HD44780 (or compatible: KS0066, ST7066, SPLC780 ...) controller works: 8 to 40 characters on a line, one to four lines, at most 80 characters, as one controller handles. Set the size in menuconfig (*Display*). The 4x40 displays, which have two controllers, are not supported.

The module only writes to the LCD (RW is tied to GND), in 4-bit mode.

### 4-bit parallel

| LCD pin | Use | Connect to |
| ------- | --- | ---------- |
| 1 VSS | Ground | GND |
| 2 VDD | Supply | +5 V |
| 3 V0 | Contrast | Wiper of a 10 kΩ potentiometer between +5 V and GND |
| 4 RS | Register select | RS GPIO |
| 5 RW | Read/write | GND |
| 6 E | Enable | E GPIO |
| 7-10 D0-D3 | | Not connected |
| 11-14 D4-D7 | Data | D4-D7 GPIOs |
| 15 A | Backlight + | +5 V (through a resistor if the display has none) |
| 16 K | Backlight - | GND |

Most 5 V HD44780 displays take the 3.3 V levels from the ESP32 as high. Because RW is on GND the display never drives the data lines, so no 5 V reaches the ESP32 pins. If a display does not react, use a 3.3 V display or a level shifter.

### I2C (PCF8574 backpack)

The common I2C backpacks (PCF8574T at address 0x27, PCF8574AT at 0x3F; set it in menuconfig) are wired P0 = RS, P1 = RW, P2 = E, P3 = backlight, P4-P7 = D4-D7, and the firmware uses that wiring. The backlight is on. Connect the backpack to +5 V, GND, SDA and SCL.

The backpacks have 4.7 kΩ or 10 kΩ pull-up resistors from SDA and SCL to their supply. Powered with 5 V they pull the ESP32 pins to 5 V, which the ESP32 is not rated for. Remove the pull-ups on the backpack (and rely on the internal pull-ups of the ESP32, or fit 4.7 kΩ to 3.3 V), or use an I2C level shifter.

## Buttons

Four button inputs. In the default setting (register 14 = 0) a button is **active when low**: connect it between the pin and GND; the internal pull-up is on. A bit set in register 14 makes that button **active when high**: connect it between the pin and 3.3 V; the internal pull-down is on. See [Buttons and LEDs](./buttons-leds.md).

## LEDs

Two LED outputs, 3.3 V logic: connect an LED with a series resistor (330 Ω to 1 kΩ) to GND. The outputs are high when the LED is lit; clear *LED 0/1 are lit when the GPIO is high* in menuconfig for LEDs connected to 3.3 V instead.

## Connectors

### CAN and power

| Pin | Use |
| --- | --- |
| 1 | GND |
| 2 | CANL |
| 3 | CANH |
| 4 | +9 to +28 V DC |

See [Connecting to a CAN4VSCP bus](./connecting.md) for the bus cabling.

### USB

The ESP32-S3 and ESP32-C3 have a USB serial/JTAG port on the module. It is used to flash the firmware and to see the log.

### Terminator

Put a jumper on the terminator header to connect the 120 Ω terminator between CANH and CANL, when the module is at one end of the bus.

[filename](./bottom-copyright.md ':include')
