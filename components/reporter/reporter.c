/**
 * @file reporter.c
 * @brief Consumer task: receives samples, filters them, logs the result.
 */
#include "reporter.h"

#include "sample.h"

#include "processor.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_log.h"

static const char *TAG = "reporter";

/** Stack depth (in words) for the reporter task. */
#define REPORTER_STACK_WORDS 2048

/** Priority of the reporter task. Lower than the sampler so the producer is
 *  never starved; the reporter catches up while the sampler sleeps. */
#define REPORTER_PRIORITY 4

typedef struct {
    QueueHandle_t      in_queue;
    reporter_config_t *config;
    processor_filter_t filter;
    size_t             initial_window;
} reporter_context_t;

static reporter_context_t s_context;

static int read_window(reporter_config_t *config, size_t *window)
{
    if (config == NULL || config->lock == NULL || window == NULL) {
        return 1;
    }

    if (xSemaphoreTake(config->lock, portMAX_DELAY) != pdTRUE) {
        return 1;
    }

    size_t             candidate = config->window;
    processor_status_t status    = processor_validate_window(candidate);
    BaseType_t         gave      = xSemaphoreGive(config->lock);
    if (status != PROCESSOR_OK || gave != pdTRUE) {
        return 1;
    }

    *window = candidate;
    return 0;
}

int reporter_config_init(reporter_config_t *config, SemaphoreHandle_t lock, size_t window)
{
    if (config == NULL || lock == NULL || processor_validate_window(window) != PROCESSOR_OK) {
        return 1;
    }

    config->lock   = lock;
    config->window = window;
    return 0;
}

int reporter_config_update_window(reporter_config_t *config, size_t window)
{
    if (config == NULL || config->lock == NULL ||
        processor_validate_window(window) != PROCESSOR_OK) {
        return 1;
    }

    if (xSemaphoreTake(config->lock, portMAX_DELAY) != pdTRUE) {
        return 1;
    }

    size_t old_window = config->window;
    config->window    = window;
    if (xSemaphoreGive(config->lock) != pdTRUE) {
        config->window = old_window;
        return 1;
    }

    return 0;
}

static void reporter_task(void *arg)
{
    (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

    reporter_context_t *context        = (reporter_context_t *)arg;
    processor_filter_t *filter         = &context->filter;
    size_t              current_window = context->initial_window;
    processor_status_t  status;

    for (;;) {
        sample_t s;

        /* Block until a sample arrives. portMAX_DELAY = wait forever; while
         * blocked, this task consumes zero CPU and the scheduler runs others.
         * This is the heart of event-driven RTOS design: don't poll, block. */
        if (xQueueReceive(context->in_queue, &s, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        size_t w;
        if (read_window(context->config, &w) != 0) {
            ESP_LOGW(TAG, "failed to read config; keeping window %u", (unsigned)current_window);
        } else if (w != current_window) {
            status = processor_filter_init(filter, w);
            if (status == PROCESSOR_OK) {
                current_window = w;
                ESP_LOGI(TAG, "window changed to %u", (unsigned)current_window);
            } else {
                ESP_LOGE(TAG, "rejected window %u: %d", (unsigned)w, (int)status);
            }
        }

        /* Delegate the actual math to the host-tested pure logic (ADR-0001). */
        float smoothed;
        status = processor_filter_push(filter, s.value, &smoothed);
        if (status != PROCESSOR_OK) {
            ESP_LOGE(TAG, "filter push failed: %d", (int)status);
            continue;
        }

        ESP_LOGI(TAG, "seq=%u raw=%.3f smoothed=%.3f", (unsigned)s.seq, (double)s.value,
                 (double)smoothed);
    }
}

int reporter_create(QueueHandle_t in_queue, reporter_config_t *config, TaskHandle_t *task)
{
    if (task != NULL) {
        *task = NULL;
    }
    if (in_queue == NULL || config == NULL || task == NULL) {
        ESP_LOGE(TAG, "null arg");
        return 1;
    }

    size_t initial_window;
    if (read_window(config, &initial_window) != 0) {
        ESP_LOGE(TAG, "invalid initial config");
        return 1;
    }

    processor_filter_t initial_filter;
    processor_status_t status = processor_filter_init(&initial_filter, initial_window);
    if (status != PROCESSOR_OK) {
        ESP_LOGE(TAG, "failed to initialize filter: %d", (int)status);
        return 1;
    }

    s_context.in_queue       = in_queue;
    s_context.config         = config;
    s_context.filter         = initial_filter;
    s_context.initial_window = initial_window;

    TaskHandle_t created = NULL;
    BaseType_t   ok      = xTaskCreate(reporter_task, "reporter", REPORTER_STACK_WORDS, &s_context,
                                       REPORTER_PRIORITY, &created);
    if (ok != pdPASS) {
        ESP_LOGE(TAG, "failed to create reporter task");
        return 1;
    }

    *task = created;
    return 0;
}

void reporter_activate(TaskHandle_t task)
{
    ESP_LOGI(TAG, "reporter started");
    (void)xTaskNotifyGive(task);
}
