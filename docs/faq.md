# FAQ - Frequently Asked Questions

**The display is blank or shows a row of blocks.**
Turn the contrast potentiometer. A row of blocks on the first line means the LCD has power but was not set up: check the wiring (RS, E, D4-D7 or SDA/SCL) against the pins in menuconfig. With I2C, the log says `No PCF8574 at I2C address 0x27` if the backpack does not answer; try 0x3F.

**The display shows garbage or half of the characters are wrong.**
A data line (D4-D7) is swapped or not connected, or the 5 V LCD does not take the 3.3 V levels. See [Hardware](./hardware.md#the-lcd).

**Only half of a four line display works.**
Set the number of lines in menuconfig. A 4x40 display has two controllers and is not supported.

**An escape shows `--`.**
The display register or parameter has no value yet. Check the decision matrix row (enabled, class 10, the right type) and that the measurement event reaches the module.

**An escape shows `??`.**
The index is 32 or more. There are 32 display registers (0-31) and 32 parameters.

**The end of my text is missing.**
A buffer line is as wide as the display, and the escapes take their full length in it (`%rn23` is five characters). Shorten the text, or use the type-less form (`%r23`).

**Text I sent with events is gone after a restart.**
Text written with events is not saved. Write lasting text to the buffer through registers 34-36.

**The LED keeps blinking fast on CAN.**
The module is looking for a nickname and gets no answer. Check that there is at least one more node on the bus, that the bus is terminated at both ends, and CANH/CANL.

**The status LED blinks slowly.**
The transport is Wi-Fi and the module can not connect. Check the SSID and password in the firmware. To go back to CAN, hold the init button for more than ten seconds.

**A button sends no events.**
Check register 15 (the On and Off bits of the button), register 14 (active level) and the wiring: with the default settings a button connects the pin to GND. Read register 13 to see the state the module reads.

**Can I use both CAN and Wi-Fi at the same time?**
No, one transport at a time. To bridge a CAN4VSCP bus to Wi-Fi use a gateway such as the [Frankfurt Wi-Fi](https://github.com/grodansparadis/can4vscp-frankfurt-wifi).

**How do I update the firmware?**
Over USB or serial with `idf.py flash`. See [Building and flashing](./firmware.md).

[filename](./bottom-copyright.md ':include')
