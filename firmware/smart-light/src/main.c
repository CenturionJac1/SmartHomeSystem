
#include "FSM.h"
#include "Relay_Control.h"
#include "Timer.h"
#include "Sensor_Read.h"
#include "nodeProtocol.h"
#include "Light_Device.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

#include "nvs_flash.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "protocol_examples_common.h"
#include "esp_wifi.h"
#include "esp_log.h"

#include "lwip/sockets.h"
#include "lwip/inet.h"
#include <string.h>
#include <errno.h>
#include <unistd.h>

#define NODE_ID 1
#define NODE_PORT NODE_UDP_PORT
#define CENTRAL_PORT CENTRAL_UDP_PORT

static const char *TAG = "NODE";

static FSM fsm;
static SemaphoreHandle_t fsmMutex;

static uint8_t GetNodeState(void)
{
    switch (fsm.currentState) {

        case STATE_OFF:
            return NODE_STATE_AUTO_OFF;

        case STATE_ON:
            return NODE_STATE_AUTO_ON;

        case STATE_ON_MANUAL:
            return NODE_STATE_MANUAL_ON;

        case STATE_OFF_MANUAL:
            return NODE_STATE_MANUAL_OFF;

        case STATE_ERROR:
            return NODE_STATE_ERROR;

        default:
            return NODE_STATE_ERROR;
    }
}

static uint8_t ApplyCommand(uint8_t lightID, uint8_t command)
{
    // This node currently supports one light.
    if (lightID != 1) {
        return RESULT_BAD_LIGHT;
    }

    xSemaphoreTake(fsmMutex, portMAX_DELAY);

    switch (command) {

        case CMD_ON:
            Timer_Stop();
            Turn_On();
            fsm.currentState = STATE_ON_MANUAL;
            break;

        case CMD_OFF:
            Timer_Stop();
            Turn_Off();
            fsm.currentState = STATE_OFF_MANUAL;
            break;

        case CMD_AUTO:
            Timer_Stop();
            Turn_Off();
            fsm.currentState = STATE_OFF;
            break;

        default:
            xSemaphoreGive(fsmMutex);
            return RESULT_BAD_COMMAND;
    }

    xSemaphoreGive(fsmMutex);

    return RESULT_OK;
}

static bool ValidatePacket(const NodePacket *packet, int packetLength)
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

    if (packet->nodeID != NODE_ID) {
        return false;
    }

    return true;
}

static void SendResponse(
    int socket,
    const struct sockaddr_in *client,
    const NodePacket *request,
    uint8_t result)
{
    NodePacket response = {0};

    response.magic[0] = NODE_MAGIC_0;
    response.magic[1] = NODE_MAGIC_1;
    response.version = NODE_PROTOCOL_VERSION;
    response.messageType = MSG_RESPONSE;

    packetSetSequence(
        &response,
        packetGetSequence(request)
    );

    response.nodeID = NODE_ID;
    response.lightID = request->lightID;

    xSemaphoreTake(fsmMutex, portMAX_DELAY);
    response.value = GetNodeState();
    xSemaphoreGive(fsmMutex);

    response.result = result;

    sendto(
        socket,
        &response,
        sizeof(response),
        0,
        (const struct sockaddr *)client,
        sizeof(*client)
    );
}

static void ProcessPacket(
    int socket,
    const NodePacket *request,
    int packetLength,
    const struct sockaddr_in *client)
{
    if (!ValidatePacket(request, packetLength)) {
        ESP_LOGW(TAG, "Received invalid packet");
        return;
    }

    uint8_t result = RESULT_OK;

    switch (request->messageType) {

        case MSG_STATUS_REQUEST:
            ESP_LOGI(TAG, "Status request received");
            break;

        case MSG_CONTROL:
            ESP_LOGI(
                TAG,
                "Control received: light %d, command %d",
                request->lightID,
                request->value
            );

            result = ApplyCommand(
                request->lightID,
                request->value
            );
            break;

        default:
            result = RESULT_BAD_REQUEST;
            break;
    }

    SendResponse(socket, client, request, result);
}

static void UDPServerTask(void *parameter)
{
    int socket_fd;
    struct sockaddr_in serverAddress;

    while (1) {

        socket_fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_IP);

        if (socket_fd < 0) {
            ESP_LOGE(TAG, "Unable to create UDP socket");
            vTaskDelay(pdMS_TO_TICKS(2000));
            continue;
        }

        memset(&serverAddress, 0, sizeof(serverAddress));

        serverAddress.sin_family = AF_INET;
        serverAddress.sin_port = htons(NODE_PORT);
        serverAddress.sin_addr.s_addr = htonl(INADDR_ANY);

        if (bind(
            socket_fd,
            (struct sockaddr *)&serverAddress,
            sizeof(serverAddress)
        ) < 0) {

            ESP_LOGE(TAG, "UDP bind failed: errno %d", errno);
            close(socket_fd);
            vTaskDelay(pdMS_TO_TICKS(2000));
            continue;
        }

        ESP_LOGI(TAG, "UDP server listening on port %d", NODE_PORT);

        // Allow the task to periodically check for socket errors.
        struct timeval timeout = {
            .tv_sec = 1,
            .tv_usec = 0
        };

        setsockopt(
            socket_fd,
            SOL_SOCKET,
            SO_RCVTIMEO,
            &timeout,
            sizeof(timeout)
        );

        while (1) {

            NodePacket request = {0};
            struct sockaddr_in client;
            socklen_t clientLength = sizeof(client);

            int length = recvfrom(
                socket_fd,
                &request,
                sizeof(request),
                0,
                (struct sockaddr *)&client,
                &clientLength
            );

            if (length < 0) {

                if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    continue;
                }

                ESP_LOGE(TAG, "UDP receive failed: errno %d", errno);
                break;
            }

            ProcessPacket(
                socket_fd,
                &request,
                length,
                &client
            );
        }

        close(socket_fd);
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

static void Node_ConnectHandler(
    void *arg,
    esp_event_base_t event_base,
    int32_t event_id,
    void *event_data)
{
    ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;

    ESP_LOGI(
        TAG,
        "Connected. IP address: " IPSTR,
        IP2STR(&event->ip_info.ip)
    );
}

static void Node_DisconnectHandler(
    void *arg,
    esp_event_base_t event_base,
    int32_t event_id,
    void *event_data)
{
    ESP_LOGW(TAG, "Wi-Fi disconnected");
}

static void LightDevice_Task(void *arg)
{
    (void)arg;

    while (1) {
        xSemaphoreTake(fsmMutex, portMAX_DELAY);
        stateFSM(&fsm);
        xSemaphoreGive(fsmMutex);

        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

esp_err_t LightDevice_Init(void)
{
    if (fsmMutex != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    Relay_Init();
    Timer_Init();
    Sensor_Init();

    initFSM(&fsm);

    fsmMutex = xSemaphoreCreateMutex();

    if (fsmMutex == NULL) {
        return ESP_ERR_NO_MEM;
    }

    BaseType_t result = xTaskCreate(
        LightDevice_Task,
        "Light_Device",
        4096,
        NULL,
        5,
        NULL
    );

    if (result != pdPASS) {
        vSemaphoreDelete(fsmMutex);
        fsmMutex = NULL;
        return ESP_ERR_NO_MEM;
    }

    return ESP_OK;
}

uint8_t LightDevice_GetState(void)
{
    if (fsmMutex == NULL) {
        return NODE_STATE_ERROR;
    }

    xSemaphoreTake(fsmMutex, portMAX_DELAY);

    uint8_t state = GetNodeState();

    xSemaphoreGive(fsmMutex);

    return state;
}

uint8_t LightDevice_SetCommand(uint8_t command)
{
    if (fsmMutex == NULL) {
        return RESULT_BAD_REQUEST;
    }

    return ApplyCommand(1, command);
}

bool LightDevice_GetMotion(void)
{
    if (fsmMutex == NULL) {
        return false;
    }

    return Sensor_IsMotionDetected();
}

#ifndef SMART_HOME_INTEGRATED
void app_main(void)
{
    // Initialize hardware
    Relay_Init();
    Timer_Init();
    Sensor_Init();

    // Initialize FSM and mutex
    initFSM(&fsm);

    fsmMutex = xSemaphoreCreateMutex();

    if (fsmMutex == NULL) {
        ESP_LOGE(TAG, "Failed to create FSM mutex");
        return;
    }

    // Initialize NVS
    esp_err_t ret = nvs_flash_init();

    if (ret == ESP_ERR_NVS_NO_FREE_PAGES ||
        ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {

        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }

    ESP_ERROR_CHECK(ret);

    // Initialize networking
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    ESP_ERROR_CHECK(esp_event_handler_register(
        IP_EVENT,
        IP_EVENT_STA_GOT_IP,
        Node_ConnectHandler,
        NULL
    ));

    ESP_ERROR_CHECK(esp_event_handler_register(
        WIFI_EVENT,
        WIFI_EVENT_STA_DISCONNECTED,
        Node_DisconnectHandler,
        NULL
    ));

    // Connect to Wi-Fi
    ESP_LOGI(TAG, "Connecting to Wi-Fi...");
    ESP_ERROR_CHECK(example_connect());

    ESP_LOGI(TAG, "Wi-Fi connection established");

    // Start UDP server
    xTaskCreate(
        UDPServerTask,
        "UDP_Server",
        4096,
        NULL,
        5,
        NULL
    );

    // Main FSM loop
    bool previousMotion = false;
    bool firstRead = true;

    while (1) {

        bool motion = Sensor_IsMotionDetected();

        if (firstRead || motion != previousMotion) {

            ESP_LOGI(
                TAG,
                "PIR: %s",
                motion ? "MOTION DETECTED" : "NO MOTION"
            );

            previousMotion = motion;
            firstRead = false;
        }

        xSemaphoreTake(fsmMutex, portMAX_DELAY);
        stateFSM(&fsm);
        xSemaphoreGive(fsmMutex);

        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
#endif