#include "Node_Client.h"
#include "Node_Discovery.h"

#include "esp_http_client.h"
#include "esp_log.h"

#include <stdio.h>
#include <string.h>
#include <stdbool.h>


#define NODE_HTTP_TIMEOUT_MS 1000
#define HUMIDIFIER_HTTP_TIMEOUT_MS 6000
#define NODE_HTTP_PORT 80

static const char *TAG = "Node_Client";


typedef struct {

    char *buffer;

    size_t capacity;

    size_t length;

    bool overflow;

} ResponseBuffer;


/* =========================================================
 * HTTP response event handler
 * ========================================================= */

static esp_err_t http_event_handler(
    esp_http_client_event_t *event)
{
    ResponseBuffer *response =
        (ResponseBuffer *)event->user_data;

    if (response == NULL) {
        return ESP_OK;
    }

    if (event->event_id != HTTP_EVENT_ON_DATA) {
        return ESP_OK;
    }

    if (event->data == NULL ||
        event->data_len <= 0) {

        return ESP_OK;
    }

    size_t incoming =
        (size_t)event->data_len;

    size_t remaining =
        response->capacity -
        response->length - 1;

    if (incoming > remaining) {

        response->overflow = true;

        return ESP_OK;
    }

    memcpy(
        response->buffer + response->length,
        event->data,
        incoming
    );

    response->length += incoming;

    response->buffer[response->length] = '\0';

    return ESP_OK;
}


/* =========================================================
 * Execute an HTTP request to a discovered node
 * ========================================================= */

static esp_err_t perform_request(
    uint8_t node_id,
    esp_http_client_method_t method,
    const char *path,
    const char *body,
    char *response,
    size_t response_size)
{
    if (path == NULL ||
        response == NULL ||
        response_size < 2) {

        return ESP_ERR_INVALID_ARG;
    }

    response[0] = '\0';

    DiscoveredNode node = {0};

    if (!NodeDiscovery_GetNode(
            node_id,
            &node)) {

        ESP_LOGD(
            TAG,
            "Node %u is offline",
            (unsigned)node_id
        );

        return ESP_ERR_INVALID_STATE;
    }

    char url[96];

    int url_length = snprintf(
        url,
        sizeof(url),
        "http://%s:%d%s",
        node.ip,
        NODE_HTTP_PORT,
        path
    );

    if (url_length < 0 ||
        url_length >= (int)sizeof(url)) {

        return ESP_ERR_INVALID_ARG;
    }

    ResponseBuffer response_buffer = {

        .buffer = response,

        .capacity = response_size,

        .length = 0,

        .overflow = false
    };

    esp_http_client_config_t config = {

        .url = url,

        .method = method,

        .timeout_ms =
            (node_id == 3 && method == HTTP_METHOD_POST)
                ? HUMIDIFIER_HTTP_TIMEOUT_MS
                : NODE_HTTP_TIMEOUT_MS,

        .event_handler = http_event_handler,

        .user_data = &response_buffer,

        .disable_auto_redirect = true,

        .buffer_size = 1024
    };

    esp_http_client_handle_t client =
        esp_http_client_init(&config);

    if (client == NULL) {

        return ESP_ERR_NO_MEM;
    }

    esp_err_t result = ESP_OK;

    if (method == HTTP_METHOD_POST) {

        if (body == NULL) {

            esp_http_client_cleanup(client);

            return ESP_ERR_INVALID_ARG;
        }

        result = esp_http_client_set_header(
            client,
            "Content-Type",
            "application/x-www-form-urlencoded"
        );

        if (result == ESP_OK) {

            result = esp_http_client_set_post_field(
                client,
                body,
                strlen(body)
            );
        }

        if (result != ESP_OK) {

            esp_http_client_cleanup(client);

            return result;
        }
    }

    result = esp_http_client_perform(client);

    int status_code = 0;

    if (result == ESP_OK) {

        status_code =
            esp_http_client_get_status_code(client);
    }

    esp_http_client_cleanup(client);

    if (result != ESP_OK) {

        ESP_LOGW(
            TAG,
            "Node %u request failed: %s",
            (unsigned)node_id,
            esp_err_to_name(result)
        );

        return result;
    }

    if (response_buffer.overflow) {

        ESP_LOGW(
            TAG,
            "Node %u response too large",
            (unsigned)node_id
        );

        return ESP_ERR_INVALID_SIZE;
    }

    if (status_code >= 200 &&
        status_code < 300) {

        return ESP_OK;
    }

    ESP_LOGW(
        TAG,
        "Node %u returned HTTP %d",
        (unsigned)node_id,
        status_code
    );

    switch (status_code) {

        case 400:

            return ESP_ERR_INVALID_ARG;

        case 409:
        case 503:

            return ESP_ERR_INVALID_STATE;

        case 408:
        case 504:

            return ESP_ERR_TIMEOUT;

        default:

            return ESP_FAIL;
    }
}


/* =========================================================
 * GET /status
 * ========================================================= */

esp_err_t NodeClient_GetStatus(
    uint8_t node_id,
    char *response,
    size_t response_size)
{
    return perform_request(
        node_id,
        HTTP_METHOD_GET,
        "/status",
        NULL,
        response,
        response_size
    );
}


/* =========================================================
 * POST /control
 * ========================================================= */

esp_err_t NodeClient_Control(
    uint8_t node_id,
    const char *action,
    const char *value)
{
    if (action == NULL ||
        action[0] == '\0') {

        return ESP_ERR_INVALID_ARG;
    }

    char body[128];

    int length;

    if (value != NULL) {

        length = snprintf(
            body,
            sizeof(body),
            "action=%s&value=%s",
            action,
            value
        );

    } else {

        length = snprintf(
            body,
            sizeof(body),
            "action=%s",
            action
        );
    }

    if (length < 0 ||
        length >= (int)sizeof(body)) {

        return ESP_ERR_INVALID_ARG;
    }

    char response[256];

    esp_err_t result = perform_request(
        node_id,
        HTTP_METHOD_POST,
        "/control",
        body,
        response,
        sizeof(response)
    );

    if (result == ESP_OK) {

        ESP_LOGI(
            TAG,
            "Node %u accepted command: %s",
            (unsigned)node_id,
            body
        );
    }

    return result;
}