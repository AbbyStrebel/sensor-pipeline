#ifndef TEST_HOST_FAKE_FREERTOS_H
#define TEST_HOST_FAKE_FREERTOS_H

#include <stdint.h>

#define pdFALSE 0
#define pdTRUE 1
#define pdFAIL 0
#define pdPASS 1

#define portMAX_DELAY UINT32_MAX
#define pdMS_TO_TICKS(milliseconds) ((TickType_t)(milliseconds))

typedef int      BaseType_t;
typedef uint32_t TickType_t;
typedef unsigned UBaseType_t;

#endif /* TEST_HOST_FAKE_FREERTOS_H */
