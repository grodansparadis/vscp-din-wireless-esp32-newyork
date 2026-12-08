# Buttons and LEDs

## Buttons

The module has four button inputs, 0-3. Use them for a small user interface next to the display: page through texts, acknowledge an alarm, turn on a light.

| Register | Description | Default |
| -------- | ----------- | ------- |
| 13 | Button state, bit 0-3. 1 = the button is active (pressed). Read only. | |
| 14 | Active level, bit 0-3. 0 = active when low, 1 = active when high. | 0 |
| 15 | Events, see below. | 0xFF |

### Active level

With the bit in register 14 cleared, a button is active when its input is **low**: connect the button between the pin and GND. The internal pull-up holds the input high when the button is not pressed. With the bit set, the button is active when the input is **high**: connect it between the pin and 3.3 V, and the internal pull-down is used instead. See [Hardware](./hardware.md).

The inputs are read every 5 ms and a change must be stable for 20 ms, so contact bounce does not give extra events.

### Events

| Bit of register 15 | Event |
| ------------------ | ----- |
| 0 | On when button 0 goes from inactive to active |
| 1 | Off when button 0 goes from active to inactive |
| 2 | On when button 1 goes from inactive to active |
| 3 | Off when button 1 goes from active to inactive |
| 4 | On when button 2 goes from inactive to active |
| 5 | Off when button 2 goes from active to inactive |
| 6 | On when button 3 goes from inactive to active |
| 7 | Off when button 3 goes from active to inactive |

The events are [CLASS1.INFORMATION, On (20, 3)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.information?id=type3) and [Off (20, 4)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.information?id=type4) with the button (0-3) in byte 0, the module zone (register 0) in byte 1 and the subzone of line 0 (register 1) in byte 2. See [Events](./events.md).

The module does not act on its own buttons. Use the events in other nodes' decision matrices, or in this module's own: on CAN a node does not receive the events it sends, so let another node (or a server) answer with a display event.

## LEDs

Two LED outputs, 0 and 1.

| Register | Description |
| -------- | ----------- |
| 16 | LED 0 in bit 0-1, LED 1 in bit 2-3 |

| Value | LED |
| ----- | --- |
| 0 | Off |
| 1 | On |
| 2 | Blinking |
| 3 | Off (not defined) |

The LED state is not saved; both LEDs are off after a restart.

### Set LED event

[CLASS1.DISPLAY, Set LED (102, 48)](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.display?id=type48) sets an LED from another node:

| Byte | Content |
| ---- | ------- |
| 0 | LED, 0 or 1 |
| 1 | Zone: the module zone, or 255 |
| 2 | Subzone: the subzone of one of the lines, or 255 |
| 3 | 0 = off, 1 = on, 2 = blink |
| 4, 5 | Optional: time on when blinking, milliseconds (MSB first) |
| 6, 7 | Optional: time off when blinking, milliseconds (MSB first) |

Without bytes 4-7 the LED blinks with the times it had (500 ms on, 500 ms off after a start). Zero for a time means 500 ms. The event changes register 16.

[filename](./bottom-copyright.md ':include')
