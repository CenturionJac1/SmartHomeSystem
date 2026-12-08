idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "../include"
    PRIV_REQUIRES
        esp_driver_ledc
        esp_http_server
        esp_event
        esp_netif
        freertos
        nvs_flash
        protocol_examples_common
)