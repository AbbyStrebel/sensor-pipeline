#ifndef TEST_HOST_FAKE_ESP_LOG_H
#define TEST_HOST_FAKE_ESP_LOG_H

void fake_esp_log(const char *level, const char *tag, const char *format, ...);

#define ESP_LOGE(tag, format, ...) fake_esp_log("E", tag, format, ##__VA_ARGS__)
#define ESP_LOGW(tag, format, ...) fake_esp_log("W", tag, format, ##__VA_ARGS__)
#define ESP_LOGI(tag, format, ...) fake_esp_log("I", tag, format, ##__VA_ARGS__)

#endif /* TEST_HOST_FAKE_ESP_LOG_H */
