idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    REQUIRES components esp_timer nvs_flash
)
