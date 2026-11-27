
idf_component_register(
    SRCS "https_ota_transport.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES
        esp_http_client
        ota_manager
        mbedtls
)
