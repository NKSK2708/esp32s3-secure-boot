
idf_component_register(
    SRCS "ota_manager.c"
    INCLUDE_DIRS "include"
    REQUIRES
        app_update
    PRIV_REQUIRES
        esp_partition
        efuse
)
