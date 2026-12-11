
#include <stdbool.h>
#include <stdint.h>
#include <stdatomic.h>

#include "driver/gpio.h"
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

#define HUMIDIFIER_1_GPIO GPIO_NUM_7
#define HUMIDIFIER_2_GPIO GPIO_NUM_8
#ifdef SINGLE_HUMIDIFIER_NODE
#define ACTIVE_HUMIDIFIER_COUNT 1
#else
#define ACTIVE_HUMIDIFIER_COUNT HUMIDIFIER_COUNT
#endif

#define PRESS_LEVEL 0
#define REST_LEVEL 1

#define SHORT_PRESS_MS 500
#define RELEASE_MS 500

static const char *TAG = "humidifier";

typedef struct {
    uint8_t id;
    gpio_num_t gpio;

    SemaphoreHandle_t ready;

    atomic_bool available;
    atomic_bool is_on;
    atomic_bool state_known;
} ButtonDevice;

static ButtonDevice buttons[HUMIDIFIER_COUNT] = {
    {
        .id = HUMIDIFIER_1,
        .gpio = HUMIDIFIER_1_GPIO,
        .available = false,
    },
    {
        .id = HUMIDIFIER_2,
        .gpio = HUMIDIFIER_2_GPIO,
        .available = false,
    },
};

static bool initialized = false;


/* Initialize one humidifier GPIO */

static esp_err_t initialize_button(ButtonDevice *button)
{
    esp_err_t err;

    err = gpio_reset_pin(button->gpio);

    if (err != ESP_OK) {
        return err;
    }

    err = gpio_set_level(button->gpio, REST_LEVEL);

    if (err != ESP_OK) {
        return err;
    }

    err = gpio_set_direction(
        button->gpio,
        GPIO_MODE_OUTPUT
    );

    if (err != ESP_OK) {
        return err;
    }

    button->ready = xSemaphoreCreateMutex();

    if (button->ready == NULL) {
        return ESP_ERR_NO_MEM;
    }

    atomic_store(&button->is_on, false);
    atomic_store(&button->state_known, false);
    atomic_store(&button->available, true);

    ESP_LOGI(
        TAG,
        "Humidifier %u initialized on GPIO %d (OFF)",
        (unsigned)(button->id + 1),
        (int)button->gpio
    );

    return ESP_OK;
}


/* Initialize both humidifiers */

esp_err_t HumidifierDevice_Init(void)
{
    if (initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    initialized = true;

    esp_err_t first_error = ESP_OK;

    unsigned ready_count = 0;

    for (uint8_t i = 0;
         i < ACTIVE_HUMIDIFIER_COUNT;
         i++) {

        esp_err_t err =
            initialize_button(&buttons[i]);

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
        (unsigned)ACTIVE_HUMIDIFIER_COUNT
    );

    return first_error;
}


/* Simulate a physical button press */

static esp_err_t press_button_locked(
    ButtonDevice *button,
    uint32_t duration_ms
)
{
    esp_err_t result = gpio_set_level(
        button->gpio,
        PRESS_LEVEL
    );

    if (result != ESP_OK) {
        gpio_set_level(button->gpio, REST_LEVEL);
        return result;
    }

    vTaskDelay(pdMS_TO_TICKS(duration_ms));

    return gpio_set_level(
        button->gpio,
        REST_LEVEL
    );
}


/* Apply NOV-360 commanded state */

static esp_err_t apply_state_locked(ButtonDevice *button, bool on)
{
    esp_err_t result;

    // Prevent duplicate commands
    if (atomic_load(&button->state_known) &&
        atomic_load(&button->is_on) == on) {

        ESP_LOGI(TAG, "Humidifier already %s, command ignored",
                 on ? "ON" : "OFF");

        return ESP_OK;
    }

    atomic_store(&button->state_known, false);

    // First button press: 500 ms
    result = press_button_locked(button, SHORT_PRESS_MS);

    if (result != ESP_OK) {
        goto failed;
    }

    // OFF requires two button presses
    if (!on) {

        // Release for 500 ms
        vTaskDelay(pdMS_TO_TICKS(RELEASE_MS));

        // Second button press: 500 ms
        result = press_button_locked(button, SHORT_PRESS_MS);

        if (result != ESP_OK) {
            goto failed;
        }
    }

    atomic_store(&button->is_on, on);
    atomic_store(&button->state_known, true);

    ESP_LOGI(TAG,
             "Humidifier %u: commanded %s (GPIO %d)",
             (unsigned)(button->id + 1),
             on ? "ON" : "OFF",
             (int)button->gpio);

    return ESP_OK;

failed:
    gpio_set_level(button->gpio, REST_LEVEL);
    atomic_store(&button->state_known, false);

    ESP_LOGE(TAG, "Humidifier control failed: %s",
             esp_err_to_name(result));

    return result;
}


/* Set an explicit ON/OFF state */

esp_err_t HumidifierDevice_SetState(
    uint8_t id,
    bool on
)
{
    if (id >= HUMIDIFIER_COUNT) {
        return ESP_ERR_INVALID_ARG;
    }

    ButtonDevice *button = &buttons[id];

    if (!atomic_load(&button->available) ||
        button->ready == NULL) {

        return ESP_ERR_INVALID_STATE;
    }

    if (xSemaphoreTake(
            button->ready,
            pdMS_TO_TICKS(100)
        ) != pdTRUE) {

        return ESP_ERR_TIMEOUT;
    }

    esp_err_t result = apply_state_locked(button, on);

    xSemaphoreGive(button->ready);

    return result;
}


/* Preserve compatibility with the old Toggle command */

esp_err_t HumidifierDevice_Toggle(uint8_t id)
{
    if (id >= HUMIDIFIER_COUNT) {
        return ESP_ERR_INVALID_ARG;
    }

    ButtonDevice *button = &buttons[id];

    if (!atomic_load(&button->available) ||
        button->ready == NULL) {

        return ESP_ERR_INVALID_STATE;
    }

    if (xSemaphoreTake(
            button->ready,
            pdMS_TO_TICKS(100)
        ) != pdTRUE) {

        return ESP_ERR_TIMEOUT;
    }

    bool next_state =
        atomic_load(&button->state_known)
            ? !atomic_load(&button->is_on)
            : false;

    esp_err_t result = apply_state_locked(
        button,
        next_state
    );

    xSemaphoreGive(button->ready);

    return result;
}


/* Return the current commanded GPIO state */

bool HumidifierDevice_GetState(uint8_t id)
{
    if (!HumidifierDevice_IsAvailable(id)) {
        return false;
    }

    return atomic_load(&buttons[id].is_on);
}

bool HumidifierDevice_IsStateKnown(uint8_t id)
{
    if (!HumidifierDevice_IsAvailable(id)) {
        return false;
    }

    return atomic_load(&buttons[id].state_known);
}


/* Check whether a humidifier is available */

bool HumidifierDevice_IsAvailable(uint8_t id)
{
    if (id >= HUMIDIFIER_COUNT) {
        return false;
    }

    return atomic_load(
        &buttons[id].available
    );
}


/* Check whether a button press is in progress */

bool HumidifierDevice_IsBusy(uint8_t id)
{
    if (!HumidifierDevice_IsAvailable(id)) {
        return false;
    }

    ButtonDevice *button = &buttons[id];

    if (button->ready == NULL) {
        return false;
    }

    return uxSemaphoreGetCount(
        button->ready
    ) == 0;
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
            "Humidifier unavailable or busy"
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