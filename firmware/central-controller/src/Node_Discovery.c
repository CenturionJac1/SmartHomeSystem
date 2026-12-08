#include "Node_Discovery.h"
#include "../../shared/include/nodeProtocol.h"

#include <string.h>
#include <errno.h>

#include "esp_log.h"
#include "esp_timer.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

#include "lwip/sockets.h"
#include "lwip/inet.h"

#define DISCOVERY_INTERVAL_MS 5000
#define NODE_TIMEOUT_US       20000000LL
#define RESPONSE_WINDOW_US    1000000LL

#define DISCOVERY_ADDRESS "192.168.4.255"
#define NODE_TABLE_SIZE 6

static const char *TAG = "Node_Discovery";

static DiscoveredNode nodes[NODE_TABLE_SIZE];

static SemaphoreHandle_t node_mutex = NULL;

static uint16_t discovery_sequence = 0;


/* Verify the expected profile for each remote node. */
static bool valid_node_profile(
    uint8_t node_id,
    uint8_t profile)
{
    switch (node_id) {

        case NODE_ID_LIGHT:
            return profile == NODE_PROFILE_LIGHT;

        case NODE_ID_OUTLET:
            return profile == NODE_PROFILE_POWER_OUTLET;

        case NODE_ID_HUMIDIFIER_1:
        case NODE_ID_HUMIDIFIER_2:
            return profile == NODE_PROFILE_HUMIDIFIER;

        case NODE_ID_SOIL:
            return profile == NODE_PROFILE_SOIL;

        default:
            return false;
    }
}


/* Validate an incoming discovery response. */
static bool valid_response(
    const NodePacket *packet,
    int length,
    uint16_t sequence)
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

    if (packet->messageType != MSG_DISCOVERY_RESPONSE) {
        return false;
    }

    if (packetGetSequence(packet) != sequence) {
        return false;
    }

    if (packet->result != RESULT_OK) {
        return false;
    }

    return valid_node_profile(
        packet->nodeID,
        packet->value
    );
}


/* Add or refresh a discovered node. */
static void update_node(
    const NodePacket *packet,
    const struct sockaddr_in *source)
{
    uint8_t id = packet->nodeID;

    char ip[DISCOVERED_NODE_IP_LENGTH];

    if (inet_ntop(
            AF_INET,
            &source->sin_addr,
            ip,
            sizeof(ip)) == NULL) {
        return;
    }

    xSemaphoreTake(node_mutex, portMAX_DELAY);

    DiscoveredNode *node = &nodes[id];

    bool changed =
        !node->online ||
        strcmp(node->ip, ip) != 0;

    node->node_id = id;
    node->profile = packet->value;
    node->online = true;
    node->last_seen_us = esp_timer_get_time();

    memcpy(node->ip, ip, strlen(ip) + 1);

    xSemaphoreGive(node_mutex);

    if (changed) {
        ESP_LOGI(
            TAG,
            "Discovered node %u, profile=%u, IP=%s",
            (unsigned)id,
            (unsigned)packet->value,
            ip
        );
    }
}


/* Mark nodes offline when discovery responses stop. */
static void expire_nodes(void)
{
    int64_t now = esp_timer_get_time();

    xSemaphoreTake(node_mutex, portMAX_DELAY);

    for (int id = NODE_ID_LIGHT;
         id <= NODE_ID_SOIL;
         id++) {

        DiscoveredNode *node = &nodes[id];

        if (node->online &&
            now - node->last_seen_us > NODE_TIMEOUT_US) {

            node->online = false;

            ESP_LOGW(
                TAG,
                "Node %d is offline",
                id
            );
        }
    }

    xSemaphoreGive(node_mutex);
}


/* Broadcast a discovery request and collect responses. */
static void discover_nodes(int sock)
{
    NodePacket request = {0};

    request.magic[0] = NODE_MAGIC_0;
    request.magic[1] = NODE_MAGIC_1;

    request.version = NODE_PROTOCOL_VERSION;
    request.messageType = MSG_DISCOVERY_REQUEST;

    request.nodeID = NODE_ID_BROADCAST;
    request.result = RESULT_OK;

    uint16_t sequence = ++discovery_sequence;

    packetSetSequence(&request, sequence);

    struct sockaddr_in destination = {0};

    destination.sin_family = AF_INET;
    destination.sin_port = htons(NODE_UDP_PORT);

    destination.sin_addr.s_addr =
        inet_addr(DISCOVERY_ADDRESS);

    int sent = sendto(
        sock,
        &request,
        sizeof(request),
        0,
        (struct sockaddr *)&destination,
        sizeof(destination)
    );

    if (sent != sizeof(request)) {

        ESP_LOGW(
            TAG,
            "Discovery broadcast failed: errno=%d",
            errno
        );

        return;
    }

    int64_t deadline =
        esp_timer_get_time() + RESPONSE_WINDOW_US;

    while (esp_timer_get_time() < deadline) {

        uint8_t buffer[64];

        struct sockaddr_in source = {0};

        socklen_t source_length = sizeof(source);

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
                "Discovery receive failed: errno=%d",
                errno
            );

            break;
        }

        if (length != NODE_PACKET_SIZE) {
            continue;
        }

        NodePacket response;

        memcpy(
            &response,
            buffer,
            sizeof(response)
        );

        if (valid_response(
                &response,
                length,
                sequence)) {

            update_node(&response, &source);
        }
    }
}


/* Create the UDP discovery socket. */
static int create_discovery_socket(void)
{
    int sock = socket(
        AF_INET,
        SOCK_DGRAM,
        IPPROTO_UDP
    );

    if (sock < 0) {
        return -1;
    }

    int broadcast = 1;

    if (setsockopt(
            sock,
            SOL_SOCKET,
            SO_BROADCAST,
            &broadcast,
            sizeof(broadcast)) < 0) {

        close(sock);
        return -1;
    }

    struct timeval timeout = {
        .tv_sec = 0,
        .tv_usec = 200000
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
    local.sin_port = htons(CENTRAL_UDP_PORT);
    local.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(
            sock,
            (struct sockaddr *)&local,
            sizeof(local)) < 0) {

        close(sock);
        return -1;
    }

    return sock;
}


/* Background discovery task. */
static void discovery_task(void *arg)
{
    (void)arg;

    int sock = -1;

    while (true) {

        if (sock < 0) {

            sock = create_discovery_socket();

            if (sock < 0) {

                ESP_LOGW(
                    TAG,
                    "Unable to create UDP socket"
                );

                expire_nodes();

                vTaskDelay(pdMS_TO_TICKS(2000));
                continue;
            }

            ESP_LOGI(
                TAG,
                "UDP discovery listening on port %d",
                CENTRAL_UDP_PORT
            );
        }

        discover_nodes(sock);

        expire_nodes();

        vTaskDelay(
            pdMS_TO_TICKS(DISCOVERY_INTERVAL_MS)
        );
    }
}


/* Initialize the discovery service. */
esp_err_t NodeDiscovery_Init(void)
{
    if (node_mutex != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    memset(nodes, 0, sizeof(nodes));

    node_mutex = xSemaphoreCreateMutex();

    if (node_mutex == NULL) {
        return ESP_ERR_NO_MEM;
    }

    BaseType_t result = xTaskCreate(
        discovery_task,
        "node_discovery",
        4096,
        NULL,
        5,
        NULL
    );

    if (result != pdPASS) {

        vSemaphoreDelete(node_mutex);
        node_mutex = NULL;

        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "Node discovery initialized");

    return ESP_OK;
}


/* Return a thread-safe snapshot of a remote node. */
bool NodeDiscovery_GetNode(
    uint8_t node_id,
    DiscoveredNode *node)
{
    if (node == NULL ||
        node_mutex == NULL ||
        node_id < NODE_ID_LIGHT ||
        node_id > NODE_ID_SOIL) {

        return false;
    }

    xSemaphoreTake(node_mutex, portMAX_DELAY);

    *node = nodes[node_id];

    if (node->online &&
        esp_timer_get_time() - node->last_seen_us >
            NODE_TIMEOUT_US) {

        node->online = false;
    }

    xSemaphoreGive(node_mutex);

    return node->online;
}


bool NodeDiscovery_IsOnline(uint8_t node_id)
{
    DiscoveredNode node;

    return NodeDiscovery_GetNode(
        node_id,
        &node
    );
}