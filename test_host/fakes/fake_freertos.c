#include "fake_freertos.h"

#include "freertos/task.h"

#include <stdarg.h>

static BaseType_t s_take_result;
static BaseType_t s_give_result;
static BaseType_t s_task_create_result;
static size_t     s_take_calls;
static size_t     s_give_calls;
static size_t     s_task_create_calls;
static char       s_queue_storage;
static char       s_mutex_storage;

void fake_freertos_reset(void)
{
    s_take_result        = pdTRUE;
    s_give_result        = pdTRUE;
    s_task_create_result = pdPASS;
    s_take_calls         = 0U;
    s_give_calls         = 0U;
    s_task_create_calls  = 0U;
}

void fake_freertos_set_take_result(BaseType_t result)
{
    s_take_result = result;
}

void fake_freertos_set_give_result(BaseType_t result)
{
    s_give_result = result;
}

void fake_freertos_set_task_create_result(BaseType_t result)
{
    s_task_create_result = result;
}

size_t fake_freertos_take_calls(void)
{
    return s_take_calls;
}

size_t fake_freertos_give_calls(void)
{
    return s_give_calls;
}

size_t fake_freertos_task_create_calls(void)
{
    return s_task_create_calls;
}

QueueHandle_t fake_freertos_queue(void)
{
    return &s_queue_storage;
}

SemaphoreHandle_t fake_freertos_mutex(void)
{
    return &s_mutex_storage;
}

BaseType_t xSemaphoreTake(SemaphoreHandle_t semaphore, TickType_t ticks_to_wait)
{
    (void)semaphore;
    (void)ticks_to_wait;
    s_take_calls++;
    return s_take_result;
}

BaseType_t xSemaphoreGive(SemaphoreHandle_t semaphore)
{
    (void)semaphore;
    s_give_calls++;
    return s_give_result;
}

BaseType_t xTaskCreate(TaskFunction_t task, const char *name, uint32_t stack_depth, void *argument,
                       UBaseType_t priority, TaskHandle_t *handle)
{
    (void)task;
    (void)name;
    (void)stack_depth;
    (void)argument;
    (void)priority;
    (void)handle;
    s_task_create_calls++;
    return s_task_create_result;
}

void vTaskDelete(TaskHandle_t task)
{
    (void)task;
}

BaseType_t xQueueReceive(QueueHandle_t queue, void *item, TickType_t ticks_to_wait)
{
    (void)queue;
    (void)item;
    (void)ticks_to_wait;
    return pdFALSE;
}

void fake_esp_log(const char *level, const char *tag, const char *format, ...)
{
    (void)level;
    (void)tag;
    (void)format;

    va_list args;
    va_start(args, format);
    va_end(args);
}
