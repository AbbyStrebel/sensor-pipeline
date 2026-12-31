#ifndef TEST_HOST_FAKE_PROCESSOR_CONTROL_H
#define TEST_HOST_FAKE_PROCESSOR_CONTROL_H

#include "processor.h"

#include <stddef.h>

void   fake_processor_reset(void);
void   fake_processor_fail_init_on_call(size_t call);
void   fake_processor_fail_push_on_call(size_t call);
size_t fake_processor_init_calls(void);
size_t fake_processor_push_calls(void);
size_t fake_processor_window_at_last_push(void);

#endif /* TEST_HOST_FAKE_PROCESSOR_CONTROL_H */
