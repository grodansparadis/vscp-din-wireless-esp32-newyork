#pragma once
#include <stdio.h>
#define ESP_LOGE(t, ...) (printf("    [E] " __VA_ARGS__), printf("\n"))
#define ESP_LOGW(t, ...) (printf("    [W] " __VA_ARGS__), printf("\n"))
#define ESP_LOGI(t, ...) (printf("    [I] " __VA_ARGS__), printf("\n"))
#define ESP_LOGD(t, ...) do {} while (0)
