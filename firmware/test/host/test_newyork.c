// Host test of newyork.c: register map, buffer, escapes, display events,
// buttons, LEDs and the decision matrix. 16x2 display, 16 buffer lines.
#include "newyork.c"

#include <stdio.h>
#include <stdlib.h>

// ---------------------------------------------------------------- stubs
static int g_level[64];
static int64_t g_now_us = 1000000;
int gpio_set_level(int p, int l) { g_level[p] = l; return 0; }
int gpio_get_level(int p) { return (p == CONFIG_NEWYORK_INIT_BUTTON_GPIO) ? 1 : g_level[p]; }
int gpio_config(const gpio_config_t *c) { return 0; }
int gpio_reset_pin(int p) { return 0; }
int gpio_set_direction(int p, int m) { return 0; }
int gpio_set_pull_mode(int p, int m) { return 0; }
int64_t esp_timer_get_time(void) { return g_now_us; }
void esp_restart(void) {}
QueueHandle_t xQueueCreate(int n, int sz) { return (void *) 1; }
BaseType_t xQueueSend(QueueHandle_t q, const void *p, TickType_t t) { return pdFALSE; }
BaseType_t xQueueReceive(QueueHandle_t q, void *p, TickType_t t) { return pdFALSE; }
int xTaskCreate(void (*f)(void *), const char *n, int s, void *a, int p, void *h) { return 1; }
void vTaskDelay(TickType_t t) {}
esp_err_t nvs_open(const char *ns, int mode, nvs_handle_t *h) { return 1; }
esp_err_t nvs_get_blob(nvs_handle_t h, const char *k, void *v, size_t *len) { return 1; }
esp_err_t nvs_set_blob(nvs_handle_t h, const char *k, const void *v, size_t len) { return 0; }
esp_err_t nvs_commit(nvs_handle_t h) { return 0; }
void nvs_close(nvs_handle_t h) {}

// LCD: what is on it, custom characters and the cursor
static char g_lcd[NEWYORK_LINES][NEWYORK_COLS + 1];
static int g_lcd_writes, g_set_char_mask, g_cursor_on;
int lcd_init(int cols, int lines) { for (int r = 0; r < NEWYORK_LINES; r++) memset(g_lcd[r], '#', NEWYORK_COLS); return 0; }
void lcd_write(int row, int col, const uint8_t *s, int n) { memcpy(&g_lcd[row][col], s, n); g_lcd_writes++; }
void lcd_set_char(int n, const uint8_t *rows) { g_set_char_mask |= 1 << n; }
void lcd_cursor(int on, int row, int col) { g_cursor_on = on; }

typedef struct { uint16_t cls, type; uint8_t n; uint8_t d[8]; } rec_t;
static rec_t g_ev[64];
static int g_nev;
void link_server_send_event(const vscp_event_t *pev)
{
  rec_t *r = &g_ev[g_nev++ % 64];
  r->cls = pev->vscp_class; r->type = pev->vscp_type; r->n = (uint8_t) pev->sizeData;
  memcpy(r->d, pev->pdata, pev->sizeData > 8 ? 8 : pev->sizeData);
}
void udp_transport_send_event(const vscp_event_t *pev) {}
void mqtt_transport_send_event(const vscp_event_t *pev) {}
int can_transport_send_event(const vscp_event_t *pev) { link_server_send_event(pev); return 0; }

// ---------------------------------------------------------------- helpers
static int g_fail, g_pass;
#define CHECK(c, ...) do { if (c) g_pass++; else { g_fail++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void clear(void) { g_nev = 0; }
static int count(uint16_t cls, uint16_t type) { int n = 0; for (int i = 0; i < g_nev; i++) if (g_ev[i].cls == cls && g_ev[i].type == type) n++; return n; }
static const rec_t *find(uint16_t cls, uint16_t type) { for (int i = 0; i < g_nev; i++) if (g_ev[i].cls == cls && g_ev[i].type == type) return &g_ev[i]; return NULL; }
static uint8_t rd(uint32_t reg) { uint8_t v = 0xaa; cb_read_reg(&s_fw, 0, reg, &v); return v; }
static int wr(uint32_t reg, uint8_t v) { return cb_write_reg(&s_fw, 0, reg, v); }
static void seconds(int n) { for (int i = 0; i < n; i++) { g_now_us += 1000000; one_second_work(); } }

// Display line 'row', trailing spaces removed
static const char *row(int r)
{
  static char s[NEWYORK_COLS + 1];
  display_refresh();
  memcpy(s, g_lcd[r], NEWYORK_COLS); s[NEWYORK_COLS] = 0;
  for (int i = NEWYORK_COLS - 1; i >= 0 && s[i] == ' '; i--) s[i] = 0;
  return s;
}

// Write a buffer line through registers 34-36 (rest filled with spaces)
static void bufline(int line, const char *text)
{
  wr(REG_BUFFER_LINE, (uint8_t) line);
  for (int i = 0; i < NEWYORK_COLS; i++) {
    wr(REG_BUFFER_POS, (uint8_t) i);
    wr(REG_BUFFER_DATA, (uint8_t) ((i < (int) strlen(text)) ? text[i] : ' '));
  }
}

// Event from another node, nickname 'oaddr'
static void feed(uint16_t cls, uint8_t type, uint8_t oaddr, int n, const uint8_t *d)
{
  vscp_event_t ev; memset(&ev, 0, sizeof(ev));
  uint8_t buf[64]; if (n) memcpy(buf, d, n);
  ev.vscp_class = cls; ev.vscp_type = type; ev.sizeData = (uint16_t) n; ev.pdata = n ? buf : NULL;
  ev.GUID[15] = oaddr;
  event_feed(&ev);
}
#define FEED(cls, type, ...) do { uint8_t d_[] = { __VA_ARGS__ }; feed(cls, type, 1, sizeof(d_), d_); } while (0)

static void dm_row(int r, uint8_t oaddr, uint8_t flags, uint8_t cmask, uint8_t cfilt, uint8_t tmask, uint8_t tfilt, uint8_t action, uint8_t param)
{
  uint8_t v[8] = { oaddr, flags, cmask, cfilt, tmask, tfilt, action, param };
  for (int i = 0; i < 8; i++) wr(REG_DM + 8 * r + i, v[i]);
}

// Store a value in display register 23 with the decision matrix (row 0 is set for it)
static void measurement(int n, const uint8_t *d) { feed(VSCP_CLASS1_MEASUREMENT, 6, 1, n, d); }
#define MEAS(...) do { uint8_t d_[] = { __VA_ARGS__ }; measurement(sizeof(d_), d_); } while (0)

static void button(int i, int level, int polls) { g_level[s_button_gpio[i]] = level; for (int k = 0; k < polls; k++) buttons_work(); }

int main(void)
{
  uint8_t guid[16] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xfe, 1, 2, 3, 4, 5, 6, 0, 0 };
  for (int i = 0; i < 64; i++) g_level[i] = 1; // Buttons idle (pull-up)
  CHECK(NEWYORK_TRANSPORT_WIFI == vscp_core_init(), "transport");
  vscp_core_start(guid);
  CHECK(FRMW2_STATE_ACTIVE == s_fw.state, "state %d", s_fw.state);

  printf("* Defaults and register map\n");
  CHECK(0 == rd(0), "zone");
  for (int i = 0; i < 4; i++) CHECK(i == rd(1 + i), "line %d subzone %d", i, rd(1 + i));
  CHECK(4 == rd(9), "matrix subzone");
  CHECK(16 == rd(10) && 2 == rd(11) && 5 == rd(12), "geometry %d %d %d", rd(10), rd(11), rd(12));
  CHECK(0 == rd(13) && 0 == rd(14) && 0xff == rd(15) && 0 == rd(16) && 0 == rd(17), "buttons/LEDs");
  CHECK(0 == rd(18) && 5 == rd(19) && 0 == rd(32) && 16 == rd(33), "mode/buffer");
  CHECK(32 == rd(37) && 32 == rd(40), "register counts");
  CHECK(1 == rd(66), "transport reg");
  CHECK(7 == s_fw.nDmRows && 72 == s_fw.regOffsetDm && NULL == s_fw.pDm, "DM info");
  for (int r = 10; r <= 13; r++) CHECK(VSCP_ERROR_PARAMETER == wr(r, 1), "reg %d read only", r);
  CHECK(VSCP_ERROR_PARAMETER == wr(33, 1) && VSCP_ERROR_PARAMETER == wr(37, 1) && VSCP_ERROR_PARAMETER == wr(40, 1), "counts read only");
  static const int reserved[] = { 5, 8, 20, 31, 45, 65, 67, 71 };
  for (size_t i = 0; i < sizeof(reserved) / sizeof(reserved[0]); i++)
    CHECK(0 == rd(reserved[i]) && VSCP_ERROR_PARAMETER == wr(reserved[i], 1), "reg %d reserved", reserved[i]);
  CHECK(VSCP_ERROR_PARAMETER == wr(34, 16) && VSCP_ERROR_PARAMETER == wr(35, 16), "buffer pointer range");
  CHECK(VSCP_ERROR_PARAMETER == wr(38, 32) && VSCP_ERROR_PARAMETER == wr(39, 8), "display reg pointer range");
  CHECK(VSCP_ERROR_PARAMETER == wr(41, 32) && VSCP_ERROR_PARAMETER == wr(42, 8), "param pointer range");
  CHECK(VSCP_ERROR_PARAMETER == wr(18, 2) && VSCP_ERROR_PARAMETER == wr(66, 2), "mode/transport range");
  CHECK(VSCP_ERROR_SUCCESS == wr(127, 0x55) && 0x55 == rd(127), "last DM reg");
  wr(127, 0);
  CHECK(VSCP_ERROR_INDEX_OOB == cb_read_reg(&s_fw, 1, 0, (uint8_t[1]){ 0 }), "page 1 OOB");
  CHECK(VSCP_ERROR_SUCCESS == wr(17, 0x42) && 0x42 == rd(17), "write lock");
  wr(17, 0);

  printf("* Display shows the buffer\n");
  CHECK(0 == strcmp("VSCP New York", row(0)), "row 0 '%s'", row(0));
  CHECK(0 == strcmp("", row(1)), "row 1 '%s'", row(1));
  bufline(1, "Hi there");
  wr(34, 1); wr(35, 3);
  CHECK('t' == rd(36), "read buffer data '%c'", rd(36));
  CHECK(0 == strcmp("Hi there", row(1)), "row 1 '%s'", row(1));
  CHECK(s_save_pending & SAVE_BUFFER, "buffer write saved");
  int writes = g_lcd_writes; row(0); row(1);
  CHECK(writes == g_lcd_writes, "no LCD write when nothing changed");

  printf("* Escapes and the decision matrix (store measurement)\n");
  dm_row(0, 0, 0x80, 0xff, VSCP_CLASS1_MEASUREMENT, 0, 0, NEWYORK_ACTION_STORE_REG, 23);
  bufline(1, "T=%rn23C");
  CHECK(0 == strcmp("T=--C", row(1)), "unset '%s'", row(1));
  MEAS(0x88, 0x81, 0x00, 0xd7);             // Normalized 215, point one left: 21.5
  CHECK(0 == strcmp("T=21.5C", row(1)), "normalized '%s'", row(1));
  bufline(1, "%rf23|%rB23|%%");
  CHECK(0 == strcmp("21.5|22|%", row(1)), "formats '%s'", row(1));
  bufline(1, "%r23");
  CHECK(0 == strcmp("21.5", row(1)), "no type '%s'", row(1));
  bufline(1, "%rf23|%rB23|%%|%r23");
  CHECK(0 == strcmp("21.5|22|%|%", row(1)), "escapes count in the line width '%s'", row(1));
  MEAS(0x88, 0x02, 0x00, 0x03);             // 3 * 100
  bufline(1, "%rn23");
  CHECK(0 == strcmp("300", row(1)), "normalized right '%s'", row(1));
  MEAS(0x60, 0xff, 0xf6);                   // Integer -10
  bufline(1, "%rn23 %rB23");
  CHECK(0 == strcmp("-10 246", row(1)), "integer '%s'", row(1));
  bufline(1, "%rs23 %rS23");
  CHECK(0 == strcmp("-10 65526", row(1)), "integer 16-bit '%s'", row(1));
  MEAS(0xa0, 0x41, 0xaa, 0x00, 0x00);       // Float 21.25
  bufline(1, "%rn23 %ri23");
  CHECK(0 == strcmp("21.25 21", row(1)), "float '%s'", row(1));
  MEAS(0xa0, 0x41, 0xa0, 0x00, 0x00);       // Float 20.0
  bufline(1, "%rn23");
  CHECK(0 == strcmp("20", row(1)), "float trimmed '%s'", row(1));
  MEAS(0x40, 'a', 'b', 'c');                // String
  bufline(1, "<%r$23>");
  CHECK(0 == strcmp("<abc>", row(1)), "string '%s'", row(1));
  MEAS(0x60, 0x0e, 0x4d);                   // 3661 s
  bufline(1, "%rt23 %rd23");
  CHECK(0 == strcmp("01:01 1970-01-01", row(1)), "time/date '%s'", row(1));
  MEAS(0x60, 0x01);
  bufline(1, "%r!23 %r5 %r99");
  CHECK(0 == strcmp("ON -- ??", row(1)), "bool/unset/oob '%s'", row(1));
  bufline(1, "%x %r %");
  CHECK(0 == strcmp("%x %r %", row(1)), "not escapes '%s'", row(1));
  bufline(1, "%rn0239");
  CHECK(0 == strcmp("19", row(1)), "three digits max '%s'", row(1));
  feed(VSCP_CLASS1_DATA, 6, 1, 3, (uint8_t[]){ 0x60, 0, 9 });
  bufline(1, "%rn23");
  CHECK(0 == strcmp("1", row(1)), "store only CLASS1.MEASUREMENT '%s'", row(1));
  uint8_t l2[19] = { 0 }; l2[16] = 0x60; l2[17] = 0; l2[18] = 77;
  feed(512 + VSCP_CLASS1_MEASUREMENT, 6, 1, 19, l2);
  CHECK(0 == strcmp("77", row(1)), "CLASS2.LEVEL1 measurement '%s'", row(1));

  printf("* Parameters\n");
  FEED(VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_SET_DISPLAY_BUFFER_PARAM, 1, 0x60, 0x00, 0x2a);
  bufline(1, "P=%pn1 %p001");
  CHECK(0 == strcmp("P=42 42", row(1)), "param '%s'", row(1));
  dm_row(1, 0, 0x80, 0xff, VSCP_CLASS1_MEASUREMENT, 0xff, 7, NEWYORK_ACTION_STORE_PARAM, 2);
  feed(VSCP_CLASS1_MEASUREMENT, 7, 1, 3, (uint8_t[]){ 0x60, 0x01, 0x00 });
  bufline(1, "%p2");
  CHECK(0 == strcmp("256", row(1)), "DM store param '%s'", row(1));
  dm_row(1, 0, 0, 0, 0, 0, 0, 0, 0);

  printf("* Display registers and parameters through registers 38-44\n");
  wr(38, 3); wr(39, 0); wr(43, 0x60); wr(39, 1); wr(43, 0x01); wr(39, 2); wr(43, 0x02);
  bufline(1, "%r3");
  CHECK(0 == strcmp("258", row(1)), "display reg via registers '%s'", row(1));
  wr(39, 2);
  CHECK(0x02 == rd(43), "read display data");
  wr(39, 0); wr(43, 0x60);                  // New coding byte: value starts over
  CHECK(0 == strcmp("--", row(1)), "coding byte restarts '%s'", row(1));
  wr(41, 9); wr(42, 0); wr(44, 0x40); wr(42, 1); wr(44, 'O'); wr(42, 2); wr(44, 'K');
  bufline(1, "%p9");
  CHECK(0 == strcmp("OK", row(1)), "param via registers '%s'", row(1));
  wr(42, 1);
  CHECK('O' == rd(44), "read param data");

  printf("* Write display (direct mode) and show buffer\n");
  bufline(1, "buffer line 1");
  FEED(VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_WRITE_DISPLAY, 0, 0, 1, 'H', 'e', 'l', 'l', 'o');
  CHECK(0 == strcmp("Hellor line 1", row(1)), "partial write '%s'", row(1));
  FEED(VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_WRITE_DISPLAY, 1, 0, 1, '!');
  CHECK(0 == strcmp("Hello!", row(1)), "short event ends text '%s'", row(1));
  CHECK(0 == strcmp("VSCP New York", row(0)), "line 0 unchanged '%s'", row(0));
  FEED(VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_SHOW_TEXT, 0, 255, 0, 'A', 'B');
  CHECK(0 == strcmp("AB", row(0)) && 0 == strcmp("Hello!", row(1)), "show text line 0 '%s'", row(0));
  FEED(VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_WRITE_DISPLAY, 0, 5, 255, 'X');
  CHECK(0 == strcmp("AB", row(0)), "other zone ignored '%s'", row(0));
  FEED(VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_WRITE_DISPLAY, 0, 0, 9, 'X');
  CHECK(0 == strcmp("AB", row(0)) && 0 == strcmp("Hello!", row(1)), "other subzone ignored");
  FEED(VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_WRITE_DISPLAY_BUFFER, 0, 0, 0, 'N', 'e', 'w');
  CHECK(0 == strcmp("AB", row(0)), "buffer write not shown in direct mode '%s'", row(0));
  FEED(VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_POSITION_CURSOR, 0, 0, 1, 1, 3);
  CHECK(g_cursor_on && 1 == s_cursor_row && 3 == s_cursor_col, "cursor");
  FEED(VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_SHOW_DISPLAY_BUFFER, 0, 0, 255);
  CHECK(0 == strcmp("New", row(0)) && 0 == strcmp("buffer line 1", row(1)) && !g_cursor_on, "show buffer '%s'", row(0));
  FEED(VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_CLEAR_DISPLAY, 0, 255, 255);
  CHECK(0 == strcmp("", row(0)) && 0 == strcmp("", row(1)), "clear all");
  FEED(VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_WRITE_DISPLAY, 0, 0, 0, '%', 'p', '1');
  CHECK(0 == strcmp("42", row(0)), "escape in direct text '%s'", row(0));
  wr(REG_BUFFER_INDEX, 0);                  // A register write shows the buffer again
  CHECK(0 == strcmp("New", row(0)), "index write leaves direct mode '%s'", row(0));

  printf("* Character matrix\n");
  g_set_char_mask = 0;
  FEED(VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_WRITE_DISPLAY_BUFFER, 1, 0, 4, 1, 2, 3, 4, 5);
  CHECK(0x03 == g_set_char_mask && 3 == s_cgram[7] && 4 == s_cgram[8], "CGRAM 5-9 -> chars 0,1 (%02x)", g_set_char_mask);
  CHECK(0 == strcmp("New", row(0)), "matrix data not in the text");

  printf("* Buffer index and round robin\n");
  bufline(4, "page 2 line 0");
  bufline(5, "page 2 line 1");
  wr(REG_BUFFER_INDEX, 4);
  CHECK(0 == strcmp("page 2 line 0", row(0)) && 0 == strcmp("page 2 line 1", row(1)), "index 4");
  wr(REG_BUFFER_INDEX, 15);
  CHECK(0 == strcmp("", row(1)), "past the buffer: blank");
  dm_row(2, 0, 0x80, 0xff, 30, 0xff, 0, NEWYORK_ACTION_SET_INDEX, 4);
  FEED(30, 0, 0);
  CHECK(4 == rd(32) && 0 == strcmp("page 2 line 0", row(0)), "DM set index");
  CHECK(15 == s_regs.reg[REG_BUFFER_INDEX], "action does not change the saved index");
  dm_row(2, 0, 0, 0, 0, 0, 0, 0, 0);
  for (int l = 1; l < 4; l++) bufline(l, "");
  wr(REG_MODE, MODE_ROUND_ROBIN); wr(REG_RR_TIME, 2);
  CHECK(0 == strcmp("New", row(0)), "rr page 0 '%s'", row(0));
  seconds(1); CHECK(0 == strcmp("New", row(0)), "rr still page 0");
  seconds(1); CHECK(0 == strcmp("page 2 line 0", row(0)), "rr skips blank page 1 '%s'", row(0));
  seconds(2); CHECK(0 == strcmp("New", row(0)), "rr back to page 0 '%s'", row(0));
  wr(REG_MODE, MODE_STATIC);
  wr(REG_BUFFER_INDEX, 0);

  printf("* Buttons\n");
  clear();
  button(0, 0, DEBOUNCE_COUNT);
  CHECK(0 == rd(13) && 0 == g_nev, "not yet debounced");
  button(0, 0, 2);
  CHECK(1 == rd(13) && 1 == count(20, 3), "button 0 active, On");
  const rec_t *e = find(20, 3);
  CHECK(e && 3 == e->n && 0 == e->d[0] && 0 == e->d[1] && 0 == e->d[2], "On data");
  button(0, 1, DEBOUNCE_COUNT + 2);
  CHECK(0 == rd(13) && 1 == count(20, 4), "released, Off");
  wr(1, 7); wr(0, 3);
  clear(); button(2, 0, DEBOUNCE_COUNT + 2);
  e = find(20, 3);
  CHECK(e && 2 == e->d[0] && 3 == e->d[1] && 7 == e->d[2], "zone and line 0 subzone");
  wr(REG_BUTTON_ENABLE, 0x10);              // Button 2: On only
  clear(); button(2, 1, DEBOUNCE_COUNT + 2);
  CHECK(0 == g_nev && 0 == rd(13), "Off disabled");
  wr(REG_BUTTON_ACTIVE, 0x02);              // Button 1 active high
  clear(); button(1, 1, DEBOUNCE_COUNT + 2);
  CHECK(0x02 == rd(13) && 0 == g_nev, "active high, events disabled");
  button(1, 0, DEBOUNCE_COUNT + 2);
  wr(REG_BUTTON_ACTIVE, 0); wr(REG_BUTTON_ENABLE, 0xff); wr(0, 0); wr(1, 0);

  printf("* LEDs\n");
  wr(REG_LED_STATE, 0x01);
  leds_work();
  CHECK(1 == g_level[17] && 0 == g_level[18], "LED 0 on");
  FEED(VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_SET_LED, 1, 0, 255, LED_BLINK, 0, 100, 0, 200);
  CHECK(0x09 == rd(REG_LED_STATE), "LED 1 blink in reg 16: %02x", rd(REG_LED_STATE));
  g_now_us = 3000000; leds_work(); CHECK(1 == g_level[18], "blink on");
  g_now_us = 3150000; leds_work(); CHECK(0 == g_level[18], "blink off");
  g_now_us = 3300000; leds_work(); CHECK(1 == g_level[18], "blink on again");
  FEED(VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_SET_LED, 0, 9, 255, LED_ON);
  CHECK(0x09 == rd(REG_LED_STATE), "other zone ignored");
  FEED(VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_SET_LED, 0, 0, 255, LED_OFF);
  leds_work();
  CHECK(0x08 == rd(REG_LED_STATE) && 0 == g_level[17], "LED 0 off");
  wr(REG_LED_STATE, 0);

  printf("* Decision matrix checks\n");
  dm_row(0, 0x33, 0x80 | 0x40, 0xff, VSCP_CLASS1_MEASUREMENT, 0, 0, NEWYORK_ACTION_STORE_REG, 23);
  bufline(1, "%rn23");
  feed(VSCP_CLASS1_MEASUREMENT, 6, 0x22, 2, (uint8_t[]){ 0x60, 5 });
  CHECK(0 == strcmp("256", row(1)), "wrong origin '%s'", row(1)); // Row 0 also stored the type 7 measurement
  feed(VSCP_CLASS1_MEASUREMENT, 6, 0x33, 2, (uint8_t[]){ 0x60, 5 });
  CHECK(0 == strcmp("5", row(1)), "right origin '%s'", row(1));
  dm_row(0, 0, 0x80 | 0x10 | 0x08, 0xff, 30, 0, 0, NEWYORK_ACTION_SET_INDEX, 4);
  FEED(30, 5, 0, 0, 9);
  CHECK(0 == rd(32), "subzone of no line: no match");
  FEED(30, 5, 0, 1, 1);
  CHECK(0 == rd(32), "other zone: no match");
  FEED(30, 5, 0, 0, 1);
  CHECK(4 == rd(32), "line 1 subzone matches");
  wr(32, 0);
  FEED(30, 5, 0, 255, 255);
  CHECK(4 == rd(32), "255/255 matches");
  wr(32, 0);
  FEED(30, 5, 0);
  CHECK(0 == rd(32), "no zone bytes: no match");
  feed(VSCP_CLASS1_PROTOCOL, 5, 1, 3, (uint8_t[]){ 0, 255, 255 });
  CHECK(0 == rd(32), "protocol class ignored");
  dm_row(0, 0, 0, 0, 0, 0, 0, 0, 0);

  printf("* Register write through CLASS1.PROTOCOL (library path)\n");
  {
    wr(34, 0); wr(35, 0);
    vscp_event_t *pev = vscp_fwhlp_newEvent();
    pev->vscp_class = VSCP_CLASS1_PROTOCOL; pev->vscp_type = VSCP_TYPE_PROTOCOL_WRITE_REGISTER;
    pev->sizeData = 3; pev->pdata = malloc(3); pev->pdata[0] = 0x10; pev->pdata[1] = 36; pev->pdata[2] = 'Z';
    clear();
    vscp_frmw2_work(&s_fw, pev); event_feed(pev);
    vscp_fwhlp_deleteEvent(&pev);
    e = find(0, 10);
    CHECK(e && 36 == e->d[0] && 'Z' == e->d[1], "RW response with the written value");
    CHECK('Z' == row(0)[0], "buffer changed '%s'", row(0));
  }

  printf("* Restore defaults\n");
  wr(0, 9); wr(18, 1); wr(16, 0x05);
  cb_restore_defaults(&s_fw);
  CHECK(0 == rd(0) && 0 == rd(18) && 0 == rd(16) && 1 == rd(66) && 1 == rd(2), "defaults");
  CHECK(0 == strcmp("VSCP New York", row(0)) && 0 == strcmp("", row(1)), "default text");
  bufline(1, "%rn23");
  CHECK(0 == strcmp("--", row(1)), "display registers cleared '%s'", row(1));

  printf("\n%d passed, %d failed\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
