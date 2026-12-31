/**
 * @file sampler.h
 * @brief Timer-driven sampling task (producer).
 *
 * Wakes on a fixed period, generates one @ref sample_t, and sends it to the
 * queue it was given. All real "work" is trivial here on purpose — per
 * ADR-0001, logic lives in the host-tested `processor`, not in the task.
 */
#ifndef SAMPLER_H
#define SAMPLER_H

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Create a dormant sampler task.
 *
 * The task does not access @p out_queue or seed its periodic cadence until
 * sampler_activate() is called. On success, the caller owns the returned
 * dormant task and may delete it during startup rollback.
 *
 * @param out_queue  queue to send produced samples to (must be created by the
 *                   caller and sized for @ref sample_t items). Must not be NULL.
 * @param task       receives the created task handle (must not be NULL).
 * @return 0 on success, non-zero if an argument is invalid or the task could
 *         not be created. On failure, @p task is set to NULL.
 */
int sampler_create(QueueHandle_t out_queue, TaskHandle_t *task);

/**
 * @brief Activate a sampler task after the startup transaction commits.
 *
 * @param task  dormant task returned by sampler_create().
 */
void sampler_activate(TaskHandle_t task);

#ifdef __cplusplus
}
#endif

#endif /* SAMPLER_H */
