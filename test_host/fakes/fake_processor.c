#include "fake_processor.h"

static size_t s_init_calls;
static size_t s_push_calls;
static size_t s_fail_init_call;
static size_t s_fail_push_call;
static size_t s_window_at_last_push;

processor_status_t __real_processor_filter_init(processor_filter_t *filter, size_t window);
processor_status_t __real_processor_filter_push(processor_filter_t *filter, float in, float *out);

void fake_processor_reset(void)
{
    s_init_calls          = 0U;
    s_push_calls          = 0U;
    s_fail_init_call      = 0U;
    s_fail_push_call      = 0U;
    s_window_at_last_push = 0U;
}

void fake_processor_fail_init_on_call(size_t call)
{
    s_fail_init_call = call;
}

void fake_processor_fail_push_on_call(size_t call)
{
    s_fail_push_call = call;
}

size_t fake_processor_init_calls(void)
{
    return s_init_calls;
}

size_t fake_processor_push_calls(void)
{
    return s_push_calls;
}

size_t fake_processor_window_at_last_push(void)
{
    return s_window_at_last_push;
}

processor_status_t __wrap_processor_filter_init(processor_filter_t *filter, size_t window)
{
    s_init_calls++;
    if (s_init_calls == s_fail_init_call) {
        return PROCESSOR_ERR_BAD_WINDOW;
    }
    return __real_processor_filter_init(filter, window);
}

processor_status_t __wrap_processor_filter_push(processor_filter_t *filter, float in, float *out)
{
    s_push_calls++;
    if (filter != NULL) {
        s_window_at_last_push = filter->window;
    }
    if (s_push_calls == s_fail_push_call) {
        return PROCESSOR_ERR_NULL_ARG;
    }
    return __real_processor_filter_push(filter, in, out);
}
