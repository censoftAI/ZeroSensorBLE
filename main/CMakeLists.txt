idf_component_register(
    SRCS "main.c" "cli.c" "config.c" "led.c" "ble.c" "dht22.c"
    INCLUDE_DIRS "."
    REQUIRES
        esp_adc
        esp_driver_gpio
        esp_driver_usb_serial_jtag
        esp_driver_rmt
        bt
        nvs_flash
        json
)

target_compile_definitions(${COMPONENT_LIB} PRIVATE APP_VERSION=\"${PROJECT_VER}\")
