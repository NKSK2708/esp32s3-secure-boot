idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    REQUIRES
        secure_boot_manager
        ota_manager
        https_ota_transport
        network_manager
    PRIV_REQUIRES
        esp_partition
)