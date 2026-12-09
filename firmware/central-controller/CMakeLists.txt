idf_component_register(
    SRCS
        "src/main.c"
        "src/Device_Manager.c"
        "src/HTTP_Server.c"
        "src/Node_Discovery.c"
        "src/Node_Client.c"

    INCLUDE_DIRS
        "include"

    REQUIRES
        esp_timer
        esp_http_server
        esp_http_client
        esp_event
        esp_netif
        esp_wifi
        freertos
        lwip
        nvs_flash
        log

    EMBED_TXTFILES
        "../../website/index.html"
)