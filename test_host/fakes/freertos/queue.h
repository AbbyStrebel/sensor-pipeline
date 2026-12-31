#ifndef TEST_HOST_FAKE_QUEUE_H
#define TEST_HOST_FAKE_QUEUE_H

#include "freertos/FreeRTOS.h"

typedef void *QueueHandle_t;

BaseType_t xQueueReceive(QueueHandle_t queue, void *item, TickType_t ticks_to_wait);

#endif /* TEST_HOST_FAKE_QUEUE_H */
