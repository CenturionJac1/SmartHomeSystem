
idf_component_register(
    SRCS
        "src/main.c"
        "src/Device_Manager.c"
        "src/HTTP_Server.c"
        "src/Node_Discovery.c"

        "../smart-light/src/main.c"
        "../smart-light/src/FSM.c"
        "../smart-light/src/Relay_Control.c"
        "../smart-light/src/Sensor_Read.c"
        "../smart-light/src/Timer.c"

        "../smart-outlet/src/main.c"
        "../smart-outlet/src/Power_Sensor.c"

        "../humidifier/src/main.c"

        "../moisture-sensor/src/main.c"

    INCLUDE_DIRS
        "include"
        "../smart-light/include"
        "../smart-outlet/include"
        "../humidifier/include"
        "../moisture-sensor/include"

    REQUIRES
        driver
        esp_driver_gpio
        esp_driver_ledc
        esp_driver_uart
        esp_adc
        esp_timer
        esp_http_server
        esp_event
        esp_netif
        esp_wifi
        freertos
        lwip
        nvs_flash
        protocol_examples_common

    EMBED_TXTFILES
        "../../website/index.html"
)

target_compile_definitions(
    ${COMPONENT_LIB}
    PRIVATE
    SMART_HOME_INTEGRATED=1
)
