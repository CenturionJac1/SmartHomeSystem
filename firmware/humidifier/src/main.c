
#include <stdbool.h>
#include <stdint.h>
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

#define SERVO_1_GPIO 7
#define SERVO_2_GPIO 8

#define REST_US 1500
#define PRESS_US 1600
#define PRESS_MS 250
#define RETURN_MS 350

static const char *TAG = "humidifier";

typedef struct {
    uint8_t id;
    int gpio;
    ledc_channel_t channel;

    SemaphoreHandle_t ready;
    TaskHandle_t task;

    atomic_bool available;
} ServoDevice;

static ServoDevice servos[HUMIDIFIER_COUNT] = {
    {
        .id = HUMIDIFIER_1,
        .gpio = SERVO_1_GPIO,
        .channel = LEDC_CHANNEL_0,
        .available = false,
    },
    {
        .id = HUMIDIFIER_2,
        .gpio = SERVO_2_GPIO,
        .channel = LEDC_CHANNEL_1,
        .available = false,
    },
};

static bool initialized = false;

static unsigned pulse_to_duty(unsigned pulse_us)
{
    return (pulse_us * 8192U + 10000U) / 20000U;
}

static esp_err_t set_servo_pulse(
    ServoDevice *servo,
    unsigned pulse_us
)
{
    esp_err_t result = ledc_set_duty(
        LEDC_LOW_SPEED_MODE,
        servo->channel,
        pulse_to_duty(pulse_us)
    );

    if (result != ESP_OK) {
        return result;
    }

    return ledc_update_duty(
        LEDC_LOW_SPEED_MODE,
        servo->channel
    );
}

static void run_servo(void *arg)
{
    ServoDevice *servo = (ServoDevice *)arg;

    vTaskDelay(pdMS_TO_TICKS(RETURN_MS));

    xSemaphoreGive(servo->ready);

    while (true) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        ESP_LOGI(
            TAG,
            "Humidifier %u: pressing MIST button",
            (unsigned)(servo->id + 1)
        );

        esp_err_t press_result =
            set_servo_pulse(servo, PRESS_US);

        if (press_result == ESP_OK) {
            vTaskDelay(pdMS_TO_TICKS(PRESS_MS));
        }

        esp_err_t rest_result =
            set_servo_pulse(servo, REST_US);

        if (rest_result != ESP_OK) {
            ESP_LOGE(
                TAG,
                "Humidifier %u: servo return failed: %s",
                (unsigned)(servo->id + 1),
                esp_err_to_name(rest_result)
            );

            atomic_store(&servo->available, false);

            ledc_stop(
                LEDC_LOW_SPEED_MODE,
                servo->channel,
                0
            );

            vTaskDelete(NULL);
            return;
        }

        if (press_result != ESP_OK) {
            ESP_LOGE(
                TAG,
                "Humidifier %u: servo press failed: %s",
                (unsigned)(servo->id + 1),
                esp_err_to_name(press_result)
            );
        }

        vTaskDelay(pdMS_TO_TICKS(RETURN_MS));

        ESP_LOGI(
            TAG,
            "Humidifier %u: servo ready",
            (unsigned)(servo->id + 1)
        );

        xSemaphoreGive(servo->ready);
    }
}

static esp_err_t initialize_servo(ServoDevice *servo)
{
    const ledc_channel_config_t channel = {
        .gpio_num = servo->gpio,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = servo->channel,
        .timer_sel = LEDC_TIMER_0,
        .duty = pulse_to_duty(REST_US),
    };

    esp_err_t err = ledc_channel_config(&channel);

    if (err != ESP_OK) {
        return err;
    }

    servo->ready = xSemaphoreCreateBinary();

    if (servo->ready == NULL) {
        ledc_stop(
            LEDC_LOW_SPEED_MODE,
            servo->channel,
            0
        );

        return ESP_ERR_NO_MEM;
    }

    const char *task_name =
        servo->id == HUMIDIFIER_1
        ? "mist_servo_1"
        : "mist_servo_2";

    BaseType_t result = xTaskCreate(
        run_servo,
        task_name,
        3072,
        servo,
        5,
        &servo->task
    );

    if (result != pdPASS) {
        vSemaphoreDelete(servo->ready);
        servo->ready = NULL;

        ledc_stop(
            LEDC_LOW_SPEED_MODE,
            servo->channel,
            0
        );

        return ESP_ERR_NO_MEM;
    }

    atomic_store(&servo->available, true);

    ESP_LOGI(
        TAG,
        "Humidifier %u initialized on GPIO %d",
        (unsigned)(servo->id + 1),
        servo->gpio
    );

    return ESP_OK;
}

esp_err_t HumidifierDevice_Init(void)
{
    if (initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    const ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_13_BIT,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = 50,
        .clk_cfg = LEDC_AUTO_CLK,
    };

    esp_err_t err = ledc_timer_config(&timer);

    if (err != ESP_OK) {
        return err;
    }

    initialized = true;

    esp_err_t first_error = ESP_OK;
    unsigned ready_count = 0;

    for (uint8_t i = 0; i < HUMIDIFIER_COUNT; i++) {
        err = initialize_servo(&servos[i]);

        if (err == ESP_OK) {
            ready_count++;
        } else {
            ESP_LOGE(
                TAG,
                "Humidifier %u initialization failed: %s",
                (unsigned)(i + 1),
                esp_err_to_name(err)
            );

            if (first_error == ESP_OK) {
                first_error = err;
            }
        }
    }

    ESP_LOGI(
        TAG,
        "%u/%u humidifier modules initialized",
        ready_count,
        (unsigned)HUMIDIFIER_COUNT
    );

    return first_error;
}

esp_err_t HumidifierDevice_Toggle(uint8_t id)
{
    if (id >= HUMIDIFIER_COUNT) {
        return ESP_ERR_INVALID_ARG;
    }

    ServoDevice *servo = &servos[id];

    if (!atomic_load(&servo->available) ||
        servo->ready == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    if (xSemaphoreTake(servo->ready, 0) != pdTRUE) {
        return ESP_ERR_INVALID_STATE;
    }

    xTaskNotifyGive(servo->task);

    return ESP_OK;
}

bool HumidifierDevice_IsAvailable(uint8_t id)
{
    if (id >= HUMIDIFIER_COUNT) {
        return false;
    }

    return atomic_load(&servos[id].available);
}

bool HumidifierDevice_IsBusy(uint8_t id)
{
    if (!HumidifierDevice_IsAvailable(id)) {
        return false;
    }

    ServoDevice *servo = &servos[id];

    if (servo->ready == NULL) {
        return false;
    }

    return uxSemaphoreGetCount(servo->ready) == 0;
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
    uint8_t id = HUMIDIFIER_1;

    if (req->user_ctx != NULL) {
        id = *(const uint8_t *)req->user_ctx;
    }

    esp_err_t result = HumidifierDevice_Toggle(id);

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
    esp_err_t result = HumidifierDevice_Init();

    if (result != ESP_OK) {
        ESP_LOGW(
            TAG,
            "One or more humidifiers failed initialization"
        );
    }

    start_network();

    httpd_handle_t server = NULL;

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();

    static uint8_t id1 = HUMIDIFIER_1;
    static uint8_t id2 = HUMIDIFIER_2;

    const httpd_uri_t toggle_uri = {
        .uri = "/humidifier/toggle",
        .method = HTTP_POST,
        .handler = handle_toggle,
        .user_ctx = &id1,
    };

    const httpd_uri_t toggle2_uri = {
        .uri = "/humidifier2/toggle",
        .method = HTTP_POST,
        .handler = handle_toggle,
        .user_ctx = &id2,
    };

    ESP_ERROR_CHECK(httpd_start(&server, &config));

    ESP_ERROR_CHECK(
        httpd_register_uri_handler(server, &toggle_uri)
    );

    ESP_ERROR_CHECK(
        httpd_register_uri_handler(server, &toggle2_uri)
    );
}

#endif