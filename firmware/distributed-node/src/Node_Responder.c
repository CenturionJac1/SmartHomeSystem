#include "Node_Responder.h"
#include "Node_Config.h"
#include "Node_WiFi.h"

#include <string.h>
#include <errno.h>

#include "esp_log.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "lwip/sockets.h"
#include "lwip/inet.h"

#define SOCKET_RETRY_MS 2000

static const char *TAG = "Node_Responder";

static TaskHandle_t responder_task_handle = NULL;


/* Validate a discovery request. */
static bool valid_request(
    const NodePacket *packet,
    int length)
{
    if (length != NODE_PACKET_SIZE) {
        return false;
    }

    if (packet->magic[0] != NODE_MAGIC_0 ||
        packet->magic[1] != NODE_MAGIC_1) {

        return false;
    }

    if (packet->version != NODE_PROTOCOL_VERSION) {
        return false;
    }

    if (packet->messageType != MSG_DISCOVERY_REQUEST) {
        return false;
    }

    if (packet->nodeID != NODE_ID_BROADCAST &&
        packet->nodeID != DEVICE_NODE_ID) {

        return false;
    }

    return true;
}


/* Return the node ID and profile to the controller. */
static void send_discovery_response(
    int sock,
    const NodePacket *request,
    const struct sockaddr_in *source)
{
    NodePacket response = {0};

    response.magic[0] = NODE_MAGIC_0;
    response.magic[1] = NODE_MAGIC_1;

    response.version = NODE_PROTOCOL_VERSION;

    response.messageType =
        MSG_DISCOVERY_RESPONSE;

    packetSetSequence(
        &response,
        packetGetSequence(request)
    );

    response.nodeID = DEVICE_NODE_ID;

    response.lightID = 0;

    response.value = DEVICE_PROFILE;

    response.result = RESULT_OK;

    struct sockaddr_in destination = *source;

    destination.sin_port =
        htons(CENTRAL_UDP_PORT);

    int sent = sendto(
        sock,
        &response,
        sizeof(response),
        0,
        (struct sockaddr *)&destination,
        sizeof(destination)
    );

    if (sent != sizeof(response)) {

        ESP_LOGW(
            TAG,
            "Discovery response failed: errno=%d",
            errno
        );

        return;
    }

    ESP_LOGD(
        TAG,
        "Discovery response sent: node=%u profile=%u",
        (unsigned)DEVICE_NODE_ID,
        (unsigned)DEVICE_PROFILE
    );
}


/* Create the node's UDP listening socket. */
static int create_node_socket(void)
{
    int sock = socket(
        AF_INET,
        SOCK_DGRAM,
        IPPROTO_UDP
    );

    if (sock < 0) {
        return -1;
    }

    struct timeval timeout = {
        .tv_sec = 1,
        .tv_usec = 0
    };

    if (setsockopt(
            sock,
            SOL_SOCKET,
            SO_RCVTIMEO,
            &timeout,
            sizeof(timeout)) < 0) {

        close(sock);
        return -1;
    }

    struct sockaddr_in local = {0};

    local.sin_family = AF_INET;
    local.sin_port = htons(NODE_UDP_PORT);

    local.sin_addr.s_addr =
        htonl(INADDR_ANY);

    if (bind(
            sock,
            (struct sockaddr *)&local,
            sizeof(local)) < 0) {

        close(sock);
        return -1;
    }

    return sock;
}


/* Listen for discovery requests in the background. */
static void responder_task(void *arg)
{
    (void)arg;

    while (true) {

        if (!NodeWiFi_WaitConnected(UINT32_MAX)) {

            vTaskDelay(
                pdMS_TO_TICKS(SOCKET_RETRY_MS)
            );

            continue;
        }

        int sock = create_node_socket();

        if (sock < 0) {

            ESP_LOGW(
                TAG,
                "Unable to create node socket"
            );

            vTaskDelay(
                pdMS_TO_TICKS(SOCKET_RETRY_MS)
            );

            continue;
        }

        ESP_LOGI(
            TAG,
            "Node %u listening on UDP port %d",
            (unsigned)DEVICE_NODE_ID,
            NODE_UDP_PORT
        );

        while (NodeWiFi_IsConnected()) {

            uint8_t buffer[64];

            struct sockaddr_in source = {0};

            socklen_t source_length =
                sizeof(source);

            int length = recvfrom(
                sock,
                buffer,
                sizeof(buffer),
                0,
                (struct sockaddr *)&source,
                &source_length
            );

            if (length < 0) {

                if (errno == EAGAIN ||
                    errno == EWOULDBLOCK) {

                    continue;
                }

                ESP_LOGW(
                    TAG,
                    "UDP receive error: %d",
                    errno
                );

                break;
            }

            if (length != NODE_PACKET_SIZE) {
                continue;
            }

            NodePacket request;

            memcpy(
                &request,
                buffer,
                sizeof(request)
            );

            if (valid_request(
                    &request,
                    length)) {

                send_discovery_response(
                    sock,
                    &request,
                    &source
                );
            }
        }

        close(sock);

        vTaskDelay(
            pdMS_TO_TICKS(SOCKET_RETRY_MS)
        );
    }
}


esp_err_t NodeResponder_Init(void)
{
    if (responder_task_handle != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    BaseType_t result = xTaskCreate(
        responder_task,
        "node_responder",
        4096,
        NULL,
        5,
        &responder_task_handle
    );

    if (result != pdPASS) {
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(
        TAG,
        "Discovery responder initialized"
    );

    return ESP_OK;
}