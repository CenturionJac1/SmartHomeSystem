
#include <stdbool.h>
#include <stdatomic.h>

#include "driver/ledc.h"
#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "Humidifier_Device.h"

#ifndef SMART_HOME_INTEGRATED
#include "esp_http_server.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "nvs_flash.h"
#include "protocol_examples_common.h"
#endif

#define SERVO_GPIO 7
#define REST_US 1500
#define PRESS_US 1600
#define PRESS_MS 250
#define RETURN_MS 350

static const char *TAG = "humidifier";

static SemaphoreHandle_t servo_ready;
static TaskHandle_t servo_task;

static atomic_bool servo_available = false;

static unsigned pulse_to_duty(unsigned pulse_us)
{
    return (pulse_us * 8192U + 10000U) / 20000U;
}

static esp_err_t set_servo_pulse(unsigned pulse_us)
{
    esp_err_t result = ledc_set_duty(
        LEDC_LOW_SPEED_MODE,
        LEDC_CHANNEL_0,
        pulse_to_duty(pulse_us)
    );

    if (result != ESP_OK) {
        return result;
    }

    return ledc_update_duty(
        LEDC_LOW_SPEED_MODE,
        LEDC_CHANNEL_0
    );
}

static void run_servo(void *arg)
{
    (void)arg;

    vTaskDelay(pdMS_TO_TICKS(RETURN_MS));
    xSemaphoreGive(servo_ready);

    while (true) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        esp_err_t press_result =
            set_servo_pulse(PRESS_US);

        if (press_result == ESP_OK) {
            vTaskDelay(pdMS_TO_TICKS(PRESS_MS));
        }

        esp_err_t rest_result =
            set_servo_pulse(REST_US);

        if (rest_result != ESP_OK) {
            ESP_LOGE(
                TAG,
                "Servo failed to return: %s",
                esp_err_to_name(rest_result)
            );

            atomic_store(&servo_available, false);

            ledc_stop(
                LEDC_LOW_SPEED_MODE,
                LEDC_CHANNEL_0,
                0
            );

            vTaskDelete(NULL);
            return;
        }

        if (press_result != ESP_OK) {
            ESP_LOGE(
                TAG,
                "Servo press failed: %s",
                esp_err_to_name(press_result)
            );
        }

        vTaskDelay(pdMS_TO_TICKS(RETURN_MS));

        xSemaphoreGive(servo_ready);
    }
}

esp_err_t HumidifierDevice_Init(void)
{
    if (servo_ready != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    const ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_13_BIT,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = 50,
        .clk_cfg = LEDC_AUTO_CLK,
    };

    const ledc_channel_config_t channel = {
        .gpio_num = SERVO_GPIO,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .timer_sel = LEDC_TIMER_0,
        .duty = pulse_to_duty(REST_US),
    };

    esp_err_t err = ledc_timer_config(&timer);

    if (err != ESP_OK) {
        return err;
    }

    err = ledc_channel_config(&channel);

    if (err != ESP_OK) {
        return err;
    }

    servo_ready = xSemaphoreCreateBinary();

    if (servo_ready == NULL) {
        ledc_stop(
            LEDC_LOW_SPEED_MODE,
            LEDC_CHANNEL_0,
            0
        );

        return ESP_ERR_NO_MEM;
    }

    BaseType_t result = xTaskCreate(
        run_servo,
        "mist_servo",
        3072,
        NULL,
        5,
        &servo_task
    );

    if (result != pdPASS) {
        vSemaphoreDelete(servo_ready);
        servo_ready = NULL;

        ledc_stop(
            LEDC_LOW_SPEED_MODE,
            LEDC_CHANNEL_0,
            0
        );

        return ESP_ERR_NO_MEM;
    }

    atomic_store(&servo_available, true);

    ESP_LOGI(TAG, "Humidifier device initialized");

    return ESP_OK;
}

esp_err_t HumidifierDevice_Toggle(void)
{
    if (!atomic_load(&servo_available) ||
        servo_ready == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    if (xSemaphoreTake(servo_ready, 0) != pdTRUE) {
        return ESP_ERR_INVALID_STATE;
    }

    xTaskNotifyGive(servo_task);

    return ESP_OK;
}

bool HumidifierDevice_IsAvailable(void)
{
    return atomic_load(&servo_available);
}

bool HumidifierDevice_IsBusy(void)
{
    if (!HumidifierDevice_IsAvailable() ||
        servo_ready == NULL) {
        return false;
    }

    return uxSemaphoreGetCount(servo_ready) == 0;
}

#ifndef SMART_HOME_INTEGRATED

static void start_network(void)
{
    esp_err_t result = nvs_flash_init();

    if (result == ESP_ERR_NVS_NO_FREE_PAGES ||
        result == ESP_ERR_NVS_NEW_VERSION_FOUND) {

        ESP_ERROR_CHECK(nvs_flash_erase());

        result = nvs_flash_init();
    }

    ESP_ERROR_CHECK(result);
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    ESP_ERROR_CHECK(example_connect());
}

static esp_err_t handle_toggle(httpd_req_t *req)
{
    esp_err_t result = HumidifierDevice_Toggle();

    if (result != ESP_OK) {
        httpd_resp_set_status(req, "409 Conflict");

        return httpd_resp_sendstr(
            req,
            "Servo unavailable"
        );
    }

    httpd_resp_set_status(req, "202 Accepted");

    return httpd_resp_sendstr(
        req,
        "MIST press requested"
    );
}

void app_main(void)
{
    ESP_ERROR_CHECK(HumidifierDevice_Init());

    start_network();

    httpd_handle_t server = NULL;

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();

    const httpd_uri_t toggle_uri = {
        .uri = "/humidifier/toggle",
        .method = HTTP_POST,
        .handler = handle_toggle,
    };

    ESP_ERROR_CHECK(httpd_start(&server, &config));

    ESP_ERROR_CHECK(
        httpd_register_uri_handler(server, &toggle_uri)
    );
}

#endif
