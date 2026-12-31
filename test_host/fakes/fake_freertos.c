#include "fake_freertos.h"

#include "freertos/task.h"

#include <stdarg.h>
#include <string.h>

#define MAX_EVENTS 32U

static BaseType_t            s_take_result;
static BaseType_t            s_give_result;
static fake_freertos_event_t s_fail_event;
static fake_freertos_event_t s_events[MAX_EVENTS];
static size_t                s_event_count;
static size_t                s_take_calls;
static size_t                s_give_calls;
static size_t                s_task_create_calls;
static char                  s_queue_storage;
static char                  s_mutex_storage;
static char                  s_reporter_task_storage;
static char                  s_sampler_task_storage;

static void record_event(fake_freertos_event_t event)
{
    if (s_event_count < MAX_EVENTS) {
        s_events[s_event_count] = event;
    }
    s_event_count++;
}

static BaseType_t event_succeeds(fake_freertos_event_t event)
{
    return s_fail_event == event ? pdFALSE : pdTRUE;
}

void fake_freertos_reset(void)
{
    s_take_result       = pdTRUE;
    s_give_result       = pdTRUE;
    s_fail_event        = FAKE_EVENT_NONE;
    s_event_count       = 0U;
    s_take_calls        = 0U;
    s_give_calls        = 0U;
    s_task_create_calls = 0U;
}

void fake_freertos_fail_on(fake_freertos_event_t event)
{
    s_fail_event = event;
}

void fake_freertos_set_take_result(BaseType_t result)
{
    s_take_result = result;
}

void fake_freertos_set_give_result(BaseType_t result)
{
    s_give_result = result;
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

size_t fake_freertos_event_count(void)
{
    return s_event_count;
}

fake_freertos_event_t fake_freertos_event_at(size_t index)
{
    return index < s_event_count && index < MAX_EVENTS ? s_events[index] : FAKE_EVENT_NONE;
}

QueueHandle_t fake_freertos_queue(void)
{
    return &s_queue_storage;
}

SemaphoreHandle_t fake_freertos_mutex(void)
{
    return &s_mutex_storage;
}

TaskHandle_t fake_freertos_reporter_task(void)
{
    return &s_reporter_task_storage;
}

TaskHandle_t fake_freertos_sampler_task(void)
{
    return &s_sampler_task_storage;
}

QueueHandle_t xQueueCreate(UBaseType_t length, UBaseType_t item_size)
{
    (void)length;
    (void)item_size;
    record_event(FAKE_EVENT_QUEUE_CREATE);
    return event_succeeds(FAKE_EVENT_QUEUE_CREATE) == pdTRUE ? fake_freertos_queue() : NULL;
}

void vQueueDelete(QueueHandle_t queue)
{
    (void)queue;
    record_event(FAKE_EVENT_QUEUE_DELETE);
}

SemaphoreHandle_t xSemaphoreCreateMutex(void)
{
    record_event(FAKE_EVENT_MUTEX_CREATE);
    return event_succeeds(FAKE_EVENT_MUTEX_CREATE) == pdTRUE ? fake_freertos_mutex() : NULL;
}

BaseType_t xSemaphoreTake(SemaphoreHandle_t semaphore, TickType_t ticks_to_wait)
{
    (void)semaphore;
    (void)ticks_to_wait;
    s_take_calls++;
    record_event(FAKE_EVENT_MUTEX_TAKE);
    if (event_succeeds(FAKE_EVENT_MUTEX_TAKE) != pdTRUE) {
        return pdFALSE;
    }
    return s_take_result;
}

BaseType_t xSemaphoreGive(SemaphoreHandle_t semaphore)
{
    (void)semaphore;
    s_give_calls++;
    record_event(FAKE_EVENT_MUTEX_GIVE);
    if (event_succeeds(FAKE_EVENT_MUTEX_GIVE) != pdTRUE) {
        return pdFALSE;
    }
    return s_give_result;
}

void vSemaphoreDelete(SemaphoreHandle_t semaphore)
{
    (void)semaphore;
    record_event(FAKE_EVENT_MUTEX_DELETE);
}

BaseType_t xTaskCreate(TaskFunction_t task, const char *name, uint32_t stack_depth, void *argument,
                       UBaseType_t priority, TaskHandle_t *handle)
{
    (void)task;
    (void)stack_depth;
    (void)argument;
    (void)priority;
    s_task_create_calls++;

    fake_freertos_event_t event = strcmp(name, "reporter") == 0 ? FAKE_EVENT_REPORTER_TASK_CREATE
                                                                : FAKE_EVENT_SAMPLER_TASK_CREATE;
    TaskHandle_t created = event == FAKE_EVENT_REPORTER_TASK_CREATE ? fake_freertos_reporter_task()
                                                                    : fake_freertos_sampler_task();
    record_event(event);
    if (event_succeeds(event) != pdTRUE) {
        if (handle != NULL) {
            *handle = NULL;
        }
        return pdFAIL;
    }
    if (handle != NULL) {
        *handle = created;
    }
    return pdPASS;
}

BaseType_t xTaskNotifyGive(TaskHandle_t task)
{
    record_event(task == fake_freertos_reporter_task() ? FAKE_EVENT_REPORTER_ACTIVATE
                                                       : FAKE_EVENT_SAMPLER_ACTIVATE);
    return pdPASS;
}

uint32_t ulTaskNotifyTake(BaseType_t clear_count_on_exit, TickType_t ticks_to_wait)
{
    (void)clear_count_on_exit;
    (void)ticks_to_wait;
    return 1U;
}

TickType_t xTaskGetTickCount(void)
{
    return 0U;
}

void vTaskDelayUntil(TickType_t *previous_wake_time, TickType_t increment)
{
    (void)previous_wake_time;
    (void)increment;
}

void vTaskDelete(TaskHandle_t task)
{
    if (task == fake_freertos_reporter_task()) {
        record_event(FAKE_EVENT_REPORTER_TASK_DELETE);
    } else if (task == fake_freertos_sampler_task()) {
        record_event(FAKE_EVENT_SAMPLER_TASK_DELETE);
    }
}

BaseType_t xQueueReceive(QueueHandle_t queue, void *item, TickType_t ticks_to_wait)
{
    (void)queue;
    (void)item;
    (void)ticks_to_wait;
    return pdFALSE;
}

BaseType_t xQueueSend(QueueHandle_t queue, const void *item, TickType_t ticks_to_wait)
{
    (void)queue;
    (void)item;
    (void)ticks_to_wait;
    return pdTRUE;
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
