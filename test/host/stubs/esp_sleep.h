#pragma once
#include <cstdint>
typedef int esp_err_t;
esp_err_t esp_sleep_enable_timer_wakeup(uint64_t); esp_err_t esp_light_sleep_start();
esp_err_t esp_sleep_enable_gpio_wakeup(); esp_err_t gpio_wakeup_enable(int, int);
#define GPIO_INTR_HIGH_LEVEL 5
#define GPIO_INTR_LOW_LEVEL 4
enum esp_sleep_wakeup_cause_t { ESP_SLEEP_WAKEUP_UNDEFINED, ESP_SLEEP_WAKEUP_TIMER };
esp_sleep_wakeup_cause_t esp_sleep_get_wakeup_cause();
