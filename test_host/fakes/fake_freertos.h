#ifndef TEST_HOST_FAKE_FREERTOS_CONTROL_H
#define TEST_HOST_FAKE_FREERTOS_CONTROL_H

#include "freertos/queue.h"
#include "freertos/semphr.h"

#include <stddef.h>

void              fake_freertos_reset(void);
void              fake_freertos_set_take_result(BaseType_t result);
void              fake_freertos_set_give_result(BaseType_t result);
void              fake_freertos_set_task_create_result(BaseType_t result);
size_t            fake_freertos_take_calls(void);
size_t            fake_freertos_give_calls(void);
size_t            fake_freertos_task_create_calls(void);
QueueHandle_t     fake_freertos_queue(void);
SemaphoreHandle_t fake_freertos_mutex(void);

#endif /* TEST_HOST_FAKE_FREERTOS_CONTROL_H */
