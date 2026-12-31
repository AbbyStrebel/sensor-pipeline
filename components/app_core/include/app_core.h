/**
 * @file app_core.h
 * @brief Composition root: creates shared queues/mutexes and starts the
 *        sampler + reporter tasks. Keeps wiring out of app_main.
 */
#ifndef APP_CORE_H
#define APP_CORE_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Build and start the complete sensor pipeline transactionally.
 *
 * On success, both tasks and their shared resources remain active for the
 * application lifetime. On failure, neither task is activated and every queue,
 * mutex, and dormant task created by this call is deleted.
 *
 * @return 0 on success, non-zero when startup fails.
 */
int app_core_start(void);

#ifdef __cplusplus
}
#endif

#endif /* APP_CORE_H */
