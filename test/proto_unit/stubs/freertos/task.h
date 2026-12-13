#pragma once

#include "freertos/FreeRTOS.h"

void vTaskDelay(TickType_t ticks);
TickType_t xTaskGetTickCount(void);
void vTaskDelayUntil(TickType_t *last_wake, TickType_t period);

typedef void *TaskHandle_t;
BaseType_t xTaskCreatePinnedToCore(void *fn, const char *name, uint32_t stack,
                                    void *arg, uint32_t prio, TaskHandle_t *handle,
                                    int core);
