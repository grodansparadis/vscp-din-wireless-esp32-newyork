/*
  lcd.c - HD44780 character LCD driver for the New York display module

  4-bit mode, write only (RW on GND: no busy flag, fixed delays instead).
  Over GPIO or over I2C with a PCF8574 backpack, set in menuconfig.

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2012-2026 Ake Hedman, the VSCP project <info@vscp.org>
*/

#include <string.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <driver/gpio.h>
#include <esp_log.h>
#include <esp_rom_sys.h>
#include <sdkconfig.h>

#ifdef CONFIG_NEWYORK_LCD_I2C
#include <driver/i2c_master.h>
#endif

#include "lcd.h"

static const char *TAG = "lcd";

// HD44780 commands
#define CMD_CLEAR        0x01
#define CMD_ENTRY_MODE   0x06 // Increment, no shift
#define CMD_DISPLAY_OFF  0x08
#define CMD_DISPLAY_ON   0x0C // Display on, cursor off
#define CMD_CURSOR_BLINK 0x0F // Display on, cursor on, blinking
#define CMD_FUNCTION_4BIT_1LINE 0x20
#define CMD_FUNCTION_4BIT_2LINE 0x28
#define CMD_SET_CGRAM    0x40
#define CMD_SET_DDRAM    0x80

#define DELAY_CMD_US   50   // Most commands take 37 us
#define DELAY_CLEAR_US 2000 // Clear and home take 1.52 ms

static int s_cols;
static int s_lines;
static int s_ok;
static int s_cursor_on, s_cursor_row, s_cursor_col;

// ****************************************************************************
//                           Interface: one nibble
// ****************************************************************************

#ifdef CONFIG_NEWYORK_LCD_I2C

// PCF8574 bits
#define PCF_RS 0x01
#define PCF_EN 0x04
#define PCF_BL 0x08 // Backlight, always on

static i2c_master_bus_handle_t s_bus;
static i2c_master_dev_handle_t s_dev;

static int
if_init(void)
{
  i2c_master_bus_config_t bus_cfg = {
    .i2c_port                     = -1,
    .sda_io_num                   = CONFIG_NEWYORK_LCD_I2C_SDA_GPIO,
    .scl_io_num                   = CONFIG_NEWYORK_LCD_I2C_SCL_GPIO,
    .clk_source                   = I2C_CLK_SRC_DEFAULT,
    .glitch_ignore_cnt            = 7,
    .flags.enable_internal_pullup = true,
  };
  if (ESP_OK != i2c_new_master_bus(&bus_cfg, &s_bus)) {
    return -1;
  }
  i2c_device_config_t dev_cfg = {
    .dev_addr_length = I2C_ADDR_BIT_LEN_7,
    .device_address  = CONFIG_NEWYORK_LCD_I2C_ADDRESS,
    .scl_speed_hz    = 100000,
  };
  if (ESP_OK != i2c_master_bus_add_device(s_bus, &dev_cfg, &s_dev)) {
    return -1;
  }
  uint8_t b = PCF_BL;
  if (ESP_OK != i2c_master_transmit(s_dev, &b, 1, 50)) {
    ESP_LOGE(TAG, "No PCF8574 at I2C address 0x%02x", CONFIG_NEWYORK_LCD_I2C_ADDRESS);
    return -1;
  }
  return 0;
}

// Bytes for one nibble: E high, then E low (the LCD latches on the falling edge)
static int
nibble_bytes(uint8_t *p, uint8_t nibble, int rs)
{
  uint8_t b = (uint8_t) ((nibble << 4) | (rs ? PCF_RS : 0) | PCF_BL);
  p[0]      = b | PCF_EN;
  p[1]      = b;
  return 2;
}

static void
if_nibble(uint8_t nibble, int rs)
{
  uint8_t buf[2];
  nibble_bytes(buf, nibble, rs);
  i2c_master_transmit(s_dev, buf, sizeof(buf), 50);
}

static void
if_byte(uint8_t val, int rs)
{
  uint8_t buf[4];
  nibble_bytes(buf, val >> 4, rs);
  nibble_bytes(buf + 2, val & 0x0f, rs);
  i2c_master_transmit(s_dev, buf, sizeof(buf), 50);
  esp_rom_delay_us(DELAY_CMD_US);
}

// Many characters in one I2C transfer (each byte takes 90 us at 100 kHz, so
// the LCD has time for each character)
static void
if_data(const uint8_t *s, int n)
{
  uint8_t buf[4 * 40];
  while (n > 0) {
    int len = 0;
    for (; (n > 0) && (len < (int) sizeof(buf)); n--, s++) {
      len += nibble_bytes(buf + len, *s >> 4, 1);
      len += nibble_bytes(buf + len, *s & 0x0f, 1);
    }
    i2c_master_transmit(s_dev, buf, len, 100);
  }
  esp_rom_delay_us(DELAY_CMD_US);
}

#else // Parallel, 4-bit

static const int s_data_gpio[4] = { CONFIG_NEWYORK_LCD_D4_GPIO,
                                    CONFIG_NEWYORK_LCD_D5_GPIO,
                                    CONFIG_NEWYORK_LCD_D6_GPIO,
                                    CONFIG_NEWYORK_LCD_D7_GPIO };

static int
if_init(void)
{
  uint64_t mask = (1ULL << CONFIG_NEWYORK_LCD_RS_GPIO) | (1ULL << CONFIG_NEWYORK_LCD_E_GPIO);
  for (int i = 0; i < 4; i++) {
    mask |= 1ULL << s_data_gpio[i];
  }
  gpio_config_t io = {
    .pin_bit_mask = mask,
    .mode         = GPIO_MODE_OUTPUT,
    .pull_up_en   = GPIO_PULLUP_DISABLE,
    .pull_down_en = GPIO_PULLDOWN_DISABLE,
    .intr_type    = GPIO_INTR_DISABLE,
  };
  if (ESP_OK != gpio_config(&io)) {
    return -1;
  }
  gpio_set_level(CONFIG_NEWYORK_LCD_E_GPIO, 0);
  gpio_set_level(CONFIG_NEWYORK_LCD_RS_GPIO, 0);
  return 0;
}

static void
if_nibble(uint8_t nibble, int rs)
{
  gpio_set_level(CONFIG_NEWYORK_LCD_RS_GPIO, rs ? 1 : 0);
  for (int i = 0; i < 4; i++) {
    gpio_set_level(s_data_gpio[i], (nibble >> i) & 1);
  }
  gpio_set_level(CONFIG_NEWYORK_LCD_E_GPIO, 1);
  esp_rom_delay_us(1); // E pulse at least 450 ns
  gpio_set_level(CONFIG_NEWYORK_LCD_E_GPIO, 0);
  esp_rom_delay_us(1);
}

static void
if_byte(uint8_t val, int rs)
{
  if_nibble(val >> 4, rs);
  if_nibble(val & 0x0f, rs);
  esp_rom_delay_us(DELAY_CMD_US);
}

static void
if_data(const uint8_t *s, int n)
{
  for (int i = 0; i < n; i++) {
    if_byte(s[i], 1);
  }
}

#endif

// ****************************************************************************
//                                    API
// ****************************************************************************

static void
command(uint8_t cmd)
{
  if_byte(cmd, 0);
}

static void
set_ddram(int row, int col)
{
  // Line starts: 0x00, 0x40, then the first two lines continued (4-line displays)
  static const uint8_t base[4] = { 0x00, 0x40, 0x00, 0x40 };
  uint8_t addr                 = (uint8_t) (base[row & 3] + col + ((row >= 2) ? s_cols : 0));
  command(CMD_SET_DDRAM | (addr & 0x7f));
}

int
lcd_init(int cols, int lines)
{
  s_cols  = cols;
  s_lines = lines;
  s_ok    = 0;

  if (0 != if_init()) {
    ESP_LOGE(TAG, "LCD interface could not be set up");
    return -1;
  }

  // Power on reset: wait, then 8-bit mode three times, then 4-bit mode
  vTaskDelay(pdMS_TO_TICKS(50));
  if_nibble(0x03, 0);
  esp_rom_delay_us(4500);
  if_nibble(0x03, 0);
  esp_rom_delay_us(150);
  if_nibble(0x03, 0);
  esp_rom_delay_us(150);
  if_nibble(0x02, 0);
  esp_rom_delay_us(150);

  command((lines > 1) ? CMD_FUNCTION_4BIT_2LINE : CMD_FUNCTION_4BIT_1LINE);
  command(CMD_DISPLAY_OFF);
  command(CMD_CLEAR);
  esp_rom_delay_us(DELAY_CLEAR_US);
  command(CMD_ENTRY_MODE);
  command(CMD_DISPLAY_ON);

  s_ok = 1;
  ESP_LOGI(TAG,
           "%dx%d LCD, %s",
           cols,
           lines,
#ifdef CONFIG_NEWYORK_LCD_I2C
           "I2C (PCF8574)"
#else
           "4-bit parallel"
#endif
  );
  return 0;
}

void
lcd_write(int row, int col, const uint8_t *s, int n)
{
  if (!s_ok || (row < 0) || (row >= s_lines) || (col < 0) || (col >= s_cols) || (n <= 0)) {
    return;
  }
  if (col + n > s_cols) {
    n = s_cols - col;
  }
  set_ddram(row, col);
  if_data(s, n);
  if (s_cursor_on) {
    set_ddram(s_cursor_row, s_cursor_col); // Writing moved the cursor
  }
}

void
lcd_set_char(int n, const uint8_t *rows)
{
  if (!s_ok) {
    return;
  }
  command((uint8_t) (CMD_SET_CGRAM | ((n & 7) << 3)));
  uint8_t data[8];
  for (int i = 0; i < 8; i++) {
    data[i] = rows[i] & 0x1f;
  }
  if_data(data, 8);
  set_ddram(s_cursor_row, s_cursor_col); // Back to the display RAM
}

void
lcd_cursor(int on, int row, int col)
{
  if (!s_ok) {
    return;
  }
  s_cursor_on  = on;
  s_cursor_row = (row < s_lines) ? row : s_lines - 1;
  s_cursor_col = (col < s_cols) ? col : s_cols - 1;
  if (on) {
    set_ddram(s_cursor_row, s_cursor_col);
    command(CMD_CURSOR_BLINK);
  }
  else {
    command(CMD_DISPLAY_ON);
  }
}
