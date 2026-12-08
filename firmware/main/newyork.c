/*
  newyork.c - VSCP New York LCD display module for the ESP32: the node

  The VSCP firmware (vscp-firmware, vscp-firmware-level2.c) runs in one task,
  the VSCP core task. It runs as a Level I node when the transport is CAN
  (nickname discovery, CAN4VSCP frames) and as a Level II node when the
  transport is Wi-Fi. It handles the VSCP protocol (register read/write, ...)
  and this file does the New York work:

   - the text buffer: buffer lines with escapes (%rn23, %pn1 ...) that show
     display registers and display parameters
   - the display: the buffer from the buffer index (static mode) or one
     page after the other (round robin mode), or text written straight to
     the display with CLASS1.DISPLAY events (direct mode)
   - CLASS1.DISPLAY events: clear, position cursor, write display, write
     buffer, show buffer, set parameter, show text, set LED. Each display
     line has its own subzone (registers 1-4)
   - four buttons (On/Off events) and two LEDs (on, off, blink)
   - the decision matrix (registers 72-127, seven Level I rows): store
     measurements in display registers or parameters, set the buffer index

  Events from the transports come in through a queue (vscp_core_post) and
  events from the node are given to the active transport(s).

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2012-2026 Ake Hedman, the VSCP project <info@vscp.org>
*/

#include <inttypes.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include <driver/gpio.h>
#include <esp_log.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <nvs.h>
#include <sdkconfig.h>

#include "vscp-compiler.h"
#include "vscp-projdefs.h"

#include <vscp-class.h>
#include <vscp-crc.h>
#include <vscp-firmware-helper.h>
#include <vscp-firmware-level2.h>
#include <vscp-type.h>
#include <vscp.h>

#include "lcd.h"
#include "newyork.h"

_Static_assert(NEWYORK_COLS * NEWYORK_LINES <= 80, "An HD44780 controller has 80 characters");

static const char *TAG = "newyork";

#define CORE_QUEUE_SIZE    32
#define CORE_TASK_STACK    8192
#define CORE_TASK_PRIORITY 5
#define CORE_LOOP_MS       5 // Longest wait for an event; also the button poll interval

#define NVS_NAMESPACE  "newyork"
#define NVS_KEY_REGS   "regs"
#define NVS_KEY_BUFFER "buffer"
#define REGS_VERSION   1

#define SAVE_REGS   0x01
#define SAVE_BUFFER 0x02

#define NICKNAME_FREE 0xffff // No nickname (Level I nickname discovery)

#define DISPLAY_EVENT_CHARS 5   // Characters in a write display (buffer) event
#define DEBOUNCE_COUNT      4   // Button samples (CORE_LOOP_MS apart) that must agree
#define REFRESH_MS          500 // Redraw at least this often (values, time)
#define CGRAM_SIZE          64  // Eight characters of eight rows

#define DEFAULT_TEXT "VSCP New York"

// Saved registers. Page 0 is kept as it is read and written. The registers
// that are not saved (LED state, write lock, the buffer/register pointers)
// are cleared when the registers are loaded.
typedef struct {
  uint8_t version; // REGS_VERSION
  uint8_t reg[REG_COUNT];
  uint8_t user_id[5];
  uint16_t nickname;
} newyork_regs_t;

static newyork_regs_t s_regs;

// Buffer lines (saved). Not terminated: a line ends at its last column or at a 0.
static uint8_t s_buffer[NEWYORK_BUFFER_LINES][NEWYORK_COLS];

// Display register or parameter: VSCP data coding byte and data, as in a
// CLASS1.MEASUREMENT event. Not saved.
typedef struct {
  uint8_t len; // Bytes used, 0 = never set
  uint8_t data[NEWYORK_VALUE_SIZE];
} value_t;

static value_t s_dreg[NEWYORK_DISPLAY_REGS];
static value_t s_param[NEWYORK_PARAM_REGS];

// Display
static uint8_t s_buffer_index;                            // First buffer line shown (static mode)
static int s_direct;                                      // 1 = showing s_direct_text (CLASS1.DISPLAY writes)
static uint8_t s_direct_text[NEWYORK_LINES][NEWYORK_COLS]; // Text written straight to the display
static uint8_t s_shown[NEWYORK_LINES][NEWYORK_COLS];       // What is on the LCD
static int s_shown_valid;
static int s_dirty;                 // Redraw at the next chance
static uint32_t s_last_refresh;
static int s_rr_page;               // Round robin page shown
static int s_rr_seconds;            // Seconds the page has been shown
static uint8_t s_cgram[CGRAM_SIZE]; // Custom characters
static int s_cursor_on, s_cursor_row, s_cursor_col;

// Buttons and LEDs
static const int s_button_gpio[NEWYORK_BUTTONS] = { CONFIG_NEWYORK_BUTTON0_GPIO,
                                                     CONFIG_NEWYORK_BUTTON1_GPIO,
                                                     CONFIG_NEWYORK_BUTTON2_GPIO,
                                                     CONFIG_NEWYORK_BUTTON3_GPIO };
static uint8_t s_button_state; // Bit = button active (register 13)
static uint8_t s_button_last;  // Last sample
static uint8_t s_button_count[NEWYORK_BUTTONS];

static const int s_led_gpio[NEWYORK_LEDS] = { CONFIG_NEWYORK_LED0_GPIO, CONFIG_NEWYORK_LED1_GPIO };
static uint16_t s_led_on_ms[NEWYORK_LEDS];
static uint16_t s_led_off_ms[NEWYORK_LEDS];

static int s_transport;
static QueueHandle_t s_queue;
static vscp_frmw2_firmware_context_t s_fw;

static int s_save_pending;   // SAVE_REGS | SAVE_BUFFER: changed and not saved yet
static uint32_t s_save_time; // Time of the last change
static volatile int s_restart_requested;
static volatile uint32_t s_ip_addr; // IPv4 address, network byte order (set by the Wi-Fi code)

// ****************************************************************************
//                                  Helpers
// ****************************************************************************

static uint32_t
millis(void)
{
  return (uint32_t) (esp_timer_get_time() / 1000);
}

uint64_t
vscp_core_timestamp_ns(void)
{
  struct timeval tv;
  gettimeofday(&tv, NULL);
  if (tv.tv_sec > 1600000000) { // The time is set (SNTP)
    return (uint64_t) tv.tv_sec * 1000000000ull + (uint64_t) tv.tv_usec * 1000ull;
  }
  return (uint64_t) esp_timer_get_time() * 1000ull;
}

const uint8_t *
vscp_core_guid(void)
{
  return s_fw.guid;
}

void
vscp_core_set_ip(uint32_t addr)
{
  s_ip_addr = addr; // Copied to the firmware context by the core task
}

void
vscp_core_request_restart(void)
{
  s_restart_requested = 1;
}

int
vscp_core_post(vscp_event_t *pev)
{
  if (NULL == pev) {
    return VSCP_ERROR_INVALID_POINTER;
  }
  if ((NULL == s_queue) || (pdTRUE != xQueueSend(s_queue, &pev, 0))) {
    return VSCP_ERROR_FIFO_FULL; // The caller still owns the event
  }
  return VSCP_ERROR_SUCCESS;
}

// Subzone of a display line (0-3)
static uint8_t
line_subzone(int row)
{
  return s_regs.reg[REG_SUBZONE_LINE0 + row];
}

// Registers 5-8, 20-31, 45-65 and 67-71 are not used
static int
reg_reserved(uint32_t reg)
{
  return ((reg >= 5) && (reg <= 8)) || ((reg >= 20) && (reg <= 31)) || ((reg >= 45) && (reg <= 65)) ||
         ((reg >= 67) && (reg <= 71));
}

// ****************************************************************************
//                              Saved registers
// ****************************************************************************

static void
buffer_defaults(void)
{
  memset(s_buffer, ' ', sizeof(s_buffer));
  size_t n = strlen(DEFAULT_TEXT);
  memcpy(s_buffer[0], DEFAULT_TEXT, (n < NEWYORK_COLS) ? n : NEWYORK_COLS);
}

static void
regs_defaults(void)
{
  uint16_t nickname = s_regs.nickname;
  uint8_t transport = s_regs.reg[REG_TRANSPORT];
  int keep          = (REGS_VERSION == s_regs.version); // Restore defaults keeps nickname and transport

  // Zone 0, one subzone for each line (0-3) and the next one (4) for the
  // character matrix. Buttons active low with On and Off events. Static
  // mode, five seconds for each page in round robin mode. Decision matrix
  // empty.
  memset(&s_regs, 0, sizeof(s_regs));
  s_regs.version = REGS_VERSION;
  for (int i = 0; i < NEWYORK_MAX_LINES; i++) {
    s_regs.reg[REG_SUBZONE_LINE0 + i] = (uint8_t) i;
  }
  s_regs.reg[REG_SUBZONE_MATRIX] = NEWYORK_MAX_LINES;
  s_regs.reg[REG_BUTTON_ACTIVE]  = 0x00;
  s_regs.reg[REG_BUTTON_ENABLE]  = 0xff;
  s_regs.reg[REG_MODE]           = MODE_STATIC;
  s_regs.reg[REG_RR_TIME]        = DEFAULT_RR_TIME;

  if (keep) {
    s_regs.nickname           = nickname;
    s_regs.reg[REG_TRANSPORT] = transport;
  }
  else {
    s_regs.nickname = NICKNAME_FREE;
#ifdef CONFIG_NEWYORK_TRANSPORT_DEFAULT_WIFI
    s_regs.reg[REG_TRANSPORT] = NEWYORK_TRANSPORT_WIFI;
#else
    s_regs.reg[REG_TRANSPORT] = NEWYORK_TRANSPORT_CAN;
#endif
  }
}

// The registers that are not saved start at zero
static void
regs_clear_volatile(void)
{
  static const uint8_t regs[] = { REG_LED_STATE,  REG_WRITE_LOCK,   REG_BUFFER_LINE, REG_BUFFER_POS,
                                  REG_DISPLAY_REG, REG_DISPLAY_INDEX, REG_PARAM_REG,   REG_PARAM_INDEX };
  for (size_t i = 0; i < sizeof(regs); i++) {
    s_regs.reg[regs[i]] = 0;
  }
}

static void
regs_load(void)
{
  nvs_handle_t h;
  int regs_ok = 0, buffer_ok = 0;

  if (ESP_OK == nvs_open(NVS_NAMESPACE, NVS_READONLY, &h)) {
    size_t size   = sizeof(s_regs);
    esp_err_t rv  = nvs_get_blob(h, NVS_KEY_REGS, &s_regs, &size);
    regs_ok       = (ESP_OK == rv) && (sizeof(s_regs) == size) && (REGS_VERSION == s_regs.version);
    size          = sizeof(s_buffer);
    rv            = nvs_get_blob(h, NVS_KEY_BUFFER, s_buffer, &size);
    buffer_ok     = (ESP_OK == rv) && (sizeof(s_buffer) == size); // A new display size starts over
    nvs_close(h);
  }
  if (!regs_ok) {
    ESP_LOGI(TAG, "No saved registers, using the defaults");
    memset(&s_regs, 0, sizeof(s_regs));
    regs_defaults();
  }
  if (!buffer_ok) {
    buffer_defaults();
  }
  regs_clear_volatile();
  s_buffer_index = s_regs.reg[REG_BUFFER_INDEX];
}

static void
regs_save(void)
{
  nvs_handle_t h;
  int what       = s_save_pending;
  s_save_pending = 0;
  if (ESP_OK != nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h)) {
    ESP_LOGE(TAG, "Failed to open NVS");
    return;
  }
  esp_err_t rv = ESP_OK;
  if (what & SAVE_REGS) {
    rv = nvs_set_blob(h, NVS_KEY_REGS, &s_regs, sizeof(s_regs));
  }
  if ((ESP_OK == rv) && (what & SAVE_BUFFER)) {
    rv = nvs_set_blob(h, NVS_KEY_BUFFER, s_buffer, sizeof(s_buffer));
  }
  if ((ESP_OK != rv) || (ESP_OK != nvs_commit(h))) {
    ESP_LOGE(TAG, "Failed to save the registers");
  }
  nvs_close(h);
}

// Saved a little later, so a burst of register writes is one save
static void
regs_changed(int what)
{
  s_save_pending |= what;
  s_save_time = millis();
}

// Copy the saved values the firmware keeps in its context
static void
regs_to_context(void)
{
  s_fw.zone    = s_regs.reg[REG_ZONE];
  s_fw.subzone = s_regs.reg[REG_SUBZONE_LINE0];
  memcpy(s_fw.userId, s_regs.user_id, sizeof(s_fw.userId));
  s_fw.nickname = s_regs.nickname;
  if ((NEWYORK_TRANSPORT_WIFI == s_transport) && (NICKNAME_FREE == s_fw.nickname)) {
    // Level II has no nickname discovery; CLASS1.PROTOCOL register access uses this one
    s_fw.nickname = CONFIG_NEWYORK_WIFI_NICKNAME;
  }
}

// ****************************************************************************
//                                  Events
// ****************************************************************************

static int
send_event(uint16_t vscp_class, uint16_t vscp_type, uint8_t priority, const uint8_t *pdata, uint8_t size)
{
  vscp_event_t ev;
  memset(&ev, 0, sizeof(ev));

  // Not before the node has a nickname (Level I)
  if (FRMW2_STATE_ACTIVE != s_fw.state) {
    return VSCP_ERROR_NOT_SUPPORTED;
  }

  if (VSCP_ERROR_SUCCESS != vscp_frmw2_setup_event(&s_fw, &ev, size)) { // Header, GUID, time, data buffer
    return VSCP_ERROR_MEMORY;
  }
  ev.head       = (ev.head & ~VSCP_HEADER_PRIORITY_MASK) | (priority & VSCP_HEADER_PRIORITY_MASK);
  ev.vscp_class = vscp_class;
  ev.vscp_type  = vscp_type;
  if (size) {
    memcpy(ev.pdata, pdata, size);
  }
  int rv = s_fw.ops->send_event(&s_fw, &ev);
  free(ev.pdata);
  return rv;
}

// On/Off for a button: index, module zone, subzone of line 0
static void
send_button_event(int i, int active)
{
  uint8_t data[3];
  data[0] = (uint8_t) i;
  data[1] = s_regs.reg[REG_ZONE];
  data[2] = line_subzone(0);
  send_event(VSCP_CLASS1_INFORMATION,
             active ? VSCP_TYPE_INFORMATION_ON : VSCP_TYPE_INFORMATION_OFF,
             VSCP_PRIORITY_NORMAL,
             data,
             sizeof(data));
}

// ****************************************************************************
//                       Display registers and parameters
// ****************************************************************************

// Store a value (coding byte + data, as in a CLASS1.MEASUREMENT event)
static void
value_set(value_t *v, const uint8_t *pdata, uint16_t size)
{
  if (size > NEWYORK_VALUE_SIZE) {
    size = NEWYORK_VALUE_SIZE;
  }
  memset(v->data, 0, sizeof(v->data));
  memcpy(v->data, pdata, size);
  v->len   = (uint8_t) size;
  s_dirty = 1;
}

// Register write to byte 'index' of a value. Writing the coding byte (index
// 0) starts a new value; each byte after it makes the value longer.
static void
value_write_byte(value_t *v, uint8_t index, uint8_t val)
{
  v->data[index] = val;
  if (0 == index) {
    memset(v->data + 1, 0, sizeof(v->data) - 1);
    v->len = 1;
  }
  else if (index >= v->len) {
    v->len = index + 1;
  }
  s_dirty = 1;
}

// Signed big endian integer of n bytes
static int64_t
get_int_be(const uint8_t *p, int n)
{
  if (n <= 0) {
    return 0;
  }
  int64_t v = (p[0] & 0x80) ? -1 : 0;
  for (int i = 0; i < n; i++) {
    v = (int64_t) (((uint64_t) v << 8) | p[i]);
  }
  return v;
}

typedef struct {
  int kind;     // 0 = no value, 1 = number, 2 = string
  double num;   // Number
  int decimals; // Decimals the value has (normalized integer), -1 = float
  char str[NEWYORK_VALUE_SIZE];
} decoded_t;

// Decode a value with the VSCP data coding
// (https://grodansparadis.github.io/vscp-doc-spec/#/./vscp_measurements)
static void
value_decode(const value_t *v, decoded_t *d)
{
  memset(d, 0, sizeof(*d));
  if (v->len < 2) {
    return; // Never set, or no data after the coding byte
  }
  const uint8_t *p = v->data + 1;
  int n            = v->len - 1;

  switch (VSCP_DATACODING_TYPE(v->data[0])) {
    case VSCP_DATACODING_BIT:
    case VSCP_DATACODING_BYTE: {
      uint64_t u = 0;
      for (int i = 0; i < n; i++) {
        u = (u << 8) | p[i];
      }
      d->kind = 1;
      d->num  = (double) u;
    } break;

    case VSCP_DATACODING_STRING:
      memcpy(d->str, p, n);
      d->kind = 2;
      break;

    case VSCP_DATACODING_INTEGER:
      d->kind = 1;
      d->num  = (double) get_int_be(p, n);
      break;

    case VSCP_DATACODING_NORMALIZED: {
      // First byte: where the decimal point goes. Bit 7 set: to the left.
      if (n < 2) {
        return;
      }
      double value = (double) get_int_be(p + 1, n - 1);
      int exp      = p[0] & 0x7f;
      if (p[0] & 0x80) {
        d->decimals = exp;
        value /= pow(10, exp);
      }
      else {
        value *= pow(10, exp);
      }
      d->kind = 1;
      d->num  = value;
    } break;

    case VSCP_DATACODING_SINGLE: {
      if (n < 4) {
        return;
      }
      uint32_t bits = ((uint32_t) p[0] << 24) | ((uint32_t) p[1] << 16) | ((uint32_t) p[2] << 8) | p[3];
      float f;
      memcpy(&f, &bits, sizeof(f));
      d->kind     = 1;
      d->num      = f;
      d->decimals = -1;
    } break;

    default:
      break; // Double (does not fit in a Level I event) and reserved codings
  }
}

// Format a number with two decimals, without trailing zeros
static void
format_float(char *out, size_t size, double v)
{
  snprintf(out, size, "%.2f", v);
  char *dot = strchr(out, '.');
  if (NULL != dot) {
    char *end = out + strlen(out) - 1;
    while ((end > dot) && ('0' == *end)) {
      *end-- = '\0';
    }
    if (end == dot) {
      *end = '\0';
    }
  }
}

/*
  Show a value as text, for an escape.

  @param v The value
  @param fmt Escape type: n (or 0) = as the data coding says, f = float with
             one decimal, b/B s/S i/I l/L = signed/unsigned 8/16/32/64-bit
             integer, ! = ON/OFF, $ = string, d = date, t = time (the value
             is seconds since 1970, UTC)
*/
static void
value_format(const value_t *v, char fmt, char *out, size_t size)
{
  decoded_t d;
  value_decode(v, &d);

  if (0 == d.kind) {
    snprintf(out, size, "--");
    return;
  }
  if (2 == d.kind) {
    if ('!' == fmt) {
      snprintf(out, size, "%s", d.str[0] ? "ON" : "OFF");
    }
    else {
      snprintf(out, size, "%s", d.str);
    }
    return;
  }

  double x  = d.num;
  int64_t r = (int64_t) llround(x);
  switch (fmt) {
    case 'b':
      snprintf(out, size, "%d", (int8_t) r);
      break;
    case 'B':
      snprintf(out, size, "%u", (uint8_t) r);
      break;
    case 's':
      snprintf(out, size, "%d", (int16_t) r);
      break;
    case 'S':
      snprintf(out, size, "%u", (uint16_t) r);
      break;
    case 'i':
      snprintf(out, size, "%" PRId32, (int32_t) r);
      break;
    case 'I':
      snprintf(out, size, "%" PRIu32, (uint32_t) r);
      break;
    case 'l':
      snprintf(out, size, "%" PRId64, r);
      break;
    case 'L':
      snprintf(out, size, "%" PRIu64, (uint64_t) r);
      break;
    case 'f':
      snprintf(out, size, "%.1f", x);
      break;
    case '!':
      snprintf(out, size, "%s", (0 != x) ? "ON" : "OFF");
      break;
    case 'd':
    case 't': {
      time_t t = (time_t) r;
      struct tm tm;
      gmtime_r(&t, &tm);
      strftime(out, size, ('d' == fmt) ? "%Y-%m-%d" : "%H:%M", &tm);
    } break;
    default: // 'n', '$' and no type: as the coding says
      if (d.decimals > 0) {
        snprintf(out, size, "%.*f", d.decimals, x);
      }
      else if (d.decimals < 0) {
        format_float(out, size, x);
      }
      else {
        snprintf(out, size, "%" PRId64, r);
      }
      break;
  }
}

// ****************************************************************************
//                              Text and escapes
// ****************************************************************************

/*
  Parse an escape at src[0] ('%'): %r<type><n> (display register n) or
  %p<type><n> (display parameter n). The type is optional, n is one to three
  digits.

  @return Length of the escape, 0 if there is none
*/
static int
parse_escape(const uint8_t *src, int len, const value_t **pv, char *pfmt)
{
  static const char types[] = "$!bBsSiIlLfdtn";
  int i                     = 1;

  if ((i >= len) || (('r' != src[i]) && ('p' != src[i]))) {
    return 0;
  }
  char source = (char) src[i++];

  *pfmt = 0;
  if ((i < len) && (0 != src[i]) && (NULL != strchr(types, src[i]))) {
    *pfmt = (char) src[i++];
  }

  int n = 0, digits = 0;
  while ((i < len) && (digits < 3) && (src[i] >= '0') && (src[i] <= '9')) {
    n = n * 10 + (src[i++] - '0');
    digits++;
  }
  if (0 == digits) {
    return 0;
  }

  if ('r' == source) {
    *pv = (n < NEWYORK_DISPLAY_REGS) ? &s_dreg[n] : NULL;
  }
  else {
    *pv = (n < NEWYORK_PARAM_REGS) ? &s_param[n] : NULL;
  }
  return i;
}

// Render one line of text (buffer or direct): escapes replaced by their
// values, the line ends at a 0, the rest is filled with spaces.
static void
render_line(const uint8_t *src, uint8_t *out)
{
  int o = 0;
  for (int i = 0; (i < NEWYORK_COLS) && (o < NEWYORK_COLS) && (0 != src[i]);) {
    if ('%' != src[i]) {
      out[o++] = src[i++];
      continue;
    }
    if ((i + 1 < NEWYORK_COLS) && ('%' == src[i + 1])) {
      out[o++] = '%';
      i += 2;
      continue;
    }
    const value_t *pv = NULL;
    char fmt;
    int len = parse_escape(src + i, NEWYORK_COLS - i, &pv, &fmt);
    if (0 == len) {
      out[o++] = src[i++];
      continue;
    }
    char text[32];
    if (NULL == pv) {
      snprintf(text, sizeof(text), "??"); // No such register
    }
    else {
      value_format(pv, fmt, text, sizeof(text));
    }
    for (char *p = text; *p && (o < NEWYORK_COLS); p++) {
      out[o++] = (uint8_t) *p;
    }
    i += len;
  }
  memset(out + o, ' ', NEWYORK_COLS - o);
}

static int
line_blank(const uint8_t *line)
{
  for (int i = 0; (i < NEWYORK_COLS) && line[i]; i++) {
    if (' ' != line[i]) {
      return 0;
    }
  }
  return 1;
}

#define RR_PAGES ((NEWYORK_BUFFER_LINES + NEWYORK_LINES - 1) / NEWYORK_LINES)

static int
page_blank(int page)
{
  for (int row = 0; row < NEWYORK_LINES; row++) {
    int bl = page * NEWYORK_LINES + row;
    if ((bl < NEWYORK_BUFFER_LINES) && !line_blank(s_buffer[bl])) {
      return 0;
    }
  }
  return 1;
}

// First buffer line on the display (buffer mode)
static int
buffer_base(void)
{
  return (MODE_ROUND_ROBIN == s_regs.reg[REG_MODE]) ? s_rr_page * NEWYORK_LINES : s_buffer_index;
}

// Next page with text in round robin mode (stays when all are blank)
static void
rr_next_page(void)
{
  for (int i = 1; i <= RR_PAGES; i++) {
    int page = (s_rr_page + i) % RR_PAGES;
    if (!page_blank(page)) {
      s_rr_page = page;
      break;
    }
  }
  s_rr_seconds = 0;
  s_dirty      = 1;
}

// The text to show on a display line (not rendered)
static const uint8_t *
source_line(int row)
{
  static const uint8_t blank[NEWYORK_COLS] = { 0 };
  if (s_direct) {
    return s_direct_text[row];
  }
  int bl = buffer_base() + row;
  return (bl < NEWYORK_BUFFER_LINES) ? s_buffer[bl] : blank;
}

// Direct mode: the text shown now is copied, so a write changes only its part
static void
enter_direct(void)
{
  if (!s_direct) {
    for (int row = 0; row < NEWYORK_LINES; row++) {
      memcpy(s_direct_text[row], source_line(row), NEWYORK_COLS);
    }
    s_direct = 1;
  }
  s_dirty = 1;
}

static void
leave_direct(void)
{
  s_direct = 0;
  s_dirty  = 1;
}

// Redraw the characters that changed
static void
display_refresh(void)
{
  for (int row = 0; row < NEWYORK_LINES; row++) {
    uint8_t line[NEWYORK_COLS];
    render_line(source_line(row), line);
    int first = 0, last = NEWYORK_COLS - 1;
    if (s_shown_valid) {
      while ((first < NEWYORK_COLS) && (line[first] == s_shown[row][first])) {
        first++;
      }
      while ((last > first) && (line[last] == s_shown[row][last])) {
        last--;
      }
    }
    if (first < NEWYORK_COLS) {
      lcd_write(row, first, line + first, last - first + 1);
      memcpy(s_shown[row], line, NEWYORK_COLS);
    }
  }
  s_shown_valid  = 1;
  s_dirty        = 0;
  s_last_refresh = millis();
}

// Write text from a display event at col. Less than five characters (or a
// 0) ends the text: the rest of the line is cleared.
static void
write_text(uint8_t *line, int col, const uint8_t *src, int n)
{
  int i = 0;
  for (; (i < n) && (col + i < NEWYORK_COLS) && (0 != src[i]); i++) {
    line[col + i] = src[i];
  }
  if ((i < DISPLAY_EVENT_CHARS) && (col + i < NEWYORK_COLS)) {
    memset(line + col + i, ' ', NEWYORK_COLS - (col + i));
  }
}

static void
cursor_set(int on, int row, int col)
{
  s_cursor_on  = on;
  s_cursor_row = row;
  s_cursor_col = col;
  lcd_cursor(on, row, col);
}

// ****************************************************************************
//                                   LEDs
// ****************************************************************************

static int
led_state(int i)
{
  return (s_regs.reg[REG_LED_STATE] >> (2 * i)) & 0x03;
}

static void
led_out(int i, int on)
{
  if (s_led_gpio[i] < 0) {
    return;
  }
#ifdef CONFIG_NEWYORK_LED_ACTIVE_HIGH
  gpio_set_level(s_led_gpio[i], on ? 1 : 0);
#else
  gpio_set_level(s_led_gpio[i], on ? 0 : 1);
#endif
}

static void
leds_work(void)
{
  uint32_t now = millis();
  for (int i = 0; i < NEWYORK_LEDS; i++) {
    int state = led_state(i);
    if (LED_BLINK == state) {
      uint32_t period = (uint32_t) s_led_on_ms[i] + s_led_off_ms[i];
      led_out(i, (now % period) < s_led_on_ms[i]);
    }
    else {
      led_out(i, LED_ON == state); // 3 is not defined: off
    }
  }
}

static void
led_set(int i, int state)
{
  s_regs.reg[REG_LED_STATE] =
    (uint8_t) ((s_regs.reg[REG_LED_STATE] & ~(0x03 << (2 * i))) | ((state & 0x03) << (2 * i)));
}

// ****************************************************************************
//                                  Buttons
// ****************************************************************************

// Pull-up for a button that is active low, pull-down for one that is active high
static void
buttons_config(void)
{
  for (int i = 0; i < NEWYORK_BUTTONS; i++) {
    if (s_button_gpio[i] < 0) {
      continue;
    }
    int high = (s_regs.reg[REG_BUTTON_ACTIVE] >> i) & 1;
    gpio_config_t io = {
      .pin_bit_mask = 1ULL << s_button_gpio[i],
      .mode         = GPIO_MODE_INPUT,
      .pull_up_en   = high ? GPIO_PULLUP_DISABLE : GPIO_PULLUP_ENABLE,
      .pull_down_en = high ? GPIO_PULLDOWN_ENABLE : GPIO_PULLDOWN_DISABLE,
      .intr_type    = GPIO_INTR_DISABLE,
    };
    gpio_config(&io);
  }
}

// Polled every loop, debounced. Sends On when a button becomes active and
// Off when it is released, as enabled in register 15.
static void
buttons_work(void)
{
  for (int i = 0; i < NEWYORK_BUTTONS; i++) {
    if (s_button_gpio[i] < 0) {
      continue;
    }
    uint8_t bit = (uint8_t) (1u << i);
    int high    = (s_regs.reg[REG_BUTTON_ACTIVE] >> i) & 1;
    int active  = (gpio_get_level(s_button_gpio[i]) == high);

    if (active != !!(s_button_last & bit)) {
      s_button_last ^= bit;
      s_button_count[i] = 0;
      continue;
    }
    if ((active == !!(s_button_state & bit)) || (++s_button_count[i] < DEBOUNCE_COUNT)) {
      continue;
    }
    s_button_state ^= bit;
    uint8_t enable = s_regs.reg[REG_BUTTON_ENABLE];
    if (active && (enable & (1u << (2 * i)))) {
      send_button_event(i, 1);
    }
    else if (!active && (enable & (1u << (2 * i + 1)))) {
      send_button_event(i, 0);
    }
  }
}

// ****************************************************************************
//                          CLASS1.DISPLAY events
// ****************************************************************************

// Lines (bit array) a zone/subzone is for. 255 is all zones/subzones.
static uint8_t
lines_for(uint8_t zone, uint8_t subzone)
{
  uint8_t lines = 0;
  if ((255 != zone) && (zone != s_regs.reg[REG_ZONE])) {
    return 0;
  }
  for (int row = 0; row < NEWYORK_LINES; row++) {
    if ((255 == subzone) || (subzone == line_subzone(row))) {
      lines |= (uint8_t) (1u << row);
    }
  }
  return lines;
}

// Custom character data: five bytes for each event index, eight bytes for each
// character, characters 0-7
static void
cgram_write(uint8_t index, const uint8_t *pdata, int n)
{
  int first = -1, last = -1;
  for (int i = 0; i < n; i++) {
    int pos = index * DISPLAY_EVENT_CHARS + i;
    if (pos >= CGRAM_SIZE) {
      break;
    }
    s_cgram[pos] = pdata[i];
    if (first < 0) {
      first = pos / 8;
    }
    last = pos / 8;
  }
  for (int c = first; (c >= 0) && (c <= last); c++) {
    lcd_set_char(c, &s_cgram[c * 8]);
  }
}

static void
display_event(uint16_t vscp_type, const uint8_t *pdata, uint16_t size)
{
  // Set Display Buffer Parameter: no zone, the parameter index is system wide
  if (VSCP_TYPE_DISPLAY_SET_DISPLAY_BUFFER_PARAM == vscp_type) {
    if ((size >= 2) && (pdata[0] < NEWYORK_PARAM_REGS)) {
      value_set(&s_param[pdata[0]], pdata + 1, size - 1);
    }
    return;
  }

  if (size < 3) {
    return; // The others have index, zone and subzone
  }
  uint8_t index   = pdata[0];
  uint8_t zone    = pdata[1];
  uint8_t subzone = pdata[2];

  // Character matrix (custom characters) on its own subzone
  if ((VSCP_TYPE_DISPLAY_WRITE_DISPLAY_BUFFER == vscp_type) && (255 != subzone) &&
      (subzone == s_regs.reg[REG_SUBZONE_MATRIX]) && ((255 == zone) || (zone == s_regs.reg[REG_ZONE]))) {
    cgram_write(index, pdata + 3, size - 3);
    return;
  }

  uint8_t lines = lines_for(zone, subzone);
  if (0 == lines) {
    return;
  }
  int col = index * DISPLAY_EVENT_CHARS;

  switch (vscp_type) {
    case VSCP_TYPE_DISPLAY_CLEAR_DISPLAY:
      enter_direct();
      for (int row = 0; row < NEWYORK_LINES; row++) {
        if (lines & (1u << row)) {
          memset(s_direct_text[row], ' ', NEWYORK_COLS);
        }
      }
      if (255 == subzone) {
        cursor_set(0, 0, 0);
      }
      break;

    case VSCP_TYPE_DISPLAY_POSITION_CURSOR:
      if (size >= 5) {
        cursor_set(1, (pdata[3] < NEWYORK_LINES) ? pdata[3] : NEWYORK_LINES - 1,
                   (pdata[4] < NEWYORK_COLS) ? pdata[4] : NEWYORK_COLS - 1);
      }
      break;

    case VSCP_TYPE_DISPLAY_WRITE_DISPLAY:
    case VSCP_TYPE_DISPLAY_SHOW_TEXT:
      enter_direct();
      for (int row = 0; row < NEWYORK_LINES; row++) {
        if (lines & (1u << row)) {
          write_text(s_direct_text[row], col, pdata + 3, size - 3);
        }
      }
      break;

    case VSCP_TYPE_DISPLAY_WRITE_DISPLAY_BUFFER:
      // To the buffer lines that are (or would be) on the lines, not saved
      for (int row = 0; row < NEWYORK_LINES; row++) {
        int bl = buffer_base() + row;
        if ((lines & (1u << row)) && (bl < NEWYORK_BUFFER_LINES)) {
          write_text(s_buffer[bl], col, pdata + 3, size - 3);
        }
      }
      s_dirty = 1;
      break;

    case VSCP_TYPE_DISPLAY_SHOW_DISPLAY_BUFFER:
      leave_direct();
      cursor_set(0, 0, 0);
      break;

    case VSCP_TYPE_DISPLAY_SET_LED:
      if ((index < NEWYORK_LEDS) && (size >= 4) && (pdata[3] <= LED_BLINK)) {
        led_set(index, pdata[3]);
        if (size >= 8) {
          uint16_t on  = (uint16_t) ((pdata[4] << 8) | pdata[5]);
          uint16_t off = (uint16_t) ((pdata[6] << 8) | pdata[7]);
          s_led_on_ms[index]  = on ? on : DEFAULT_LED_BLINK_MS;
          s_led_off_ms[index] = off ? off : DEFAULT_LED_BLINK_MS;
        }
      }
      break;

    default:
      break;
  }
}

// ****************************************************************************
//                              Decision matrix
// ****************************************************************************

// Zone/subzone check of a decision matrix row: the module zone and the
// subzone of one of the lines, or 255
static int
dm_zone_match(uint8_t flags, const uint8_t *pdata, uint16_t size)
{
  if (flags & VSCP_LEVEL1_DM_FLAG_CHECK_ZONE) {
    if ((size < 2) || ((255 != pdata[1]) && (pdata[1] != s_regs.reg[REG_ZONE]))) {
      return 0;
    }
  }
  if (flags & VSCP_LEVEL1_DM_FLAG_CHECK_SUBZONE) {
    if ((size < 3) || (0 == lines_for(255, pdata[2]))) {
      return 0;
    }
  }
  return 1;
}

static void
dm_action(uint8_t action, uint8_t param, uint16_t vscp_class, const uint8_t *pdata, uint16_t size)
{
  switch (action) {
    case NEWYORK_ACTION_STORE_REG:
      if ((VSCP_CLASS1_MEASUREMENT == vscp_class) && (param < NEWYORK_DISPLAY_REGS) && (size >= 1)) {
        value_set(&s_dreg[param], pdata, size);
      }
      break;
    case NEWYORK_ACTION_STORE_PARAM:
      if ((VSCP_CLASS1_MEASUREMENT == vscp_class) && (param < NEWYORK_PARAM_REGS) && (size >= 1)) {
        value_set(&s_param[param], pdata, size);
      }
      break;
    case NEWYORK_ACTION_SET_INDEX:
      s_buffer_index = param; // Not saved; register 32 keeps the start value
      leave_direct();
      break;
    default:
      break; // NOOP and unknown actions
  }
}

/*
  Run an event through the decision matrix (seven Level I rows at register
  72) and handle CLASS1.DISPLAY events. Level II events in CLASS2.LEVEL1
  (512-1023, 16 bytes of GUID first in the data) are taken as the Level I
  event they carry.
*/
static void
event_feed(const vscp_event_t *pev)
{
  if ((NULL == pev) || (FRMW2_STATE_ACTIVE != s_fw.state)) {
    return;
  }

  uint16_t vscp_class  = pev->vscp_class;
  const uint8_t *pdata = pev->pdata;
  uint16_t size        = pev->sizeData;

  if ((vscp_class >= VSCP_CLASS2_LEVEL1_PROTOCOL) && (vscp_class < VSCP_CLASS2_PROTOCOL)) {
    if ((size < 16) || (NULL == pdata)) {
      return;
    }
    vscp_class -= VSCP_CLASS2_LEVEL1_PROTOCOL;
    pdata += 16;
    size -= 16;
  }
  else if (vscp_class >= VSCP_CLASS2_LEVEL1_PROTOCOL) {
    return; // Level II classes can not be matched by Level I rows
  }

  // Protocol events are not for the decision matrix
  if (VSCP_CLASS1_PROTOCOL == vscp_class) {
    return;
  }
  if ((size > 0) && (NULL == pdata)) {
    return;
  }

  if (VSCP_CLASS1_DISPLAY == vscp_class) {
    display_event(pev->vscp_type, pdata, size);
  }

  for (int row = 0; row < NEWYORK_DM_ROWS; row++) {
    const uint8_t *p = &s_regs.reg[REG_DM + row * NEWYORK_DM_ROW_SIZE];
    uint8_t flags    = p[VSCP_LEVEL1_DM_POS_FLAGS];

    if (!(flags & VSCP_LEVEL1_DM_FLAG_ENABLED)) {
      continue;
    }
    // Originating address: the nickname of the sender (GUID LSB)
    if ((flags & VSCP_LEVEL1_DM_FLAG_CHECK_OADDR) && (pev->GUID[15] != p[VSCP_LEVEL1_DM_POS_OADDR])) {
      continue;
    }

    uint16_t class_mask =
      (uint16_t) (p[VSCP_LEVEL1_DM_POS_CLASSMASK] | ((flags & VSCP_LEVEL1_DM_FLAG_CLASS_MASK) ? 0x100 : 0));
    uint16_t class_filter =
      (uint16_t) (p[VSCP_LEVEL1_DM_POS_CLASSFILTER] | ((flags & VSCP_LEVEL1_DM_FLAG_CLASS_FILTER) ? 0x100 : 0));
    uint8_t type_mask   = p[VSCP_LEVEL1_DM_POS_TYPEMASK];
    uint8_t type_filter = p[VSCP_LEVEL1_DM_POS_TYPEFILTER];

    if (((class_filter ^ vscp_class) & class_mask) || ((type_filter ^ (pev->vscp_type & 0xff)) & type_mask)) {
      continue;
    }
    if (!dm_zone_match(flags, pdata, size)) {
      continue;
    }

    ESP_LOGD(TAG, "Decision matrix row %d action %d", row, p[VSCP_LEVEL1_DM_POS_ACTION]);
    dm_action(p[VSCP_LEVEL1_DM_POS_ACTION], p[VSCP_LEVEL1_DM_POS_ACTIONPARAM], vscp_class, pdata, size);
  }
}

// ****************************************************************************
//                              One second work
// ****************************************************************************

static void
one_second_work(void)
{
  if (MODE_ROUND_ROBIN == s_regs.reg[REG_MODE]) {
    uint8_t t = s_regs.reg[REG_RR_TIME] ? s_regs.reg[REG_RR_TIME] : 1;
    if (++s_rr_seconds >= t) {
      rr_next_page();
    }
  }
}

// ****************************************************************************
//                         Status LED and init button
// ****************************************************************************

static void
status_led_set(int on)
{
#if CONFIG_NEWYORK_STATUS_LED_GPIO >= 0
#ifdef CONFIG_NEWYORK_STATUS_LED_ACTIVE_HIGH
  gpio_set_level(CONFIG_NEWYORK_STATUS_LED_GPIO, on ? 1 : 0);
#else
  gpio_set_level(CONFIG_NEWYORK_STATUS_LED_GPIO, on ? 0 : 1);
#endif
#else
  (void) on;
#endif
}

static void
status_led_work(int button_long)
{
  uint32_t now = millis();
  uint32_t period;

  if (button_long) {
    period = 50; // The button has been held long enough to change transport
  }
  else if (NEWYORK_TRANSPORT_CAN == s_transport) {
    if (FRMW2_STATE_ACTIVE == s_fw.state) {
      status_led_set(1);
      return;
    }
    if (FRMW2_STATE_ERROR == s_fw.state) {
      status_led_set(0);
      return;
    }
    period = 100; // Nickname discovery
  }
  else {
    if (s_ip_addr) {
      status_led_set(1);
      return;
    }
    period = 500; // Connecting to Wi-Fi
  }
  status_led_set((now / period) & 1);
}

// Restart with the other transport
static void
toggle_transport(void)
{
  s_regs.reg[REG_TRANSPORT] =
    (NEWYORK_TRANSPORT_CAN == s_regs.reg[REG_TRANSPORT]) ? NEWYORK_TRANSPORT_WIFI : NEWYORK_TRANSPORT_CAN;
  ESP_LOGW(TAG, "Transport changed to %s", (NEWYORK_TRANSPORT_CAN == s_regs.reg[REG_TRANSPORT]) ? "CAN" : "Wi-Fi");
  regs_changed(SAVE_REGS);
  vscp_core_request_restart();
}

// Polled and debounced. Pressed = low.
static int
init_button_work(void)
{
  static int stable = 0, last = 0, count = 0;
  static uint32_t pressed_at = 0;

  int pressed = (0 == gpio_get_level(CONFIG_NEWYORK_INIT_BUTTON_GPIO));
  if (pressed != last) {
    last  = pressed;
    count = 0;
  }
  else if ((pressed != stable) && (++count >= 3)) {
    stable = pressed;
    if (pressed) {
      pressed_at = millis();
    }
    else {
      uint32_t held = millis() - pressed_at;
      if (held >= NEWYORK_BUTTON_TRANSPORT_MS) {
        toggle_transport();
      }
      else if (held >= NEWYORK_BUTTON_NICKNAME_MS) {
        if (NEWYORK_TRANSPORT_CAN == s_transport) {
          // As on the CAN4VSCP modules: drop the nickname and find a new one
          ESP_LOGI(TAG, "Init button: new nickname discovery");
          s_fw.nickname = NICKNAME_FREE;
          vscp_frmw2_init(&s_fw);
        }
        else {
          ESP_LOGI(TAG, "Init button: no nickname discovery on Wi-Fi");
        }
      }
    }
  }
  return stable && ((millis() - pressed_at) >= NEWYORK_BUTTON_TRANSPORT_MS);
}

// ****************************************************************************
//                         Level II firmware callbacks
// ****************************************************************************

static uint32_t
cb_get_milliseconds(vscp_frmw2_firmware_context_t *pctx)
{
  return millis();
}

static uint64_t
cb_get_timestamp(vscp_frmw2_firmware_context_t *pctx)
{
  return (uint64_t) esp_timer_get_time(); // Microseconds (used for short delays)
}

// An event from the node: give it to the transport(s) (they copy it)
static int
cb_send_event(vscp_frmw2_firmware_context_t *pctx, vscp_event_t *pev)
{
  if (NULL == pev) {
    return VSCP_ERROR_INVALID_POINTER;
  }
  if (NEWYORK_TRANSPORT_CAN == s_transport) {
    return can_transport_send_event(pev);
  }
  link_server_send_event(pev);
  udp_transport_send_event(pev);
  mqtt_transport_send_event(pev);
  return VSCP_ERROR_SUCCESS;
}

// Not used: the decision matrix is run by event_feed (pDm is NULL in the context)
static int
cb_dm_action(vscp_frmw2_firmware_context_t *pctx, const vscp_event_t *pev, uint8_t action, const uint8_t *pparam)
{
  return VSCP_ERROR_SUCCESS;
}

static int
cb_segment_ctrl_heartbeat(vscp_frmw2_firmware_context_t *pctx, uint16_t segcrc, uint32_t time)
{
  return VSCP_ERROR_SUCCESS; // Not used on this node
}

static int
cb_report_events_of_interest(vscp_frmw2_firmware_context_t *pctx)
{
  return VSCP_ERROR_SUCCESS; // Interested in all events
}

static int
cb_set_event_time(vscp_frmw2_firmware_context_t *pctx, vscp_event_t *pev)
{
  if (NULL == pev) {
    return VSCP_ERROR_INVALID_POINTER;
  }
  pev->head |= VSCP_HEADER16_FRAME_VERSION_UNIX_NS;
  pev->timestamp_ns = vscp_core_timestamp_ns();
  return VSCP_ERROR_SUCCESS;
}

static int
cb_get_ip_addr(vscp_frmw2_firmware_context_t *pctx, uint8_t *ip, uint8_t size)
{
  if ((NULL == ip) || (size < 4)) {
    return VSCP_ERROR_INVALID_POINTER;
  }
  memset(ip, 0, size);
  uint32_t addr = s_ip_addr;
  memcpy(ip, &addr, 4); // Network byte order
  return addr ? VSCP_ERROR_SUCCESS : VSCP_ERROR_ERROR;
}

// Level II clients can also use a flat address: page * 256 + register
static void
reg_address(uint16_t *ppage, uint32_t *preg)
{
  if (*preg > 0xff) {
    *ppage = (uint16_t) (*preg >> 8);
    *preg &= 0xff;
  }
}

static int
cb_read_reg(vscp_frmw2_firmware_context_t *pctx, uint16_t page, uint32_t reg, uint8_t *pval)
{
  if (NULL == pval) {
    return VSCP_ERROR_INVALID_POINTER;
  }
  reg_address(&page, &reg);
  *pval = 0;

  if ((0 != page) || (reg >= REG_COUNT)) {
    return VSCP_ERROR_INDEX_OOB;
  }

  const uint8_t *r = s_regs.reg;
  switch (reg) {
    case REG_LINE_WIDTH:
      *pval = NEWYORK_COLS;
      break;
    case REG_LINES:
      *pval = NEWYORK_LINES;
      break;
    case REG_MATRIX_WIDTH:
      *pval = NEWYORK_CHAR_MATRIX_W;
      break;
    case REG_BUTTON_STATE:
      *pval = s_button_state;
      break;
    case REG_BUFFER_INDEX:
      *pval = s_buffer_index;
      break;
    case REG_BUFFER_LINES:
      *pval = NEWYORK_BUFFER_LINES;
      break;
    case REG_BUFFER_DATA:
      *pval = s_buffer[r[REG_BUFFER_LINE]][r[REG_BUFFER_POS]];
      break;
    case REG_DISPLAY_REGS:
      *pval = NEWYORK_DISPLAY_REGS;
      break;
    case REG_PARAM_REGS:
      *pval = NEWYORK_PARAM_REGS;
      break;
    case REG_DISPLAY_DATA:
      *pval = s_dreg[r[REG_DISPLAY_REG]].data[r[REG_DISPLAY_INDEX]];
      break;
    case REG_PARAM_DATA:
      *pval = s_param[r[REG_PARAM_REG]].data[r[REG_PARAM_INDEX]];
      break;
    default:
      *pval = reg_reserved(reg) ? 0 : r[reg];
      break;
  }
  return VSCP_ERROR_SUCCESS;
}

static int
cb_write_reg(vscp_frmw2_firmware_context_t *pctx, uint16_t page, uint32_t reg, uint8_t val)
{
  reg_address(&page, &reg);

  if ((0 != page) || (reg >= REG_COUNT)) {
    return VSCP_ERROR_INDEX_OOB;
  }

  uint8_t *r = s_regs.reg;
  int save   = SAVE_REGS;

  switch (reg) {
    // * * * Read only * * *
    case REG_LINE_WIDTH:
    case REG_LINES:
    case REG_MATRIX_WIDTH:
    case REG_BUTTON_STATE:
    case REG_BUFFER_LINES:
    case REG_DISPLAY_REGS:
    case REG_PARAM_REGS:
      return VSCP_ERROR_PARAMETER;

    case REG_ZONE:
      r[reg] = pctx->zone = val;
      break;

    case REG_SUBZONE_LINE0:
      r[reg] = pctx->subzone = val;
      break;

    case REG_BUTTON_ACTIVE:
      r[reg] = val & 0x0f;
      buttons_config();
      break;

    case REG_LED_STATE:
      r[reg] = val;
      save   = 0;
      break;

    case REG_WRITE_LOCK:
      r[reg] = val;
      save   = 0;
      break;

    case REG_MODE:
      if (val > MODE_ROUND_ROBIN) {
        return VSCP_ERROR_PARAMETER;
      }
      r[reg]       = val;
      s_rr_page    = 0;
      s_rr_seconds = 0;
      leave_direct();
      break;

    case REG_BUFFER_INDEX:
      r[reg] = s_buffer_index = val;
      leave_direct();
      break;

    // * * * Buffer, display registers and parameters: pointer, then data * * *
    case REG_BUFFER_LINE:
    case REG_BUFFER_POS:
    case REG_DISPLAY_REG:
    case REG_DISPLAY_INDEX:
    case REG_PARAM_REG:
    case REG_PARAM_INDEX: {
      int max = (REG_BUFFER_LINE == reg)                                  ? NEWYORK_BUFFER_LINES
                : (REG_BUFFER_POS == reg)                                 ? NEWYORK_COLS
                : (REG_DISPLAY_REG == reg)                                ? NEWYORK_DISPLAY_REGS
                : (REG_PARAM_REG == reg)                                  ? NEWYORK_PARAM_REGS
                                                                          : NEWYORK_VALUE_SIZE;
      if (val >= max) {
        return VSCP_ERROR_PARAMETER;
      }
      r[reg] = val;
      save   = 0;
    } break;

    case REG_BUFFER_DATA:
      s_buffer[r[REG_BUFFER_LINE]][r[REG_BUFFER_POS]] = val;
      s_dirty                                          = 1;
      save                                             = SAVE_BUFFER;
      break;

    case REG_DISPLAY_DATA:
      value_write_byte(&s_dreg[r[REG_DISPLAY_REG]], r[REG_DISPLAY_INDEX], val);
      save = 0;
      break;

    case REG_PARAM_DATA:
      value_write_byte(&s_param[r[REG_PARAM_REG]], r[REG_PARAM_INDEX], val);
      save = 0;
      break;

    case REG_TRANSPORT:
      if (val > NEWYORK_TRANSPORT_WIFI) {
        return VSCP_ERROR_PARAMETER;
      }
      r[reg] = val; // Used after the next restart
      break;

    default:
      if (reg_reserved(reg)) {
        return VSCP_ERROR_PARAMETER;
      }
      // Subzones of line 1-3, character matrix subzone, button events,
      // round robin time, decision matrix
      r[reg] = val;
      if ((reg > REG_SUBZONE_LINE0) && (reg < REG_SUBZONE_LINE0 + NEWYORK_MAX_LINES)) {
        s_dirty = 1;
      }
      break;
  }
  if (save) {
    regs_changed(save);
  }
  return VSCP_ERROR_SUCCESS;
}

// The firmware keeps the user id and nickname in its context; save them
static int
cb_stdreg_change(vscp_frmw2_firmware_context_t *pctx, uint32_t stdreg)
{
  if (VSCP_STD_REGISTER_USER_ID == stdreg) {
    memcpy(s_regs.user_id, pctx->userId, sizeof(s_regs.user_id));
    regs_changed(SAVE_REGS);
  }
  else if ((VSCP_STD_REGISTER_NICKNAME_ID_LSB == stdreg) || (VSCP_STD_REGISTER_NICKNAME_ID_MSB == stdreg)) {
    s_regs.nickname = pctx->nickname;
    regs_changed(SAVE_REGS);
  }
  return VSCP_ERROR_SUCCESS;
}

static int
cb_restore_defaults(vscp_frmw2_firmware_context_t *pctx)
{
  ESP_LOGI(TAG, "Restoring the defaults");
  regs_defaults(); // Keeps nickname and transport
  buffer_defaults();
  regs_clear_volatile();
  s_buffer_index = 0;
  pctx->zone     = s_regs.reg[REG_ZONE];
  pctx->subzone  = s_regs.reg[REG_SUBZONE_LINE0];
  memcpy(pctx->userId, s_regs.user_id, sizeof(pctx->userId));
  memset(s_dreg, 0, sizeof(s_dreg));
  memset(s_param, 0, sizeof(s_param));
  s_rr_page    = 0;
  s_rr_seconds = 0;
  buttons_config();
  leave_direct();
  cursor_set(0, 0, 0);
  regs_changed(SAVE_REGS | SAVE_BUFFER);
  return VSCP_ERROR_SUCCESS;
}

static void
cb_enter_bootloader(vscp_frmw2_firmware_context_t *pctx)
{
  // No VSCP bootloader. Firmware is updated over USB/serial (idf.py flash).
}

static void
cb_reset(vscp_frmw2_firmware_context_t *pctx)
{
  vscp_core_request_restart();
}

static void
cb_feed_watchdog(vscp_frmw2_firmware_context_t *pctx)
{
  vTaskDelay(1); // Long waits in the firmware (drop nickname delay) must not starve the idle task
}

static const vscp_frmw2_ops_t s_fw_ops = {
  .get_milliseconds          = cb_get_milliseconds,
  .get_timestamp             = cb_get_timestamp,
  .send_event                = cb_send_event,
  .dm_action                 = cb_dm_action,
  .segment_ctrl_heartbeat    = cb_segment_ctrl_heartbeat,
  .report_events_of_interest = cb_report_events_of_interest,
  .set_event_time            = cb_set_event_time,
  .get_ip_addr               = cb_get_ip_addr,
  .read_reg                  = cb_read_reg,
  .write_reg                 = cb_write_reg,
  .stdreg_change             = cb_stdreg_change,
  .restore_defaults          = cb_restore_defaults,
  .enter_bootloader          = cb_enter_bootloader,
  .reset                     = cb_reset,
  .feed_watchdog             = cb_feed_watchdog,
};

// ****************************************************************************
//                                 Core task
// ****************************************************************************

static void
core_task(void *arg)
{
  uint32_t ip          = 0;
  uint32_t last_second = millis();

  for (;;) {
    // IP address for the capabilities event: IPv4 in the first four bytes,
    // MSB first, the rest zero (as the VSCP daemon does)
    if (ip != s_ip_addr) {
      ip = s_ip_addr;
      memset(s_fw.ipaddr, 0, sizeof(s_fw.ipaddr));
      memcpy(s_fw.ipaddr, (const void *) &ip, 4); // Network byte order is MSB first
    }

    vscp_event_t *pev = NULL;
    if (pdTRUE == xQueueReceive(s_queue, &pev, pdMS_TO_TICKS(CORE_LOOP_MS))) {
      // Protocol events (register read/write, ...) and nickname discovery
      vscp_frmw2_work(&s_fw, pev);
      // Display events and the decision matrix
      event_feed(pev);
      vscp_fwhlp_deleteEvent(&pev);
    }
    else {
      vscp_frmw2_work(&s_fw, NULL); // Nickname discovery timing, heartbeat and capabilities
    }

    // The firmware can change the nickname without telling (drop nickname)
    if ((NEWYORK_TRANSPORT_CAN == s_transport) && (s_fw.nickname != s_regs.nickname)) {
      s_regs.nickname = s_fw.nickname;
      regs_changed(SAVE_REGS);
    }
    // On Wi-Fi a dropped nickname is never found again: take the saved or
    // configured one back, so CLASS1.PROTOCOL register access keeps working
    if ((NEWYORK_TRANSPORT_WIFI == s_transport) && (NICKNAME_FREE == s_fw.nickname)) {
      regs_to_context();
    }

    status_led_work(init_button_work());
    buttons_work();
    leds_work();

    if ((millis() - last_second) >= 1000) {
      last_second += 1000;
      one_second_work();
    }

    if (s_dirty || ((millis() - s_last_refresh) >= REFRESH_MS)) {
      display_refresh();
    }

    // * * * Save changed registers * * *
    if (s_save_pending && ((millis() - s_save_time) >= NEWYORK_SAVE_DELAY_MS)) {
      regs_save();
    }

    if (s_restart_requested) {
      if (s_save_pending) {
        regs_save();
      }
      ESP_LOGI(TAG, "Restarting");
      vTaskDelay(pdMS_TO_TICKS(200)); // Let replies go out
      esp_restart();
    }
  }
}

int
vscp_core_init(void)
{
  regs_load();
  s_transport =
    (NEWYORK_TRANSPORT_WIFI == s_regs.reg[REG_TRANSPORT]) ? NEWYORK_TRANSPORT_WIFI : NEWYORK_TRANSPORT_CAN;
  return s_transport;
}

void
vscp_core_start(const uint8_t *guid)
{
  // Status LED
#if CONFIG_NEWYORK_STATUS_LED_GPIO >= 0
  gpio_reset_pin(CONFIG_NEWYORK_STATUS_LED_GPIO);
  gpio_set_direction(CONFIG_NEWYORK_STATUS_LED_GPIO, GPIO_MODE_OUTPUT);
  status_led_set(0);
#endif

  // Init button (pressed = low)
  gpio_reset_pin(CONFIG_NEWYORK_INIT_BUTTON_GPIO);
  gpio_set_direction(CONFIG_NEWYORK_INIT_BUTTON_GPIO, GPIO_MODE_INPUT);
  gpio_set_pull_mode(CONFIG_NEWYORK_INIT_BUTTON_GPIO, GPIO_PULLUP_ONLY);

  // LED 0/1 (off) and buttons 0-3
  for (int i = 0; i < NEWYORK_LEDS; i++) {
    s_led_on_ms[i]  = DEFAULT_LED_BLINK_MS;
    s_led_off_ms[i] = DEFAULT_LED_BLINK_MS;
    if (s_led_gpio[i] >= 0) {
      gpio_reset_pin(s_led_gpio[i]);
      gpio_set_direction(s_led_gpio[i], GPIO_MODE_OUTPUT);
      led_out(i, 0);
    }
  }
  buttons_config();

  // Display
  if (0 != lcd_init(NEWYORK_COLS, NEWYORK_LINES)) {
    ESP_LOGE(TAG, "No display; the node runs without it");
  }
  s_dirty = 1;

  // VSCP firmware: Level I on CAN, Level II on Wi-Fi
  memset(&s_fw, 0, sizeof(s_fw));
  s_fw.level                  = (NEWYORK_TRANSPORT_CAN == s_transport) ? VSCP_LEVEL1 : VSCP_LEVEL2;
  s_fw.state                  = FRMW2_STATE_NONE;
  s_fw.probe_timeout          = VSCP_FRMW2_UNASSIGNED;
  s_fw.probe_timeout_count    = VSCP_FRMW2_UNASSIGNED;
  s_fw.bEnableErrorReporting  = 1;
  s_fw.bInterestedInAllEvents = 1;
  s_fw.bDmLevel1Rows          = 1; // Level I (8 byte) decision matrix rows, as in the MDF
  s_fw.interval_heartbeat     = 60000;
  s_fw.interval_caps          = 60000;
  // The decision matrix is run by event_feed. The firmware only reports
  // where it is (GET_MATRIX_INFO): 7 rows at register 72.
  s_fw.pDm                        = NULL;
  s_fw.nDmRows                    = NEWYORK_DM_ROWS;
  s_fw.sizeDmRow                  = NEWYORK_DM_ROW_SIZE;
  s_fw.regOffsetDm                = REG_DM;
  s_fw.pageDm                     = 0;
  s_fw.high_end_srv_port          = 9598;
  s_fw.vscp_major_version         = 1;
  s_fw.vscp_minor_version         = 6;
  s_fw.manufacturerId             = 0;
  s_fw.manufacturerSubId          = 0;
  s_fw.firmware_major_version     = THIS_FIRMWARE_MAJOR_VERSION;
  s_fw.firmware_minor_version     = THIS_FIRMWARE_MINOR_VERSION;
  s_fw.firmware_sub_minor_version = THIS_FIRMWARE_RELEASE_VERSION;
  s_fw.bootloader_algorithm       = VSCP_BOOTLOADER_NONE15; // No bootloader (0xff)
  s_fw.standard_device_family     = 0;
  s_fw.standard_device_type       = 0;
  s_fw.firmware_device_code       = 0;
  memcpy(s_fw.guid, guid, 16);
  // Up to 32 characters, zero filled (not terminated when it is 32 long)
  size_t url_len = strlen(CONFIG_NEWYORK_MDF_URL);
  memcpy(s_fw.mdfurl, CONFIG_NEWYORK_MDF_URL, (url_len < sizeof(s_fw.mdfurl)) ? url_len : sizeof(s_fw.mdfurl));
  strncpy((char *) s_fw.deviceName, THIS_FIRMWARE_DEVICE_NAME, sizeof(s_fw.deviceName) - 1);
  s_fw.ops = &s_fw_ops;
  regs_to_context();

  crcInit(); // Frame CRCs (UDP/multicast)

  s_queue = xQueueCreate(CORE_QUEUE_SIZE, sizeof(vscp_event_t *));
  if (VSCP_ERROR_SUCCESS != vscp_frmw2_init(&s_fw)) {
    ESP_LOGE(TAG, "Failed to start the VSCP firmware");
  }
  ESP_LOGI(TAG,
           "VSCP %s node, nickname 0x%04x",
           (NEWYORK_TRANSPORT_CAN == s_transport) ? "Level I (CAN)" : "Level II (Wi-Fi)",
           s_fw.nickname);
  xTaskCreate(core_task, "vscp-core", CORE_TASK_STACK, NULL, CORE_TASK_PRIORITY, NULL);
}
