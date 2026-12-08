idf_component_register(
    SRCS
        "../src/main.c"
        "../src/Node_WiFi.c"
        "../src/Node_Responder.c"

    INCLUDE_DIRS
        "../include"
        "../../shared/include"

    REQUIRES
        esp_wifi
        esp_event
        esp_netif
        nvs_flash
        freertos
        lwip
        log
)

if(NOT DEFINED DEVICE_NODE_ID)
    set(DEVICE_NODE_ID 2)
endif()

target_compile_definitions(
    ${COMPONENT_LIB}
    PRIVATE
    DEVICE_NODE_ID=${DEVICE_NODE_ID}
)