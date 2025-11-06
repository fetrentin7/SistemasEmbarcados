idf_component_register(
    SRCS "hello_world_main.c"
    INCLUDE_DIRS "."
    REQUIRES lora esp_wifi esp_event nvs_flash mqtt freertos driver

)
