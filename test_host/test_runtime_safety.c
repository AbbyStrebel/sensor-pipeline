/**
 * @file test_runtime_safety.c
 * @brief Host tests for reporter configuration and startup validation.
 */
#include "reporter.h"

#include "fake_freertos.h"
#include "processor.h"
#include "unity.h"

static void test_config_init_accepts_valid_values(void)
{
    reporter_config_t config = {0};
    SemaphoreHandle_t lock   = fake_freertos_mutex();

    TEST_ASSERT_EQUAL_INT(0, reporter_config_init(&config, lock, PROCESSOR_MAX_WINDOW));
    TEST_ASSERT_EQUAL_PTR(lock, config.lock);
    TEST_ASSERT_EQUAL_UINT(PROCESSOR_MAX_WINDOW, config.window);
}

static void test_config_init_rejects_invalid_values_without_mutation(void)
{
    reporter_config_t config = {
        .lock   = fake_freertos_mutex(),
        .window = 7U,
    };

    TEST_ASSERT_NOT_EQUAL(0, reporter_config_init(&config, NULL, 4U));
    TEST_ASSERT_EQUAL_PTR(fake_freertos_mutex(), config.lock);
    TEST_ASSERT_EQUAL_UINT(7U, config.window);

    TEST_ASSERT_NOT_EQUAL(0, reporter_config_init(&config, fake_freertos_mutex(), 0U));
    TEST_ASSERT_EQUAL_PTR(fake_freertos_mutex(), config.lock);
    TEST_ASSERT_EQUAL_UINT(7U, config.window);

    TEST_ASSERT_NOT_EQUAL(
        0, reporter_config_init(&config, fake_freertos_mutex(), PROCESSOR_MAX_WINDOW + 1U));
    TEST_ASSERT_EQUAL_UINT(7U, config.window);
}

static void test_config_update_is_locked(void)
{
    reporter_config_t config;
    fake_freertos_reset();
    TEST_ASSERT_EQUAL_INT(0, reporter_config_init(&config, fake_freertos_mutex(), 4U));

    TEST_ASSERT_EQUAL_INT(0, reporter_config_update_window(&config, 8U));
    TEST_ASSERT_EQUAL_UINT(8U, config.window);
    TEST_ASSERT_EQUAL_UINT(1U, fake_freertos_take_calls());
    TEST_ASSERT_EQUAL_UINT(1U, fake_freertos_give_calls());
}

static void test_config_update_rejects_bad_window_before_locking(void)
{
    reporter_config_t config;
    fake_freertos_reset();
    TEST_ASSERT_EQUAL_INT(0, reporter_config_init(&config, fake_freertos_mutex(), 4U));

    TEST_ASSERT_NOT_EQUAL(0, reporter_config_update_window(&config, 0U));
    TEST_ASSERT_EQUAL_UINT(4U, config.window);
    TEST_ASSERT_EQUAL_UINT(0U, fake_freertos_take_calls());
    TEST_ASSERT_EQUAL_UINT(0U, fake_freertos_give_calls());
}

static void test_config_update_preserves_window_on_lock_failure(void)
{
    reporter_config_t config;
    fake_freertos_reset();
    TEST_ASSERT_EQUAL_INT(0, reporter_config_init(&config, fake_freertos_mutex(), 4U));
    fake_freertos_set_take_result(pdFALSE);

    TEST_ASSERT_NOT_EQUAL(0, reporter_config_update_window(&config, 8U));
    TEST_ASSERT_EQUAL_UINT(4U, config.window);
    TEST_ASSERT_EQUAL_UINT(1U, fake_freertos_take_calls());
    TEST_ASSERT_EQUAL_UINT(0U, fake_freertos_give_calls());
}

static void test_config_update_restores_window_on_unlock_failure(void)
{
    reporter_config_t config;
    fake_freertos_reset();
    TEST_ASSERT_EQUAL_INT(0, reporter_config_init(&config, fake_freertos_mutex(), 4U));
    fake_freertos_set_give_result(pdFALSE);

    TEST_ASSERT_NOT_EQUAL(0, reporter_config_update_window(&config, 8U));
    TEST_ASSERT_EQUAL_UINT(4U, config.window);
    TEST_ASSERT_EQUAL_UINT(1U, fake_freertos_take_calls());
    TEST_ASSERT_EQUAL_UINT(1U, fake_freertos_give_calls());
}

static void test_reporter_start_validates_config_before_task_creation(void)
{
    reporter_config_t config = {
        .lock   = NULL,
        .window = 4U,
    };
    fake_freertos_reset();

    TEST_ASSERT_NOT_EQUAL(0, reporter_start(fake_freertos_queue(), &config));
    TEST_ASSERT_EQUAL_UINT(0U, fake_freertos_task_create_calls());

    config.lock   = fake_freertos_mutex();
    config.window = 0U;
    TEST_ASSERT_NOT_EQUAL(0, reporter_start(fake_freertos_queue(), &config));
    TEST_ASSERT_EQUAL_UINT(0U, fake_freertos_task_create_calls());

    config.window = PROCESSOR_MAX_WINDOW + 1U;
    TEST_ASSERT_NOT_EQUAL(0, reporter_start(fake_freertos_queue(), &config));
    TEST_ASSERT_EQUAL_UINT(0U, fake_freertos_task_create_calls());
}

static void test_reporter_start_creates_task_for_valid_config(void)
{
    reporter_config_t config;
    fake_freertos_reset();
    TEST_ASSERT_EQUAL_INT(0, reporter_config_init(&config, fake_freertos_mutex(), 4U));

    TEST_ASSERT_EQUAL_INT(0, reporter_start(fake_freertos_queue(), &config));
    TEST_ASSERT_EQUAL_UINT(1U, fake_freertos_task_create_calls());
}

static void test_reporter_start_reports_task_create_failure(void)
{
    reporter_config_t config;
    fake_freertos_reset();
    TEST_ASSERT_EQUAL_INT(0, reporter_config_init(&config, fake_freertos_mutex(), 4U));
    fake_freertos_set_task_create_result(pdFAIL);

    TEST_ASSERT_NOT_EQUAL(0, reporter_start(fake_freertos_queue(), &config));
    TEST_ASSERT_EQUAL_UINT(1U, fake_freertos_task_create_calls());
}

void run_runtime_safety_tests(void)
{
    RUN_TEST(test_config_init_accepts_valid_values);
    RUN_TEST(test_config_init_rejects_invalid_values_without_mutation);
    RUN_TEST(test_config_update_is_locked);
    RUN_TEST(test_config_update_rejects_bad_window_before_locking);
    RUN_TEST(test_config_update_preserves_window_on_lock_failure);
    RUN_TEST(test_config_update_restores_window_on_unlock_failure);
    RUN_TEST(test_reporter_start_validates_config_before_task_creation);
    RUN_TEST(test_reporter_start_creates_task_for_valid_config);
    RUN_TEST(test_reporter_start_reports_task_create_failure);
}
