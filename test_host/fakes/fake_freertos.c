#include "fake_freertos.h"

#include "freertos/task.h"

#include <setjmp.h>
#include <stdarg.h>
#include <string.h>

#define MAX_EVENTS 64U
#define MAX_LOGS 32U

typedef struct {
    TaskFunction_t function;
    void          *argument;
    uint32_t       notifications;
} fake_task_t;

static BaseType_t            s_take_result;
static BaseType_t            s_give_result;
static fake_freertos_event_t s_fail_event;
static fake_freertos_event_t s_events[MAX_EVENTS];
static size_t                s_event_count;
static size_t                s_take_calls;
static size_t                s_give_calls;
static size_t                s_task_create_calls;
static size_t                s_queue_receive_calls;
static size_t                s_queue_send_calls;
static sample_t              s_receive_sample;
static BaseType_t            s_receive_sample_ready;
static sample_t              s_last_sent_sample;
static const char           *s_log_formats[MAX_LOGS];
static size_t                s_log_count;
static char                  s_queue_storage;
static char                  s_mutex_storage;
static fake_task_t           s_reporter_task;
static fake_task_t           s_sampler_task;
static fake_task_t          *s_running_task;
static jmp_buf               s_task_jump;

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
    s_take_result          = pdTRUE;
    s_give_result          = pdTRUE;
    s_fail_event           = FAKE_EVENT_NONE;
    s_event_count          = 0U;
    s_take_calls           = 0U;
    s_give_calls           = 0U;
    s_task_create_calls    = 0U;
    s_queue_receive_calls  = 0U;
    s_queue_send_calls     = 0U;
    s_receive_sample_ready = pdFALSE;
    s_last_sent_sample     = (sample_t){0};
    s_log_count            = 0U;
    s_reporter_task        = (fake_task_t){0};
    s_sampler_task         = (fake_task_t){0};
    s_running_task         = NULL;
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

void fake_freertos_set_receive_sample(const sample_t *sample)
{
    if (sample == NULL) {
        s_receive_sample_ready = pdFALSE;
        return;
    }

    s_receive_sample       = *sample;
    s_receive_sample_ready = pdTRUE;
}

fake_task_run_result_t fake_freertos_run_task(TaskHandle_t handle)
{
    fake_task_t *task = (fake_task_t *)handle;
    if (task == NULL || task->function == NULL) {
        return FAKE_TASK_RUN_RETURNED;
    }

    s_running_task = task;
    int result     = setjmp(s_task_jump);
    if (result == 0) {
        task->function(task->argument);
        s_running_task = NULL;
        return FAKE_TASK_RUN_RETURNED;
    }

    s_running_task = NULL;
    return (fake_task_run_result_t)result;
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

size_t fake_freertos_queue_receive_calls(void)
{
    return s_queue_receive_calls;
}

size_t fake_freertos_queue_send_calls(void)
{
    return s_queue_send_calls;
}

const sample_t *fake_freertos_last_sent_sample(void)
{
    return &s_last_sent_sample;
}

size_t fake_freertos_log_count(void)
{
    return s_log_count;
}

const char *fake_freertos_log_format_at(size_t index)
{
    return index < s_log_count && index < MAX_LOGS ? s_log_formats[index] : NULL;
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
    return &s_reporter_task;
}

TaskHandle_t fake_freertos_sampler_task(void)
{
    return &s_sampler_task;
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
    (void)stack_depth;
    (void)priority;
    s_task_create_calls++;

    fake_freertos_event_t event = strcmp(name, "reporter") == 0 ? FAKE_EVENT_REPORTER_TASK_CREATE
                                                                : FAKE_EVENT_SAMPLER_TASK_CREATE;
    fake_task_t          *created =
        event == FAKE_EVENT_REPORTER_TASK_CREATE ? &s_reporter_task : &s_sampler_task;
    record_event(event);
    if (event_succeeds(event) != pdTRUE) {
        if (handle != NULL) {
            *handle = NULL;
        }
        return pdFAIL;
    }

    created->function      = task;
    created->argument      = argument;
    created->notifications = 0U;
    if (handle != NULL) {
        *handle = created;
    }
    return pdPASS;
}

BaseType_t xTaskNotifyGive(TaskHandle_t handle)
{
    fake_task_t *task = (fake_task_t *)handle;
    record_event(handle == fake_freertos_reporter_task() ? FAKE_EVENT_REPORTER_ACTIVATE
                                                         : FAKE_EVENT_SAMPLER_ACTIVATE);
    task->notifications++;
    return pdPASS;
}

uint32_t ulTaskNotifyTake(BaseType_t clear_count_on_exit, TickType_t ticks_to_wait)
{
    (void)ticks_to_wait;
    record_event(FAKE_EVENT_TASK_NOTIFY_WAIT);
    if (s_running_task == NULL || s_running_task->notifications == 0U) {
        longjmp(s_task_jump, FAKE_TASK_RUN_BLOCKED);
    }

    uint32_t notifications = s_running_task->notifications;
    if (clear_count_on_exit == pdTRUE) {
        s_running_task->notifications = 0U;
    } else {
        s_running_task->notifications--;
    }
    return notifications;
}

TickType_t xTaskGetTickCount(void)
{
    return 0U;
}

void vTaskDelayUntil(TickType_t *previous_wake_time, TickType_t increment)
{
    (void)previous_wake_time;
    (void)increment;
    record_event(FAKE_EVENT_TASK_DELAY);
    longjmp(s_task_jump, FAKE_TASK_RUN_STOPPED);
}

void vTaskDelete(TaskHandle_t handle)
{
    if (handle == NULL && s_running_task != NULL) {
        if (s_running_task == &s_reporter_task) {
            record_event(FAKE_EVENT_REPORTER_SELF_DELETE);
        }
        longjmp(s_task_jump, FAKE_TASK_RUN_DELETED);
    }

    if (handle == fake_freertos_reporter_task()) {
        record_event(FAKE_EVENT_REPORTER_TASK_DELETE);
    } else if (handle == fake_freertos_sampler_task()) {
        record_event(FAKE_EVENT_SAMPLER_TASK_DELETE);
    }
}

BaseType_t xQueueReceive(QueueHandle_t queue, void *item, TickType_t ticks_to_wait)
{
    (void)queue;
    (void)ticks_to_wait;
    s_queue_receive_calls++;
    record_event(FAKE_EVENT_QUEUE_RECEIVE);
    if (s_receive_sample_ready != pdTRUE) {
        longjmp(s_task_jump, FAKE_TASK_RUN_STOPPED);
    }

    *(sample_t *)item      = s_receive_sample;
    s_receive_sample_ready = pdFALSE;
    return pdTRUE;
}

BaseType_t xQueueSend(QueueHandle_t queue, const void *item, TickType_t ticks_to_wait)
{
    (void)queue;
    (void)ticks_to_wait;
    s_queue_send_calls++;
    s_last_sent_sample = *(const sample_t *)item;
    record_event(FAKE_EVENT_QUEUE_SEND);
    return pdTRUE;
}

void fake_esp_log(const char *level, const char *tag, const char *format, ...)
{
    (void)level;
    (void)tag;

    if (s_log_count < MAX_LOGS) {
        s_log_formats[s_log_count] = format;
    }
    s_log_count++;

    va_list args;
    va_start(args, format);
    va_end(args);
}
