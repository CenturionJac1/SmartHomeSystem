
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <sys/time.h>

#include "esp_err.h"
#include "esp_log.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_adc/adc_oneshot.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "nvs_flash.h"
#include "protocol_examples_common.h"

#include "lwip/sockets.h"
#include "lwip/inet.h"

#include "nodeProtocol.h"
#include "Light_Device.h"
#include "Soil_Device.h"
#include "Humidifier_Device.h"
#include "Outlet_Device.h"

#ifndef NODE_ID
#define NODE_ID 1
#endif

#ifndef NODE_PROFILE_OVERRIDE
#define NODE_PROFILE_OVERRIDE NODE_PROFILE_AUTO
#endif

#define SOIL_DETECT_CHANNEL ADC_CHANNEL_3
#define SOIL_DETECT_SAMPLES 24
#define SOIL_DETECT_DELAY_MS 5

#define SOIL_DETECT_MIN_RAW 1500
#define SOIL_DETECT_MAX_RAW 4095
#define SOIL_DETECT_MAX_SPREAD 500

#define SOIL_DRY_RAW 3723
#define SOIL_WET_RAW 2234

static const char *TAG = "NODE";

static uint8_t nodeProfile = NODE_PROFILE_AUTO;
static bool deviceReady = false;

static bool DetectSoilSensor(void)
{
    adc_oneshot_unit_handle_t adc;

    const adc_oneshot_unit_init_cfg_t unit = {
        .unit_id = ADC_UNIT_1,
    };

    const adc_oneshot_chan_cfg_t channel = {
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_12,
    };

    esp_err_t err = adc_oneshot_new_unit(
        &unit,
        &adc
    );

    if (err != ESP_OK) {
        return false;
    }

    err = adc_oneshot_config_channel(
        adc,
        SOIL_DETECT_CHANNEL,
        &channel
    );

    if (err != ESP_OK) {
        adc_oneshot_del_unit(adc);
        return false;
    }

    int sum = 0;
    int minimum = 4095;
    int maximum = 0;
    int successfulSamples = 0;

    for (int i = 0; i < SOIL_DETECT_SAMPLES; i++) {
        int raw = 0;

        err = adc_oneshot_read(
            adc,
            SOIL_DETECT_CHANNEL,
            &raw
        );

        if (err == ESP_OK) {
            sum += raw;

            if (raw < minimum) {
                minimum = raw;
            }

            if (raw > maximum) {
                maximum = raw;
            }

            successfulSamples++;
        }

        vTaskDelay(pdMS_TO_TICKS(SOIL_DETECT_DELAY_MS));
    }

    adc_oneshot_del_unit(adc);

    if (successfulSamples != SOIL_DETECT_SAMPLES) {
        return false;
    }

    int average = sum / successfulSamples;
    int spread = maximum - minimum;

    ESP_LOGI(
        TAG,
        "ADC detection: average=%d, spread=%d",
        average,
        spread
    );

    return average >= SOIL_DETECT_MIN_RAW &&
           average <= SOIL_DETECT_MAX_RAW &&
           spread <= SOIL_DETECT_MAX_SPREAD;
}

static uint8_t DetectNodeProfile(void)
{
#if NODE_PROFILE_OVERRIDE != NODE_PROFILE_AUTO

    return NODE_PROFILE_OVERRIDE;

#else

    if (DetectSoilSensor()) {
        return NODE_PROFILE_SOIL_HUMIDIFIER;
    }

    return NODE_PROFILE_LIGHT;

#endif
}

static esp_err_t InitializeNodeDevice(void)
{
    esp_err_t result;

    switch (nodeProfile) {

        case NODE_PROFILE_LIGHT:

            result = LightDevice_Init();

            if (result != ESP_OK) {
                ESP_LOGE(
                    TAG,
                    "Light initialization failed: %s",
                    esp_err_to_name(result)
                );

                return result;
            }

            ESP_LOGI(TAG, "Light node initialized");
            break;

        case NODE_PROFILE_SOIL_HUMIDIFIER:

            result = SoilDevice_Init();

            if (result != ESP_OK) {
                ESP_LOGE(
                    TAG,
                    "Soil sensor initialization failed: %s",
                    esp_err_to_name(result)
                );

                return result;
            }

            result = HumidifierDevice_Init();

            if (result != ESP_OK) {
                ESP_LOGW(
                    TAG,
                    "One or more humidifier servos failed: %s",
                    esp_err_to_name(result)
                );
            }

            ESP_LOGI(TAG, "Moisture node initialized");
            break;

        case NODE_PROFILE_POWER_OUTLET:

            result = OutletDevice_Init();

            if (result != ESP_OK) {
                ESP_LOGE(
                    TAG,
                    "Outlet initialization failed: %s",
                    esp_err_to_name(result)
                );

                return result;
            }

            ESP_LOGI(TAG, "Power outlet node initialized");
            break;

        default:

            ESP_LOGE(TAG, "Invalid node profile");
            return ESP_ERR_INVALID_ARG;
    }

    return ESP_OK;
}

static uint8_t GetSoilMoistureEstimate(int raw)
{
    int percentage =
        ((SOIL_DRY_RAW - raw) * 100) /
        (SOIL_DRY_RAW - SOIL_WET_RAW);

    if (percentage < 0) {
        percentage = 0;
    }

    if (percentage > 100) {
        percentage = 100;
    }

    return (uint8_t)percentage;
}

static uint8_t GetNodeStatus(uint8_t *value)
{
    if (!deviceReady) {
        return RESULT_DEVICE_UNAVAILABLE;
    }

    switch (nodeProfile) {

        case NODE_PROFILE_LIGHT:

            *value = LightDevice_GetState();
            return RESULT_OK;

        case NODE_PROFILE_SOIL_HUMIDIFIER:

        {
            int raw = SoilDevice_GetRaw();

            if (!SoilDevice_IsValid()) {
                return RESULT_DEVICE_UNAVAILABLE;
            }

            *value = GetSoilMoistureEstimate(raw);
            return RESULT_OK;
        }

        case NODE_PROFILE_POWER_OUTLET:

        {
            bool on = false;
            uint32_t remaining = 0;

            esp_err_t result = OutletDevice_GetStatus(
                &on,
                &remaining
            );

            if (result != ESP_OK) {
                return RESULT_DEVICE_UNAVAILABLE;
            }

            *value = on ? 1 : 0;
            return RESULT_OK;
        }

        default:
            return RESULT_BAD_REQUEST;
    }
}

static uint8_t ApplyControlCommand(
    uint8_t deviceID,
    uint8_t command)
{
    switch (nodeProfile) {

        case NODE_PROFILE_LIGHT:

            if (deviceID != 1) {
                return RESULT_BAD_LIGHT;
            }

            return LightDevice_SetCommand(command);

        case NODE_PROFILE_SOIL_HUMIDIFIER:

            /* Moisture and humidifier control state machine goes here. */
            return RESULT_NOT_IMPLEMENTED;

        case NODE_PROFILE_POWER_OUTLET:

            /* Power outlet control state machine goes here. */
            return RESULT_NOT_IMPLEMENTED;

        default:
            return RESULT_BAD_REQUEST;
    }
}

static uint8_t ApplySetpoint(uint8_t value)
{
    switch (nodeProfile) {

        case NODE_PROFILE_SOIL_HUMIDIFIER:

            if (value > 100) {
                return RESULT_BAD_COMMAND;
            }

            /* Moisture setpoint state machine goes here. */
            return RESULT_NOT_IMPLEMENTED;

        case NODE_PROFILE_POWER_OUTLET:

            /* Power node control state machine goes here. */
            return RESULT_NOT_IMPLEMENTED;

        default:
            return RESULT_BAD_REQUEST;
    }
}

static bool ValidatePacket(
    const NodePacket *packet,
    int packetLength)
{
    if (packetLength != sizeof(NodePacket)) {
        return false;
    }

    if (packet->magic[0] != NODE_MAGIC_0 ||
        packet->magic[1] != NODE_MAGIC_1) {
        return false;
    }

    if (packet->version != NODE_PROTOCOL_VERSION) {
        return false;
    }

    if (packet->nodeID != NODE_ID &&
        packet->nodeID != NODE_ID_BROADCAST) {
        return false;
    }

    return true;
}

static void SendResponse(
    int socket,
    const struct sockaddr_in *client,
    const NodePacket *request,
    uint8_t messageType,
    uint8_t value,
    uint8_t result)
{
    NodePacket response = {0};

    response.magic[0] = NODE_MAGIC_0;
    response.magic[1] = NODE_MAGIC_1;
    response.version = NODE_PROTOCOL_VERSION;
    response.messageType = messageType;

    packetSetSequence(
        &response,
        packetGetSequence(request)
    );

    response.nodeID = NODE_ID;
    response.lightID = request->lightID;
    response.value = value;
    response.result = result;

    int sent = sendto(
        socket,
        &response,
        sizeof(response),
        0,
        (const struct sockaddr *)client,
        sizeof(*client)
    );

    if (sent != sizeof(response)) {
        ESP_LOGW(TAG, "Failed to send response");
    }
}

static void ProcessPacket(
    int socket,
    const NodePacket *request,
    int packetLength,
    const struct sockaddr_in *client)
{
    if (!ValidatePacket(request, packetLength)) {
        ESP_LOGW(TAG, "Invalid packet received");
        return;
    }

    uint8_t result = RESULT_OK;
    uint8_t value = 0;
    uint8_t responseType = MSG_RESPONSE;

    switch (request->messageType) {

        case MSG_DISCOVERY_REQUEST:

            responseType = MSG_DISCOVERY_RESPONSE;
            value = nodeProfile;
            break;

        case MSG_STATUS_REQUEST:

            result = GetNodeStatus(&value);
            break;

        case MSG_CONTROL:

            result = ApplyControlCommand(
                request->lightID,
                request->value
            );
            break;

        case MSG_SETPOINT:

            result = ApplySetpoint(request->value);
            break;

        default:

            result = RESULT_BAD_REQUEST;
            break;
    }

    SendResponse(
        socket,
        client,
        request,
        responseType,
        value,
        result
    );
}

static void UDPServerTask(void *parameter)
{
    (void)parameter;

    while (1) {

        int socketFD = socket(
            AF_INET,
            SOCK_DGRAM,
            IPPROTO_IP
        );

        if (socketFD < 0) {
            ESP_LOGE(TAG, "UDP socket creation failed");
            vTaskDelay(pdMS_TO_TICKS(2000));
            continue;
        }

        struct sockaddr_in serverAddress = {0};

        serverAddress.sin_family = AF_INET;
        serverAddress.sin_port = htons(NODE_UDP_PORT);
        serverAddress.sin_addr.s_addr = htonl(INADDR_ANY);

        if (bind(
            socketFD,
            (struct sockaddr *)&serverAddress,
            sizeof(serverAddress)
        ) < 0) {

            ESP_LOGE(
                TAG,
                "UDP bind failed: errno %d",
                errno
            );

            close(socketFD);
            vTaskDelay(pdMS_TO_TICKS(2000));
            continue;
        }

        struct timeval timeout = {
            .tv_sec = 1,
            .tv_usec = 0
        };

        setsockopt(
            socketFD,
            SOL_SOCKET,
            SO_RCVTIMEO,
            &timeout,
            sizeof(timeout)
        );

        ESP_LOGI(
            TAG,
            "UDP server listening on port %d",
            NODE_UDP_PORT
        );

        while (1) {

            uint8_t buffer[sizeof(NodePacket) + 1];

            struct sockaddr_in clientAddress = {0};
            socklen_t clientLength = sizeof(clientAddress);

            int length = recvfrom(
                socketFD,
                buffer,
                sizeof(buffer),
                0,
                (struct sockaddr *)&clientAddress,
                &clientLength
            );

            if (length < 0) {

                if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    continue;
                }

                ESP_LOGE(
                    TAG,
                    "UDP receive failed: errno %d",
                    errno
                );

                break;
            }

            if (length != sizeof(NodePacket)) {
                ESP_LOGW(TAG, "Incorrect packet length");
                continue;
            }

            NodePacket request = {0};

            memcpy(
                &request,
                buffer,
                sizeof(request)
            );

            ProcessPacket(
                socketFD,
                &request,
                length,
                &clientAddress
            );
        }

        close(socketFD);
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

static void NodeConnectHandler(
    void *arg,
    esp_event_base_t eventBase,
    int32_t eventID,
    void *eventData)
{
    (void)arg;
    (void)eventBase;
    (void)eventID;

    ip_event_got_ip_t *event = eventData;

    ESP_LOGI(
        TAG,
        "Connected: " IPSTR,
        IP2STR(&event->ip_info.ip)
    );
}

static void NodeDisconnectHandler(
    void *arg,
    esp_event_base_t eventBase,
    int32_t eventID,
    void *eventData)
{
    (void)arg;
    (void)eventBase;
    (void)eventID;
    (void)eventData;

    ESP_LOGW(TAG, "Wi-Fi disconnected");
}

static esp_err_t InitializeNVS(void)
{
    esp_err_t result = nvs_flash_init();

    if (result == ESP_ERR_NVS_NO_FREE_PAGES ||
        result == ESP_ERR_NVS_NEW_VERSION_FOUND) {

        result = nvs_flash_erase();

        if (result != ESP_OK) {
            return result;
        }

        result = nvs_flash_init();
    }

    return result;
}

void app_main(void)
{
    ESP_ERROR_CHECK(InitializeNVS());

    nodeProfile = DetectNodeProfile();

    ESP_LOGI(
        TAG,
        "Selected node profile: %u",
        nodeProfile
    );

    esp_err_t deviceResult = InitializeNodeDevice();

    deviceReady = (deviceResult == ESP_OK);

    if (!deviceReady) {
        ESP_LOGE(TAG, "Node device initialization failed");
    }

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    ESP_ERROR_CHECK(esp_event_handler_register(
        IP_EVENT,
        IP_EVENT_STA_GOT_IP,
        NodeConnectHandler,
        NULL
    ));

    ESP_ERROR_CHECK(esp_event_handler_register(
        WIFI_EVENT,
        WIFI_EVENT_STA_DISCONNECTED,
        NodeDisconnectHandler,
        NULL
    ));

    esp_err_t wifiResult = example_connect();

    if (wifiResult != ESP_OK) {
        ESP_LOGE(
            TAG,
            "Wi-Fi connection failed: %s",
            esp_err_to_name(wifiResult)
        );

        return;
    }

    BaseType_t taskResult = xTaskCreate(
        UDPServerTask,
        "UDP_Server",
        4096,
        NULL,
        5,
        NULL
    );

    if (taskResult != pdPASS) {
        ESP_LOGE(TAG, "UDP server task creation failed");
    }
}
