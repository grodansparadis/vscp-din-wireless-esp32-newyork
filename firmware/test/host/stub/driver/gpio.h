#pragma once
#include <stdint.h>
typedef enum { GPIO_MODE_INPUT, GPIO_MODE_OUTPUT, GPIO_MODE_INPUT_OUTPUT } gpio_mode_t;
enum { GPIO_PULLUP_DISABLE, GPIO_PULLUP_ENABLE, GPIO_PULLDOWN_DISABLE, GPIO_PULLDOWN_ENABLE, GPIO_INTR_DISABLE, GPIO_PULLUP_ONLY };
typedef struct { uint64_t pin_bit_mask; int mode, pull_up_en, pull_down_en, intr_type; } gpio_config_t;
int gpio_set_level(int pin, int lvl); int gpio_get_level(int pin); int gpio_config(const gpio_config_t *c);
int gpio_reset_pin(int p); int gpio_set_direction(int p, int m); int gpio_set_pull_mode(int p, int m);
