/**
 * @file reporter.h
 * @brief Consumer task: drains samples from a queue, smooths them with the
 *        (host-tested) processor filter, and logs the result.
 */
#ifndef REPORTER_H
#define REPORTER_H

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Shared, mutable configuration read by the reporter.
 *
 * Demonstrates protecting shared state with a mutex: another task (or a future
 * console command) could change `window` at runtime, so every access is guarded
 * by `lock`.
 */
typedef struct {
    SemaphoreHandle_t lock;   /**< mutex guarding the fields below */
    size_t            window; /**< moving-average window size      */
} reporter_config_t;

/**
 * @brief Initialise reporter configuration before sharing it with a task.
 *
 * The caller retains ownership of @p lock and must keep it valid while the
 * configuration is in use. Rejected input leaves @p config unchanged.
 *
 * @param config  configuration to initialise (must not be NULL).
 * @param lock    existing mutex that will guard runtime access (must not be NULL).
 * @param window  moving-average window in the processor's supported range.
 * @return 0 on success, non-zero for a null argument or invalid window.
 */
int reporter_config_init(reporter_config_t *config, SemaphoreHandle_t lock, size_t window);

/**
 * @brief Change the reporter window under the configuration mutex.
 *
 * Rejected input or failure to acquire the mutex leaves the current window
 * unchanged.
 *
 * @param config  initialised shared configuration (must not be NULL).
 * @param window  moving-average window in the processor's supported range.
 * @return 0 on success, non-zero for invalid input or a mutex failure.
 */
int reporter_config_update_window(reporter_config_t *config, size_t window);

/**
 * @brief Create a dormant reporter task.
 *
 * The initial configuration is read and validated, and the processor filter is
 * prepared before task creation. The task does not access @p in_queue or
 * @p config until reporter_activate() is called. On success, the caller owns
 * the returned dormant task and may delete it during startup rollback.
 *
 * @param in_queue  queue to receive samples from (must not be NULL).
 * @param config    initialised shared configuration (must not be NULL).
 * @param task      receives the created task handle (must not be NULL).
 * @return 0 on success, non-zero for invalid configuration, a mutex failure,
 *         processor initialization failure, or task-creation failure. On
 *         failure, @p task is set to NULL.
 */
int reporter_create(QueueHandle_t in_queue, reporter_config_t *config, TaskHandle_t *task);

/**
 * @brief Activate a reporter task after the startup transaction commits.
 *
 * @param task  dormant task returned by reporter_create().
 */
void reporter_activate(TaskHandle_t task);

#ifdef __cplusplus
}
#endif

#endif /* REPORTER_H */
