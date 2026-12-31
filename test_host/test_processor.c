/**
 * @file test_processor.c
 * @brief Host-side unit tests for the pure processor logic.
 *
 * Built as a plain native (gcc) binary via the Makefile in this directory —
 * NOT through the ESP-IDF linux target. The `processor` component has zero IDF
 * dependencies, so compiling it natively lets the tests:
 *   - build in well under a second (no IDF component tree),
 *   - produce working gcov coverage data (the IDF linux-target runtime
 *     intercepts filesystem calls and prevents .gcda files being written),
 *   - run cleanly under valgrind.
 *
 * Uses vanilla Unity (RUN_TEST), so it is portable to any host toolchain.
 */
#include "processor.h"

#include "unity.h"

#include <float.h>
#include <math.h>
#include <stddef.h>

void setUp(void)
{
}
void tearDown(void)
{
}

static void test_window_validation_boundaries(void)
{
    TEST_ASSERT_EQUAL(PROCESSOR_ERR_BAD_WINDOW, processor_validate_window(0U));
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_validate_window(1U));
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_validate_window(PROCESSOR_MAX_WINDOW));
    TEST_ASSERT_EQUAL(PROCESSOR_ERR_BAD_WINDOW,
                      processor_validate_window(PROCESSOR_MAX_WINDOW + 1U));
}

static void test_bad_reinit_preserves_valid_filter(void)
{
    processor_filter_t f;
    float              out = 0.0F;
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_init(&f, 2U));
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_push(&f, 2.0F, &out));
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_push(&f, 4.0F, &out));

    TEST_ASSERT_EQUAL(PROCESSOR_ERR_BAD_WINDOW, processor_filter_init(&f, 0U));
    TEST_ASSERT_EQUAL_UINT(2U, f.window);
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_push(&f, 6.0F, &out));
    TEST_ASSERT_FLOAT_WITHIN(1e-5F, 5.0F, out);
}

static void test_init_rejects_null_and_bad_windows(void)
{
    processor_filter_t f;
    TEST_ASSERT_EQUAL(PROCESSOR_ERR_NULL_ARG, processor_filter_init(NULL, 4));
    TEST_ASSERT_EQUAL(PROCESSOR_ERR_BAD_WINDOW, processor_filter_init(&f, 0));
    TEST_ASSERT_EQUAL(PROCESSOR_ERR_BAD_WINDOW,
                      processor_filter_init(&f, PROCESSOR_MAX_WINDOW + 1U));
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_init(&f, 4));
}

static void test_push_rejects_null_args(void)
{
    processor_filter_t f;
    float              out = 0.0F;
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_init(&f, 4));
    TEST_ASSERT_EQUAL(PROCESSOR_ERR_NULL_ARG, processor_filter_push(NULL, 1.0F, &out));
    TEST_ASSERT_EQUAL(PROCESSOR_ERR_NULL_ARG, processor_filter_push(&f, 1.0F, NULL));
}

static void assert_filter_state_equal(const processor_filter_t *expected,
                                      const processor_filter_t *actual)
{
    TEST_ASSERT_EQUAL_UINT(expected->window, actual->window);
    TEST_ASSERT_EQUAL_UINT(expected->count, actual->count);
    TEST_ASSERT_EQUAL_UINT(expected->head, actual->head);
    TEST_ASSERT_EQUAL_MEMORY(&expected->running_sum, &actual->running_sum,
                             sizeof(expected->running_sum));
    for (size_t i = 0; i < PROCESSOR_MAX_WINDOW; ++i) {
        TEST_ASSERT_EQUAL_FLOAT(expected->samples[i], actual->samples[i]);
    }
}

static void assert_non_finite_inputs_preserve_state(processor_filter_t *f, float *out)
{
    static const float non_finite[] = {NAN, INFINITY, -INFINITY};

    for (size_t i = 0; i < sizeof(non_finite) / sizeof(non_finite[0]); ++i) {
        processor_filter_t expected_filter = *f;
        float              expected_out    = *out;

        TEST_ASSERT_EQUAL(PROCESSOR_ERR_NON_FINITE, processor_filter_push(f, non_finite[i], out));
        assert_filter_state_equal(&expected_filter, f);
        TEST_ASSERT_EQUAL_FLOAT(expected_out, *out);
    }
}

static void test_non_finite_input_preserves_empty_filter(void)
{
    processor_filter_t f;
    float              out = 17.0F;
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_init(&f, 3U));

    assert_non_finite_inputs_preserve_state(&f, &out);

    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_push(&f, 3.0F, &out));
    TEST_ASSERT_EQUAL_FLOAT(3.0F, out);
}

static void test_non_finite_input_preserves_partially_filled_filter(void)
{
    processor_filter_t f;
    float              out = 0.0F;
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_init(&f, 4U));
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_push(&f, 2.0F, &out));
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_push(&f, 4.0F, &out));
    TEST_ASSERT_EQUAL_FLOAT(3.0F, out);

    assert_non_finite_inputs_preserve_state(&f, &out);

    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_push(&f, 6.0F, &out));
    TEST_ASSERT_EQUAL_FLOAT(4.0F, out);
}

static void test_non_finite_input_preserves_full_filter(void)
{
    processor_filter_t f;
    float              out = 0.0F;
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_init(&f, 3U));
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_push(&f, 1.0F, &out));
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_push(&f, 2.0F, &out));
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_push(&f, 3.0F, &out));
    TEST_ASSERT_EQUAL_FLOAT(2.0F, out);

    assert_non_finite_inputs_preserve_state(&f, &out);

    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_push(&f, 4.0F, &out));
    TEST_ASSERT_EQUAL_FLOAT(3.0F, out);
}

static void test_non_finite_input_preserves_wrapped_filter(void)
{
    processor_filter_t f;
    float              out = 0.0F;
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_init(&f, 3U));
    for (size_t i = 1U; i <= 5U; ++i) {
        TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_push(&f, (float)i, &out));
    }
    TEST_ASSERT_EQUAL_FLOAT(4.0F, out);

    assert_non_finite_inputs_preserve_state(&f, &out);

    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_push(&f, 6.0F, &out));
    TEST_ASSERT_EQUAL_FLOAT(5.0F, out);
}

static void test_average_before_window_fills(void)
{
    processor_filter_t f;
    float              out = 0.0F;
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_init(&f, 4));

    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_push(&f, 2.0F, &out));
    TEST_ASSERT_FLOAT_WITHIN(1e-5F, 2.0F, out); /* avg of {2} */

    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_push(&f, 4.0F, &out));
    TEST_ASSERT_FLOAT_WITHIN(1e-5F, 3.0F, out); /* avg of {2,4} */
}

static void test_steady_state_slides_over_window(void)
{
    processor_filter_t f;
    float              out = 0.0F;
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_init(&f, 3));

    const float in[] = {1.0F, 2.0F, 3.0F, 4.0F, 5.0F};
    for (size_t i = 0; i < sizeof(in) / sizeof(in[0]); ++i) {
        TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_push(&f, in[i], &out));
    }
    /* last 3 samples = {3,4,5} -> 4.0 */
    TEST_ASSERT_FLOAT_WITHIN(1e-5F, 4.0F, out);
}

static void test_window_of_one_is_passthrough(void)
{
    processor_filter_t f;
    float              out = 0.0F;
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_init(&f, 1));
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_push(&f, 42.0F, &out));
    TEST_ASSERT_FLOAT_WITHIN(1e-5F, 42.0F, out);
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_push(&f, -7.0F, &out));
    TEST_ASSERT_FLOAT_WITHIN(1e-5F, -7.0F, out);
}

static void test_maximum_window_averages_all_samples(void)
{
    processor_filter_t f;
    float              out = 0.0F;
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_init(&f, PROCESSOR_MAX_WINDOW));

    for (size_t i = 0U; i < PROCESSOR_MAX_WINDOW; ++i) {
        TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_push(&f, (float)(i + 1U), &out));
    }

    TEST_ASSERT_EQUAL_UINT(PROCESSOR_MAX_WINDOW, f.count);
    TEST_ASSERT_FLOAT_WITHIN(1e-5F, ((float)PROCESSOR_MAX_WINDOW + 1.0F) / 2.0F, out);
}

static void test_reinitialization_resets_accumulated_state(void)
{
    processor_filter_t f;
    float              out = 0.0F;
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_init(&f, 3U));
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_push(&f, 10.0F, &out));
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_push(&f, 20.0F, &out));

    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_init(&f, 2U));
    TEST_ASSERT_EQUAL_UINT(0U, f.count);
    TEST_ASSERT_EQUAL_UINT(0U, f.head);
    TEST_ASSERT_EQUAL_DOUBLE(0.0, f.running_sum);
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_push(&f, -4.0F, &out));
    TEST_ASSERT_EQUAL_FLOAT(-4.0F, out);
}

static void test_long_ring_buffer_wrap_retains_latest_window(void)
{
    processor_filter_t f;
    float              out    = 0.0F;
    const size_t       window = 8U;
    const size_t       pushes = 1000U;
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_init(&f, window));

    for (size_t i = 1U; i <= pushes; ++i) {
        TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_push(&f, (float)i, &out));
    }

    TEST_ASSERT_EQUAL_UINT(window, f.count);
    TEST_ASSERT_EQUAL_UINT(pushes % window, f.head);
    TEST_ASSERT_FLOAT_WITHIN(1e-5F, 996.5F, out);
}

static void test_finite_numerical_boundaries_remain_finite(void)
{
    processor_filter_t f;
    float              out = 0.0F;
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_init(&f, 2U));

    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_push(&f, FLT_MAX, &out));
    TEST_ASSERT_EQUAL_FLOAT(FLT_MAX, out);
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_push(&f, -FLT_MAX, &out));
    TEST_ASSERT_EQUAL_FLOAT(0.0F, out);
    TEST_ASSERT_EQUAL(PROCESSOR_OK, processor_filter_push(&f, FLT_MIN, &out));
    TEST_ASSERT_TRUE(isfinite(out));
    TEST_ASSERT_FLOAT_WITHIN(FLT_MAX * 1e-6F, -FLT_MAX / 2.0F, out);
}

void run_runtime_safety_tests(void);

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_window_validation_boundaries);
    RUN_TEST(test_bad_reinit_preserves_valid_filter);
    RUN_TEST(test_init_rejects_null_and_bad_windows);
    RUN_TEST(test_push_rejects_null_args);
    RUN_TEST(test_non_finite_input_preserves_empty_filter);
    RUN_TEST(test_non_finite_input_preserves_partially_filled_filter);
    RUN_TEST(test_non_finite_input_preserves_full_filter);
    RUN_TEST(test_non_finite_input_preserves_wrapped_filter);
    RUN_TEST(test_average_before_window_fills);
    RUN_TEST(test_steady_state_slides_over_window);
    RUN_TEST(test_window_of_one_is_passthrough);
    RUN_TEST(test_maximum_window_averages_all_samples);
    RUN_TEST(test_reinitialization_resets_accumulated_state);
    RUN_TEST(test_long_ring_buffer_wrap_retains_latest_window);
    RUN_TEST(test_finite_numerical_boundaries_remain_finite);
    run_runtime_safety_tests();
    return UNITY_END();
}
