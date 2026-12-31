/**
 * @file test_runtime_safety.c
 * @brief Host tests for reporter configuration and transactional startup.
 */
#include "app_core.h"
#include "reporter.h"

#include "fake_freertos.h"
#include "processor.h"
#include "unity.h"

static void assert_events(const fake_freertos_event_t *expected, size_t count)
{
    TEST_ASSERT_EQUAL_UINT(count, fake_freertos_event_count());
    for (size_t i = 0; i < count; ++i) {
        TEST_ASSERT_EQUAL_INT(expected[i], fake_freertos_event_at(i));
    }
}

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

static void test_reporter_create_validates_config_before_task_creation(void)
{
    reporter_config_t config = {
        .lock   = NULL,
        .window = 4U,
    };
    TaskHandle_t task = fake_freertos_reporter_task();
    fake_freertos_reset();

    TEST_ASSERT_NOT_EQUAL(0, reporter_create(fake_freertos_queue(), &config, &task));
    TEST_ASSERT_NULL(task);
    TEST_ASSERT_EQUAL_UINT(0U, fake_freertos_task_create_calls());

    config.lock   = fake_freertos_mutex();
    config.window = 0U;
    TEST_ASSERT_NOT_EQUAL(0, reporter_create(fake_freertos_queue(), &config, &task));
    TEST_ASSERT_EQUAL_UINT(0U, fake_freertos_task_create_calls());

    config.window = PROCESSOR_MAX_WINDOW + 1U;
    TEST_ASSERT_NOT_EQUAL(0, reporter_create(fake_freertos_queue(), &config, &task));
    TEST_ASSERT_EQUAL_UINT(0U, fake_freertos_task_create_calls());
}

static void test_reporter_create_returns_dormant_task_for_valid_config(void)
{
    reporter_config_t config;
    TaskHandle_t      task = NULL;
    fake_freertos_reset();
    TEST_ASSERT_EQUAL_INT(0, reporter_config_init(&config, fake_freertos_mutex(), 4U));

    TEST_ASSERT_EQUAL_INT(0, reporter_create(fake_freertos_queue(), &config, &task));
    TEST_ASSERT_EQUAL_PTR(fake_freertos_reporter_task(), task);
    TEST_ASSERT_EQUAL_UINT(1U, fake_freertos_task_create_calls());
    TEST_ASSERT_EQUAL_UINT(3U, fake_freertos_event_count());
    TEST_ASSERT_EQUAL_INT(FAKE_EVENT_REPORTER_TASK_CREATE, fake_freertos_event_at(2U));
}

static void test_reporter_create_reports_task_create_failure(void)
{
    reporter_config_t config;
    TaskHandle_t      task = fake_freertos_reporter_task();
    fake_freertos_reset();
    TEST_ASSERT_EQUAL_INT(0, reporter_config_init(&config, fake_freertos_mutex(), 4U));
    fake_freertos_fail_on(FAKE_EVENT_REPORTER_TASK_CREATE);

    TEST_ASSERT_NOT_EQUAL(0, reporter_create(fake_freertos_queue(), &config, &task));
    TEST_ASSERT_NULL(task);
    TEST_ASSERT_EQUAL_UINT(1U, fake_freertos_task_create_calls());
}

static void test_app_start_commits_only_after_all_acquisitions(void)
{
    static const fake_freertos_event_t expected[] = {
        FAKE_EVENT_QUEUE_CREATE,         FAKE_EVENT_MUTEX_CREATE,
        FAKE_EVENT_MUTEX_TAKE,           FAKE_EVENT_MUTEX_GIVE,
        FAKE_EVENT_REPORTER_TASK_CREATE, FAKE_EVENT_SAMPLER_TASK_CREATE,
        FAKE_EVENT_REPORTER_ACTIVATE,    FAKE_EVENT_SAMPLER_ACTIVATE,
    };
    fake_freertos_reset();

    TEST_ASSERT_EQUAL_INT(0, app_core_start());
    assert_events(expected, sizeof(expected) / sizeof(expected[0]));
}

static void test_app_start_queue_failure_activates_nothing(void)
{
    static const fake_freertos_event_t expected[] = {FAKE_EVENT_QUEUE_CREATE};
    fake_freertos_reset();
    fake_freertos_fail_on(FAKE_EVENT_QUEUE_CREATE);

    TEST_ASSERT_NOT_EQUAL(0, app_core_start());
    assert_events(expected, sizeof(expected) / sizeof(expected[0]));
}

static void test_app_start_mutex_failure_deletes_queue(void)
{
    static const fake_freertos_event_t expected[] = {
        FAKE_EVENT_QUEUE_CREATE,
        FAKE_EVENT_MUTEX_CREATE,
        FAKE_EVENT_QUEUE_DELETE,
    };
    fake_freertos_reset();
    fake_freertos_fail_on(FAKE_EVENT_MUTEX_CREATE);

    TEST_ASSERT_NOT_EQUAL(0, app_core_start());
    assert_events(expected, sizeof(expected) / sizeof(expected[0]));
}

static void test_app_start_lock_failure_deletes_resources_without_activation(void)
{
    static const fake_freertos_event_t expected[] = {
        FAKE_EVENT_QUEUE_CREATE, FAKE_EVENT_MUTEX_CREATE, FAKE_EVENT_MUTEX_TAKE,
        FAKE_EVENT_MUTEX_DELETE, FAKE_EVENT_QUEUE_DELETE,
    };
    fake_freertos_reset();
    fake_freertos_fail_on(FAKE_EVENT_MUTEX_TAKE);

    TEST_ASSERT_NOT_EQUAL(0, app_core_start());
    assert_events(expected, sizeof(expected) / sizeof(expected[0]));
}

static void test_app_start_reporter_failure_deletes_resources_without_activation(void)
{
    static const fake_freertos_event_t expected[] = {
        FAKE_EVENT_QUEUE_CREATE, FAKE_EVENT_MUTEX_CREATE,         FAKE_EVENT_MUTEX_TAKE,
        FAKE_EVENT_MUTEX_GIVE,   FAKE_EVENT_REPORTER_TASK_CREATE, FAKE_EVENT_MUTEX_DELETE,
        FAKE_EVENT_QUEUE_DELETE,
    };
    fake_freertos_reset();
    fake_freertos_fail_on(FAKE_EVENT_REPORTER_TASK_CREATE);

    TEST_ASSERT_NOT_EQUAL(0, app_core_start());
    assert_events(expected, sizeof(expected) / sizeof(expected[0]));
}

static void test_app_start_sampler_failure_deletes_task_before_resources(void)
{
    static const fake_freertos_event_t expected[] = {
        FAKE_EVENT_QUEUE_CREATE,         FAKE_EVENT_MUTEX_CREATE,
        FAKE_EVENT_MUTEX_TAKE,           FAKE_EVENT_MUTEX_GIVE,
        FAKE_EVENT_REPORTER_TASK_CREATE, FAKE_EVENT_SAMPLER_TASK_CREATE,
        FAKE_EVENT_REPORTER_TASK_DELETE, FAKE_EVENT_MUTEX_DELETE,
        FAKE_EVENT_QUEUE_DELETE,
    };
    fake_freertos_reset();
    fake_freertos_fail_on(FAKE_EVENT_SAMPLER_TASK_CREATE);

    TEST_ASSERT_NOT_EQUAL(0, app_core_start());
    assert_events(expected, sizeof(expected) / sizeof(expected[0]));
}

void run_runtime_safety_tests(void)
{
    RUN_TEST(test_config_init_accepts_valid_values);
    RUN_TEST(test_config_init_rejects_invalid_values_without_mutation);
    RUN_TEST(test_config_update_is_locked);
    RUN_TEST(test_config_update_rejects_bad_window_before_locking);
    RUN_TEST(test_config_update_preserves_window_on_lock_failure);
    RUN_TEST(test_config_update_restores_window_on_unlock_failure);
    RUN_TEST(test_reporter_create_validates_config_before_task_creation);
    RUN_TEST(test_reporter_create_returns_dormant_task_for_valid_config);
    RUN_TEST(test_reporter_create_reports_task_create_failure);
    RUN_TEST(test_app_start_commits_only_after_all_acquisitions);
    RUN_TEST(test_app_start_queue_failure_activates_nothing);
    RUN_TEST(test_app_start_mutex_failure_deletes_queue);
    RUN_TEST(test_app_start_lock_failure_deletes_resources_without_activation);
    RUN_TEST(test_app_start_reporter_failure_deletes_resources_without_activation);
    RUN_TEST(test_app_start_sampler_failure_deletes_task_before_resources);
}
