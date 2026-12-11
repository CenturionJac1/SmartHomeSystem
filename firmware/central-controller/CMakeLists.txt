idf_component_register(
    SRCS
        "src/main.c"
        "src/Device_Manager.c"
        "src/HTTP_Server.c"
        "src/Node_Discovery.c"
        "src/Node_Client.c"
        "../moisture-sensor/src/main.c"

    INCLUDE_DIRS
        "include"
        "../moisture-sensor/include"

    REQUIRES
        esp_adc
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

target_compile_definitions(${COMPONENT_LIB} PRIVATE SMART_HOME_INTEGRATED=1)