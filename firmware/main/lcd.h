/*
  lcd.h - HD44780 character LCD driver for the New York display module

  Write only (RW tied to GND), 4-bit mode, over GPIO (RS, E, D4-D7) or over
  I2C with a PCF8574 backpack (P0 = RS, P1 = RW, P2 = E, P3 = backlight,
  P4-P7 = D4-D7, as the common LiquidCrystal_I2C boards). The interface and
  pins are set in menuconfig.

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2012-2026 Ake Hedman, the VSCP project <info@vscp.org>
*/

#ifndef _LCD_H_
#define _LCD_H_

#include <stdint.h>

/*!
  Set up the interface and initialize the display (4-bit, display on,
  cursor off, cleared).

  @param cols Characters on a line
  @param lines Number of lines (1-4)
  @return 0 on success
*/
int
lcd_init(int cols, int lines);

/*!
  Write characters to a line.

  @param row Line (0 = top)
  @param col First column
  @param s Characters (not terminated)
  @param n Number of characters
*/
void
lcd_write(int row, int col, const uint8_t *s, int n);

/*!
  Define a custom character (CGRAM). Shown for character codes n and n + 8.

  @param n Character 0-7
  @param rows Eight rows of five dots (bit 4 = left)
*/
void
lcd_set_char(int n, const uint8_t *rows);

/*!
  Show or hide a blinking cursor.

  @param on 1 = show at row/col, 0 = hide
*/
void
lcd_cursor(int on, int row, int col);

#endif // _LCD_H_
