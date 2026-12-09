#include "Power_Sensor.h"

#include "driver/uart.h"
#include "esp_log.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

#define PZEM_UART UART_NUM_1

#define PZEM_TX_GPIO 17
#define PZEM_RX_GPIO 18

#define PZEM_BAUD_RATE 9600
#define PZEM_ADDRESS 0xF8

#define PZEM_RESPONSE_SIZE 25
#define PZEM_TIMEOUT_MS 500
#define PZEM_UPDATE_MS 2000

static const char *TAG = "PowerSensor";

static PowerSensorStatus latest_status = {0};

static SemaphoreHandle_t status_mutex = NULL;

static bool initialized = false;


/* Modbus CRC16 */

static uint16_t modbus_crc16(
    const uint8_t *data,
    size_t length)
{
    uint16_t crc = 0xFFFF;

    for (size_t i = 0; i < length; i++) {

        crc ^= data[i];

        for (int bit = 0; bit < 8; bit++) {

            if (crc & 1) {
                crc = (crc >> 1) ^ 0xA001;
            } else {
                crc >>= 1;
            }
        }
    }

    return crc;
}


/* Read one 16-bit Modbus register */

static uint16_t read_register(
    const uint8_t *response,
    int index)
{
    int offset = 3 + index * 2;

    return ((uint16_t)response[offset] << 8)
         | response[offset + 1];
}


/* PZEM stores the low register first */

static uint32_t read_register32(
    const uint8_t *response,
    int index)
{
    uint32_t low =
        read_register(response, index);

    uint32_t high =
        read_register(response, index + 1);

    return low | (high << 16);
}


/* Read all measurement registers */

static bool read_measurements(
    PowerSensorStatus *status)
{
    uint8_t request[8] = {
        PZEM_ADDRESS,
        0x04,
        0x00,
        0x00,
        0x00,
        0x0A,
        0x00,
        0x00
    };

    uint16_t crc =
        modbus_crc16(request, 6);

    request[6] = crc & 0xFF;
    request[7] = crc >> 8;

    uart_flush_input(PZEM_UART);

    int written = uart_write_bytes(
        PZEM_UART,
        (const char *)request,
        sizeof(request)
    );

    if (written != sizeof(request)) {
        return false;
    }

    if (uart_wait_tx_done(
            PZEM_UART,
            pdMS_TO_TICKS(100)) != ESP_OK) {
        return false;
    }

    uint8_t response[PZEM_RESPONSE_SIZE];

    int received = 0;

    TickType_t start = xTaskGetTickCount();

    TickType_t timeout =
        pdMS_TO_TICKS(PZEM_TIMEOUT_MS);

    while (received < PZEM_RESPONSE_SIZE) {

        TickType_t elapsed =
            xTaskGetTickCount() - start;

        if (elapsed >= timeout) {
            return false;
        }

        int count = uart_read_bytes(
            PZEM_UART,
            response + received,
            PZEM_RESPONSE_SIZE - received,
            timeout - elapsed
        );

        if (count <= 0) {
            return false;
        }

        received += count;
    }

    if (response[0] != PZEM_ADDRESS ||
        response[1] != 0x04 ||
        response[2] != 20) {

        return false;
    }

    uint16_t received_crc =
        response[23] |
        ((uint16_t)response[24] << 8);

    uint16_t calculated_crc =
        modbus_crc16(response, 23);

    if (received_crc != calculated_crc) {

        ESP_LOGW(TAG, "CRC mismatch");

        return false;
    }

    status->voltage =
        read_register(response, 0) / 10.0f;

    status->current =
        read_register32(response, 1) / 1000.0f;

    status->watts =
        read_register32(response, 3) / 10.0f;

    status->energy_kwh =
        read_register32(response, 5) / 1000.0f;

    status->frequency =
        read_register(response, 7) / 10.0f;

    status->power_factor =
        read_register(response, 8) / 100.0f;

    status->alarm =
        read_register(response, 9) == 0xFFFF;

    if (status->power_factor > 1.0f) {
        return false;
    }

    status->valid = true;

    return true;
}


/* Background monitoring task */

static void power_sensor_task(void *arg)
{
    while (true) {

        PowerSensorStatus measurement = {0};

        if (read_measurements(&measurement)) {

            ESP_LOGI(
                TAG,
                "%.1f V | %.3f A | %.1f W",
                measurement.voltage,
                measurement.current,
                measurement.watts
            );

        } else {

            measurement.valid = false;

            ESP_LOGW(
                TAG,
                "PZEM unavailable or invalid response"
            );
        }

        xSemaphoreTake(
            status_mutex,
            portMAX_DELAY
        );

        latest_status = measurement;

        xSemaphoreGive(status_mutex);

        vTaskDelay(
            pdMS_TO_TICKS(PZEM_UPDATE_MS)
        );
    }
}


/* Initialize UART and monitoring */

esp_err_t PowerSensor_Init(void)
{
    if (initialized) {
        return ESP_OK;
    }

    uart_config_t config = {
        .baud_rate = PZEM_BAUD_RATE,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT
    };

    esp_err_t result;

    result = uart_driver_install(
        PZEM_UART,
        256,
        0,
        0,
        NULL,
        0
    );

    if (result != ESP_OK) {
        return result;
    }

    result = uart_param_config(
        PZEM_UART,
        &config
    );

    if (result != ESP_OK) {
        uart_driver_delete(PZEM_UART);
        return result;
    }

    result = uart_set_pin(
        PZEM_UART,
        PZEM_TX_GPIO,
        PZEM_RX_GPIO,
        UART_PIN_NO_CHANGE,
        UART_PIN_NO_CHANGE
    );

    if (result != ESP_OK) {
        uart_driver_delete(PZEM_UART);
        return result;
    }

    status_mutex = xSemaphoreCreateMutex();

    if (status_mutex == NULL) {

        uart_driver_delete(PZEM_UART);

        return ESP_ERR_NO_MEM;
    }

    BaseType_t task_result = xTaskCreate(
        power_sensor_task,
        "power_sensor",
        4096,
        NULL,
        5,
        NULL
    );

    if (task_result != pdPASS) {

        vSemaphoreDelete(status_mutex);

        status_mutex = NULL;

        uart_driver_delete(PZEM_UART);

        return ESP_ERR_NO_MEM;
    }

    initialized = true;

    ESP_LOGI(
        TAG,
        "PZEM UART initialized: TX=%d RX=%d",
        PZEM_TX_GPIO,
        PZEM_RX_GPIO
    );

    return ESP_OK;
}


/* Return latest measurement */

PowerSensorStatus PowerSensor_GetStatus(void)
{
    PowerSensorStatus status = {0};

    if (status_mutex == NULL) {
        return status;
    }

    xSemaphoreTake(
        status_mutex,
        portMAX_DELAY
    );

    status = latest_status;

    xSemaphoreGive(status_mutex);

    return status;
}