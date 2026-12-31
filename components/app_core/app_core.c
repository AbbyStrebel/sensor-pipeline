/**
 * @file app_core.c
 * @brief Composition root: creates the shared queue and mutex-protected config,
 *        then starts the sampler (producer) and reporter (consumer) tasks.
 *
 * Keeping this wiring in one place (instead of in app_main or inside the tasks)
 * makes the data flow obvious and keeps each task ignorant of the other — they
 * only know about the queue between them.
 */
#include "app_core.h"

#include "reporter.h"
#include "sample.h"
#include "sampler.h"

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "esp_log.h"

static const char *TAG = "app_core";

/** How many samples the queue can hold before the producer starts dropping. */
#define QUEUE_LENGTH 8

/** Default moving-average window the reporter starts with. */
#define DEFAULT_WINDOW 8

/* Statically owned shared config. Static storage (not stack) because the
 * reporter uses it for the program's life after startup commits. */
static reporter_config_t s_config;

int app_core_start(void)
{
    QueueHandle_t     queue         = NULL;
    SemaphoreHandle_t config_mutex  = NULL;
    TaskHandle_t      reporter_task = NULL;
    TaskHandle_t      sampler_task  = NULL;

    /* Every fallible operation completes before either task is activated. */
    queue = xQueueCreate(QUEUE_LENGTH, sizeof(sample_t));
    if (queue == NULL) {
        ESP_LOGE(TAG, "failed to create queue");
        goto fail;
    }

    config_mutex = xSemaphoreCreateMutex();
    if (config_mutex == NULL) {
        ESP_LOGE(TAG, "failed to create config mutex");
        goto fail;
    }

    if (reporter_config_init(&s_config, config_mutex, DEFAULT_WINDOW) != 0) {
        ESP_LOGE(TAG, "failed to initialize reporter config");
        goto fail;
    }

    if (reporter_create(queue, &s_config, &reporter_task) != 0) {
        goto fail;
    }

    if (sampler_create(queue, &sampler_task) != 0) {
        goto fail;
    }

    /* Commit: activation cannot fail, and reporter is made ready first. */
    reporter_activate(reporter_task);
    sampler_activate(sampler_task);

    ESP_LOGI(TAG, "pipeline running (queue_len=%d, window=%d)", QUEUE_LENGTH, DEFAULT_WINDOW);
    return 0;

fail:
    /* Dormant tasks cannot touch shared resources, so deleting tasks before
     * their dependencies makes rollback safe on both single- and dual-core
     * targets. */
    if (sampler_task != NULL) {
        vTaskDelete(sampler_task);
        sampler_task = NULL;
    }
    if (reporter_task != NULL) {
        vTaskDelete(reporter_task);
        reporter_task = NULL;
    }
    if (config_mutex != NULL) {
        vSemaphoreDelete(config_mutex);
        config_mutex = NULL;
    }
    if (queue != NULL) {
        vQueueDelete(queue);
        queue = NULL;
    }
    s_config.lock   = NULL;
    s_config.window = 0U;
    return 1;
}
