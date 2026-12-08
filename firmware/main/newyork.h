/*
  newyork.h - VSCP New York LCD display module for the ESP32

  A general text display node for HD44780 character LCDs (one to four
  lines), with four buttons and two LEDs. Text is kept in buffer lines that
  can hold escapes (%rn23, %pn1 ...) which show values from display
  registers (filled from measurement events by the decision matrix) and
  display parameters (set with CLASS1.DISPLAY, Type=6). The display shows
  the buffer from an index or page by page (round robin), and is also
  written directly with CLASS1.DISPLAY events. Register map, events and
  decision matrix are those of the CAN4VSCP New York LCD display node
  (https://github.com/grodansparadis/can4vscp-newyork-lcd-display-controller).

  The node talks VSCP over one of two transports, selected in register 66,
  with the init button or in menuconfig:

    CAN   - Level I node on a CAN4VSCP bus (125 kbit/s, nickname discovery)
    Wi-Fi - Level II node: VSCP link protocol, UDP, multicast and MQTT

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2012-2026 Ake Hedman, the VSCP project <info@vscp.org>
*/

#ifndef _NEWYORK_H_
#define _NEWYORK_H_

#include <stdint.h>

#include <vscp.h>
#include <vscp-firmware-helper.h>

#include <sdkconfig.h>

#define NEWYORK_COLS          CONFIG_NEWYORK_LCD_COLUMNS
#define NEWYORK_LINES         CONFIG_NEWYORK_LCD_LINES
#define NEWYORK_BUFFER_LINES  CONFIG_NEWYORK_BUFFER_LINES
#define NEWYORK_MAX_LINES     4  // Lines with a subzone (registers 1-4)
#define NEWYORK_DISPLAY_REGS  32 // Display registers (%r escapes)
#define NEWYORK_PARAM_REGS    32 // Display parameters (%p escapes)
#define NEWYORK_VALUE_SIZE    8  // Bytes in a display register/parameter (coding + data)
#define NEWYORK_BUTTONS       4
#define NEWYORK_LEDS          2
#define NEWYORK_CHAR_MATRIX_W 5 // Character matrix width (5x8 dots)

// ---------------------------------------------------------------------------
//                           Registers (page 0)
// ---------------------------------------------------------------------------
// As on the CAN4VSCP New York. [P] = saved in flash. [R] = read only.

#define REG_ZONE             0  // Module zone [P]
#define REG_SUBZONE_LINE0    1  // Subzone of line 0-3 (1-4) [P]
#define REG_SUBZONE_MATRIX   9  // Subzone for character matrix (CGRAM) data [P]
#define REG_LINE_WIDTH       10 // Characters on a line [R]
#define REG_LINES            11 // Number of lines [R]
#define REG_MATRIX_WIDTH     12 // Character matrix width [R]
#define REG_BUTTON_STATE     13 // Button 0-3 state, bit 0-3, 1 = active [R]
#define REG_BUTTON_ACTIVE    14 // Button active level, bit 0-3: 0 = low, 1 = high [P]
#define REG_BUTTON_ENABLE    15 // Send On/Off for the buttons [P]
#define REG_LED_STATE        16 // LED0 bit 0-1, LED1 bit 2-3: 0 = off, 1 = on, 2 = blink
#define REG_WRITE_LOCK       17 // Write lock, not used by the module
#define REG_MODE             18 // 0 = static, 1 = round robin [P]
#define REG_RR_TIME          19 // Round robin time, seconds [P]
#define REG_BUFFER_INDEX     32 // First buffer line shown (static mode) [P]
#define REG_BUFFER_LINES     33 // Number of buffer lines [R]
#define REG_BUFFER_LINE      34 // Active buffer line
#define REG_BUFFER_POS       35 // Active buffer position
#define REG_BUFFER_DATA      36 // Character at line/pos [P (the buffer)]
#define REG_DISPLAY_REGS     37 // Number of display registers [R]
#define REG_DISPLAY_REG      38 // Active display register
#define REG_DISPLAY_INDEX    39 // Index in the active display register (0-7)
#define REG_PARAM_REGS       40 // Number of parameter registers [R]
#define REG_PARAM_REG        41 // Active parameter register
#define REG_PARAM_INDEX      42 // Index in the active parameter register (0-7)
// Added for the ESP32 (not used on the CAN4VSCP New York)
#define REG_DISPLAY_DATA     43 // Byte at index of the active display register
#define REG_PARAM_DATA       44 // Byte at index of the active parameter register
#define REG_TRANSPORT        66 // 0 = CAN, 1 = Wi-Fi. Used after a restart [P]
#define REG_DM               72 // Decision matrix (72-127) [P]
#define REG_COUNT            128

// Decision matrix (Level I rows: oaddr, flags, class mask, class filter,
// type mask, type filter, action, action parameter)
#define NEWYORK_DM_ROWS     7
#define NEWYORK_DM_ROW_SIZE 8

// Display modes (register 18)
#define MODE_STATIC      0
#define MODE_ROUND_ROBIN 1

// LED states (register 16, two bits for each LED)
#define LED_OFF   0
#define LED_ON    1
#define LED_BLINK 2

// Transports (register 66)
#define NEWYORK_TRANSPORT_CAN  0
#define NEWYORK_TRANSPORT_WIFI 1

// Decision matrix actions
#define NEWYORK_ACTION_NOOP        0 // No operation
#define NEWYORK_ACTION_STORE_REG   1 // Store CLASS1.MEASUREMENT data in display register <param>
#define NEWYORK_ACTION_STORE_PARAM 2 // Store CLASS1.MEASUREMENT data in parameter <param>
#define NEWYORK_ACTION_SET_INDEX   3 // Set the buffer index (register 32) to <param>

// Defaults
#define DEFAULT_RR_TIME      5   // Seconds
#define DEFAULT_LED_BLINK_MS 500 // On and off time when blinking

// Init button
#define NEWYORK_BUTTON_NICKNAME_MS  2500  // Hold this long: new nickname (CAN)
#define NEWYORK_BUTTON_TRANSPORT_MS 10000 // Hold this long: change transport and restart

// Registers are saved this long after the last change
#define NEWYORK_SAVE_DELAY_MS 1000u

// ---------------------------------------------------------------------------
//                                VSCP core
// ---------------------------------------------------------------------------

/*!
  Load the saved registers. Must be called first.
  @return The transport to use (NEWYORK_TRANSPORT_CAN or NEWYORK_TRANSPORT_WIFI)
*/
int
vscp_core_init(void);

/*!
  Start the VSCP node: set up the display, buttons, LEDs and init button and
  start the task that runs the VSCP firmware. All VSCP work (protocol,
  decision matrix, register access, display) is done in that task; the
  transports give it the events they receive with vscp_core_post().

  @param guid GUID of the node
*/
void
vscp_core_start(const uint8_t *guid);

/*!
  Give an event received by a transport to the node.

  @param pev Event (allocated with vscp_fwhlp_newEvent). On success the node
             owns it and deletes it; on an error the caller still owns it.
  @return VSCP_ERROR_SUCCESS or VSCP_ERROR_FIFO_FULL
*/
int
vscp_core_post(vscp_event_t *pev);

/*!
  @return The GUID of the node (16 bytes)
*/
const uint8_t *
vscp_core_guid(void);

/*!
  Set the IPv4 address of the node (Wi-Fi). Zero when there is no address.

  @param addr IPv4 address in network byte order (esp_ip4_addr_t.addr)
*/
void
vscp_core_set_ip(uint32_t addr);

/*!
  Save pending register changes and restart the node (from the core task).
*/
void
vscp_core_request_restart(void);

/*!
  @return The time as a VSCP timestamp: nanoseconds since 1970 when the time
          is set (SNTP), else nanoseconds since the start.
*/
uint64_t
vscp_core_timestamp_ns(void);

// ---------------------------------------------------------------------------
//                     Transports (events from the node)
// ---------------------------------------------------------------------------

// Wi-Fi. Each one copies the event if it wants it; the caller keeps ownership.
void
link_server_send_event(const vscp_event_t *pev);
void
udp_transport_send_event(const vscp_event_t *pev);
void
mqtt_transport_send_event(const vscp_event_t *pev);

void
link_server_start(void);
void
udp_transport_start(void);
void
mqtt_transport_start(void);

// CAN (CAN4VSCP, Level I)

/*!
  Start the TWAI (CAN) controller at 125 kbit/s and the receive task.
  Received VSCP frames are given to the node with vscp_core_post().
  @return 0 on success
*/
int
can_transport_start(void);

/*!
  Send a Level I event as a CAN4VSCP frame.
  @param pev Event (class < 512, at most 8 data bytes). The nickname is taken
             from GUID[15].
  @return VSCP_ERROR_SUCCESS, VSCP_ERROR_PARAMETER for an event that can not
          be sent on CAN or VSCP_ERROR_TIMEOUT when the send queue is full.
*/
int
can_transport_send_event(const vscp_event_t *pev);

#endif // _NEWYORK_H_
