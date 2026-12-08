#pragma once
#include <stdint.h>
typedef void *QueueHandle_t; typedef int BaseType_t; typedef uint32_t TickType_t;
#define pdTRUE 1
#define pdFALSE 0
#define pdMS_TO_TICKS(x) (x)
#define portMAX_DELAY 0xffffffff
QueueHandle_t xQueueCreate(int n, int sz);
BaseType_t xQueueSend(QueueHandle_t q, const void *p, TickType_t t);
BaseType_t xQueueReceive(QueueHandle_t q, void *p, TickType_t t);
int xTaskCreate(void (*f)(void *), const char *n, int s, void *a, int p, void *h);
void vTaskDelay(TickType_t t);
