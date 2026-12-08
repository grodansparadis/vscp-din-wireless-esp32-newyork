# Connecting to a CAN4VSCP bus

When the transport is CAN, the module is a node on a CAN4VSCP bus. Remember
that a CAN bus needs at least two nodes: a single node can not talk by
itself. Use another CAN4VSCP module, a CAN interface or a gateway (for
example a [Frankfurt](https://github.com/grodansparadis/can4vscp-frankfurt-wifi)).

## Cable length

CAN4VSCP always communicate with 125kbps. This means that if you use a
good quality cable it can be up to a maximum of 500 meters using
AWG24 or similar (CAT5) . Actual length depend on the environment
and other parameters. Drops with a maximum length of 24 meters can be
taken from this cable and the sum of all drops must not exceed a total
of 120 meters.

![](./images/bus_drops.jpg)

CAN4VSCP bus with drops and terminations

## Termination

The CAN4VSCP bus, as all CAN based networks, should be terminated with a
120 ohms resistor between CANH and CANL at both ends of the cable.

![](./images/can_bus.png)

If you use CAT5 this termination should be placed between the blue -
blue/white cables at both end of your bus.

The board has a jumper for an on-board terminator. Put the jumper on when the module is at one end of the bus.

**Why is terminators required?**

Terminators are needed to cancel signal echos in the cable. In short you
get less noise in the cable if you use them. It is recommended to use
them even if at 125 kbit it is possible that your bus will work anyway
as CAN is pretty forgiving at this transmission speed.

## Power the module

On a CAN4VSCP bus the module is normally powered over the bus, on the
CAN and power connector (pin 4 +9 to +28 V DC, pin 1 GND). CANH is pin 3
and CANL pin 2. See [Hardware](./hardware.md).

A module that uses Wi-Fi only needs power on the same connector; CANH and
CANL are then not used.

## RJ-11/12/45 pin-out of the bus

The CAN4VSCP bus normally uses CAT5 or better twisted pair cable. The
important thing is that CANH and CANL use a twisted pair.

| Pin   | Use        | RJ-11 | RJ-12 | RJ-45 | Patch Cable wire color T568B |
| ----- | ---------- | ----- | ----- | ----- | ---------------------------- |
| 1     | +9-28V DC |       |       | RJ-45 | Orange/White                 |
| 2 1   | +9-28V DC |       | RJ-12 | RJ-45 | Orange                       |
| 3 2 1 | +9-28V DC | RJ-11 | RJ-12 | RJ-45 | Green/White                  |
| 4 3 2 | CANH       | RJ-11 | RJ-12 | RJ-45 | Blue                         |
| 5 4 3 | CANL       | RJ-11 | RJ-12 | RJ-45 | Blue/White                   |
| 6 5 4 | GND        | RJ-11 | RJ-12 | RJ-45 | Green                        |
| 7 6   | GND        |       | RJ-12 | RJ-45 | Brown/White                  |
| 8     | GND        |       |       | RJ-45 | Brown                        |

![RJ-11/12/45 pin-out](./images/rj45.jpg)

## Best practice

Even if it is possible to have cable lengths up to 500 meters it is
better to stay at shorter distances to have some margins. Here are some
guidelines for a reliable set up

  - Total cable length of 300m, stub cables count double their length in
    that total.
  - Nodes count as 6m in that total. 
  - Never less than 30cm of cable between nodes, nor between a stub
    connection and a node. 
  - No more than 50 nodes connected.

Following this best practice you will have a setup that will work
reliable even in harsh environments.

  
[filename](./bottom-copyright.md ':include')
