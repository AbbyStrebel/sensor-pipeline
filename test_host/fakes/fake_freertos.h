#ifndef TEST_HOST_FAKE_FREERTOS_CONTROL_H
#define TEST_HOST_FAKE_FREERTOS_CONTROL_H

#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "sample.h"

#include <stddef.h>

typedef enum {
    FAKE_EVENT_NONE = 0,
    FAKE_EVENT_QUEUE_CREATE,
    FAKE_EVENT_MUTEX_CREATE,
    FAKE_EVENT_MUTEX_TAKE,
    FAKE_EVENT_MUTEX_GIVE,
    FAKE_EVENT_REPORTER_TASK_CREATE,
    FAKE_EVENT_SAMPLER_TASK_CREATE,
    FAKE_EVENT_REPORTER_ACTIVATE,
    FAKE_EVENT_SAMPLER_ACTIVATE,
    FAKE_EVENT_TASK_NOTIFY_WAIT,
    FAKE_EVENT_QUEUE_RECEIVE,
    FAKE_EVENT_QUEUE_SEND,
    FAKE_EVENT_TASK_DELAY,
    FAKE_EVENT_REPORTER_SELF_DELETE,
    FAKE_EVENT_SAMPLER_TASK_DELETE,
    FAKE_EVENT_REPORTER_TASK_DELETE,
    FAKE_EVENT_MUTEX_DELETE,
    FAKE_EVENT_QUEUE_DELETE,
} fake_freertos_event_t;

typedef enum {
    FAKE_TASK_RUN_BLOCKED = 1,
    FAKE_TASK_RUN_STOPPED,
    FAKE_TASK_RUN_DELETED,
    FAKE_TASK_RUN_RETURNED,
} fake_task_run_result_t;

void                   fake_freertos_reset(void);
void                   fake_freertos_fail_on(fake_freertos_event_t event);
void                   fake_freertos_set_take_result(BaseType_t result);
void                   fake_freertos_set_give_result(BaseType_t result);
void                   fake_freertos_set_receive_sample(const sample_t *sample);
fake_task_run_result_t fake_freertos_run_task(TaskHandle_t task);
size_t                 fake_freertos_take_calls(void);
size_t                 fake_freertos_give_calls(void);
size_t                 fake_freertos_task_create_calls(void);
size_t                 fake_freertos_queue_receive_calls(void);
size_t                 fake_freertos_queue_send_calls(void);
const sample_t        *fake_freertos_last_sent_sample(void);
size_t                 fake_freertos_log_count(void);
const char            *fake_freertos_log_format_at(size_t index);
size_t                 fake_freertos_event_count(void);
fake_freertos_event_t  fake_freertos_event_at(size_t index);
QueueHandle_t          fake_freertos_queue(void);
SemaphoreHandle_t      fake_freertos_mutex(void);
TaskHandle_t           fake_freertos_reporter_task(void);
TaskHandle_t           fake_freertos_sampler_task(void);

#endif /* TEST_HOST_FAKE_FREERTOS_CONTROL_H */
