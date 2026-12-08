# Building and flashing the firmware

The firmware is an [ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/get-started/) project in the `firmware` folder. It needs ESP-IDF 6.0 or later. The VSCP code ([vscp-firmware](https://github.com/grodansparadis/vscp-firmware)) is fetched when the project is configured, and the MQTT client and cJSON come from the ESP component registry.

## Build

```bash
git clone https://github.com/grodansparadis/vscp-din-wireless-esp32-newyork.git
cd vscp-din-wireless-esp32-newyork/firmware
cp sdkconfig.defaults.local.example sdkconfig.defaults.local   # Wi-Fi only: set SSID and password
idf.py set-target esp32s3        # or esp32, esp32c3, esp32c6 ...
idf.py build
```

`sdkconfig.defaults.local` is not committed, so the Wi-Fi password stays on your computer. When you change it, delete `sdkconfig` (or run `idf.py reconfigure`) so the new values are used.

For a local checkout of vscp-firmware use

```bash
idf.py -DFETCHCONTENT_SOURCE_DIR_VSCP_FIRMWARE=/path/to/vscp-firmware build
```

### Targets

The GPIO defaults change with the target (see [Hardware](./hardware.md)):

| Target | Defaults |
| ------ | -------- |
| `esp32s3` | The New York ESP32-S3 board. LCD (parallel or I2C), buttons, LEDs, status LED, init button and CAN on their own pins. The log is on UART0 and on the USB serial/JTAG port. |
| `esp32` | Free pins on an ESP32 DevKit (ESP32-WROOM-32). Flash and log over the USB-UART chip on the DevKit. |
| `esp32c3` | An ESP32-C3 DevKit with an I2C LCD. CAN is on the UART0 pins, so the log is on the USB serial/JTAG port only (`sdkconfig.defaults.esp32c3`). |

## Flash

Connect the USB port and run

```bash
idf.py -p /dev/ttyACM0 flash monitor
```

The monitor shows what the module does:

```
I (312) main: New York display module, transport CAN
I (322) can: CAN4VSCP at 125 kbit/s, TX GPIO10 RX GPIO11
I (372) lcd: 16x2 LCD, 4-bit parallel
I (382) newyork: VSCP Level I (CAN) node, nickname 0xffff
```

or, on Wi-Fi,

```
I (312) main: New York display module, transport Wi-Fi
I (1890) main: Got IP address 192.168.1.50
I (1900) link: VSCP link protocol server on port 9598
I (1900) udp: UDP: port 33333, events to 255.255.255.255
I (1900) udp: Multicast: group 224.0.23.158 port 44444
```

The module has no VSCP bootloader (the standard register for the bootloader algorithm reads 0xFF). Update the firmware over USB or serial as above.

## Settings (menuconfig)

`idf.py menuconfig` → **VSCP New York LCD display module**:

| Setting | Default | |
| ------- | ------- | - |
| Transport on first start | CAN | Used when the module starts with an empty flash. After that the transport is in register 66 |
| MDF URL | `eurosource.se/newyork_esp32.xml` | Max 32 characters, without `http://` |
| Display | 16x2, 16 buffer lines, 4-bit parallel | Characters on a line (8-40), lines (1-4), buffer lines (1-64), LCD interface (4-bit parallel or I2C with a PCF8574) and its pins. See [Hardware](./hardware.md) |
| Board | Pins for the target | GPIO for each button and LED (-1 = not used), LED polarity, the status LED (-1 = none), the init button and CAN. See [Hardware](./hardware.md) |
| Wi-Fi | | SSID, password, and the nickname used for CLASS1.PROTOCOL register access over Wi-Fi (0x10) |
| VSCP link protocol | On, port 9598, user `vscp`, password `secret`, 3 clients | |
| UDP | On, port 33333, to 255.255.255.255 | |
| Multicast | On, 224.0.23.158 port 44444, TTL 1 | |
| MQTT | Off | Broker URI, user, password, publish topic `vscp/{guid}/{class}/{type}`, subscribe topic `vscp/{guid}/in` |
| Time | SNTP from pool.ntp.org | Timestamps in events (Wi-Fi) |

Both transports are always in the firmware; the settings for the one not in use are just not used.

> **Security.** Change the link protocol password before the module goes on a network you share with others: anyone who can log in can change the registers and what the display shows. UDP and multicast have no login at all: any host on the local network can send events to the module, including display events and register writes. On a network you do not trust, turn UDP and multicast off in menuconfig and use the link protocol or MQTT (with a broker that needs a login).

## Erase the settings

The saved registers and the buffer are kept in flash (NVS). A firmware built with another line width or number of buffer lines starts with the default buffer, as the old one does not fit. To start over with the defaults and the transport chosen in menuconfig:

```bash
idf.py -p /dev/ttyACM0 erase-flash flash
```

Restoring the defaults with VSCP (the GUID reset sequence, or *drop nickname* with the restore flag) resets the registers and the buffer (the first line shows `VSCP New York` again), clears the display registers and parameters and turns the LEDs off, but keeps the transport. The nickname is kept by the GUID reset sequence; *drop nickname* drops it, as its name says, unless its keep-nickname flag is set.

## Host test

The register, display, button, LED and decision matrix code can be tested on a PC, without a module. `firmware/test/host` builds `newyork.c` with the vscp-firmware code and stubs for ESP-IDF. It needs CMake and gcc or clang; run it in a shell where ESP-IDF is not activated:

```bash
cd firmware/test/host
cmake -S . -B build && cmake --build build && ctest --test-dir build --output-on-failure
```

[filename](./bottom-copyright.md ':include')
