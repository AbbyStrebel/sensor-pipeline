#ifndef TEST_HOST_FAKE_TASK_H
#define TEST_HOST_FAKE_TASK_H

#include "freertos/FreeRTOS.h"

typedef void (*TaskFunction_t)(void *);
typedef void *TaskHandle_t;

BaseType_t xTaskCreate(TaskFunction_t task, const char *name, uint32_t stack_depth, void *argument,
                       UBaseType_t priority, TaskHandle_t *handle);
BaseType_t xTaskNotifyGive(TaskHandle_t task);
uint32_t   ulTaskNotifyTake(BaseType_t clear_count_on_exit, TickType_t ticks_to_wait);
TickType_t xTaskGetTickCount(void);
void       vTaskDelayUntil(TickType_t *previous_wake_time, TickType_t increment);
void       vTaskDelete(TaskHandle_t task);

#endif /* TEST_HOST_FAKE_TASK_H */
