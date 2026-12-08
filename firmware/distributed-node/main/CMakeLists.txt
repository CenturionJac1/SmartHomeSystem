if(NOT DEFINED DEVICE_NODE_ID)
    set(DEVICE_NODE_ID 2)
endif()

set(NODE_SOURCES
    "../src/main.c"
    "../src/Node_WiFi.c"
    "../src/Node_Responder.c"
    "../src/Node_Server.c"
)

set(NODE_INCLUDES
    "../include"
    "../../shared/include"
    "$ENV{IDF_PATH}/examples/common_components/protocol_examples_common/include"
)

# Smart Light
if(DEVICE_NODE_ID STREQUAL "1")

    list(APPEND NODE_SOURCES
        "../../smart-light/src/main.c"
        "../../smart-light/src/FSM.c"
        "../../smart-light/src/Relay_Control.c"
        "../../smart-light/src/Sensor_Read.c"
        "../../smart-light/src/Timer.c"
    )

    list(APPEND NODE_INCLUDES
        "../../smart-light/include"
    )

# Smart Outlet + PZEM
elseif(DEVICE_NODE_ID STREQUAL "2")

    list(APPEND NODE_SOURCES
        "../../smart-outlet/src/main.c"
        "../../smart-outlet/src/Power_Sensor.c"
    )

    list(APPEND NODE_INCLUDES
        "../../smart-outlet/include"
    )

# Humidifier 1
elseif(DEVICE_NODE_ID STREQUAL "3")

    list(APPEND NODE_SOURCES
        "../../humidifier/src/main.c"
    )

    list(APPEND NODE_INCLUDES
        "../../humidifier/include"
    )

# Soil Moisture
elseif(DEVICE_NODE_ID STREQUAL "5")

    list(APPEND NODE_SOURCES
        "../../moisture-sensor/src/main.c"
    )

    list(APPEND NODE_INCLUDES
        "../../moisture-sensor/include"
    )

endif()

idf_component_register(
    SRCS ${NODE_SOURCES}

    INCLUDE_DIRS ${NODE_INCLUDES}

    REQUIRES
        driver
        esp_driver_gpio
        esp_driver_ledc
        esp_driver_uart
        esp_adc
        esp_timer
        esp_wifi
        esp_event
        esp_netif
        esp_http_server
        nvs_flash
        freertos
        lwip
        log
)

target_compile_definitions(
    ${COMPONENT_LIB}
    PRIVATE
        DEVICE_NODE_ID=${DEVICE_NODE_ID}
        SMART_HOME_INTEGRATED=1
)

if(DEVICE_NODE_ID STREQUAL "3")

    target_compile_definitions(
        ${COMPONENT_LIB}
        PRIVATE
            SINGLE_HUMIDIFIER_NODE=1
    )

endif()