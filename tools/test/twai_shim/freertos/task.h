#pragma once
#include "FreeRTOS.h"
typedef struct mock_task *TaskHandle_t;
TickType_t xTaskGetTickCount(void);
BaseType_t xTaskCreate(void (*entry)(void *), const char *name, uint32_t stack,
                       void *arg, int priority, TaskHandle_t *out);
void vTaskDelay(TickType_t ticks);
void vTaskDelete(TaskHandle_t *task);
