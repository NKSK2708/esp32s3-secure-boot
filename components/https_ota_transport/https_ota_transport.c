
#include "https_ota_transport.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_log.h"
#include "ota_manager.h"
#include <string.h>
#include <stdint.h>
#include <stdlib.h>
static const char *TAG = "HTTPS_OTA";

static void https_ota_abort_if_active(void)
{
    if (ota_manager_is_active()) {

        esp_err_t err = ota_manager_abort();

        if (err != ESP_OK) {
            ESP_LOGE(TAG, "OTA abort failed: %s",
                     esp_err_to_name(err));
        }
    }
}


esp_err_t https_ota_transport_update(
    const char *firmware_url)
{
    // Step 1: Validate the firmware URL
    if (firmware_url == NULL ||
        strncmp(firmware_url, "https://", 8) != 0) {

        ESP_LOGE(TAG, "Invalid HTTPS firmware URL");
        return ESP_ERR_INVALID_ARG;
    }

    // Step 2: Configure the HTTPS client
    esp_http_client_config_t config = {
        .url = firmware_url,
        .timeout_ms = 10000,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .disable_auto_redirect = true
    };

    // Step 3: Initialize the HTTPS client
    esp_http_client_handle_t client =
        esp_http_client_init(&config);

    if (client == NULL) {
        ESP_LOGE(TAG, "HTTPS client initialization failed");
        return ESP_FAIL;
    }

    // Step 4: Establish the HTTPS connection
    esp_err_t err = esp_http_client_open(client, 0);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "HTTPS connection failed: %s",
                 esp_err_to_name(err));

        esp_http_client_cleanup(client);
        return err;
    }

    ESP_LOGI(TAG, "HTTPS connection established");

    // Step 5: Read HTTP response headers
    int64_t firmware_size =
        esp_http_client_fetch_headers(client);

    // Step 6: Check HTTP response status
    int status_code =
        esp_http_client_get_status_code(client);

    if (status_code != 200) {

        ESP_LOGE(TAG, "Unexpected HTTP status: %d",
                 status_code);

        esp_http_client_close(client);
        esp_http_client_cleanup(client);

        return ESP_FAIL;
    }

    // Step 7: Validate firmware size
    if (firmware_size <= 0 ||
        firmware_size > SIZE_MAX ||
        esp_http_client_is_chunked_response(client)) {

        ESP_LOGE(TAG, "Invalid or unsupported firmware size");

        esp_http_client_close(client);
        esp_http_client_cleanup(client);

        return ESP_ERR_INVALID_SIZE;
    }

    ESP_LOGI(TAG, "HTTP response status: %d",
             status_code);

    ESP_LOGI(TAG, "Firmware size: %lld bytes",
             (long long)firmware_size);

    
    // Step 8: Start the OTA session
    esp_ota_handle_t update_handle = 0;

    err = ota_manager_begin(
        (size_t)firmware_size,
        &update_handle
    );

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start OTA session: %s",
                 esp_err_to_name(err));

        esp_http_client_close(client);
        esp_http_client_cleanup(client);

        return err;
    }

    ESP_LOGI(TAG, "OTA session started successfully");


    // Step 9: Allocate firmware download buffer
    const size_t buffer_size = 4096;

    uint8_t *buffer = malloc(buffer_size);

    if (buffer == NULL) {
        ESP_LOGE(TAG, "Failed to allocate download buffer");

        https_ota_abort_if_active();
        esp_http_client_close(client);
        esp_http_client_cleanup(client);

        return ESP_ERR_NO_MEM;
    }

    size_t total_received = 0;

    // Step 10: Download firmware in chunks
    while (total_received < (size_t)firmware_size) {

        size_t remaining =
            (size_t)firmware_size - total_received;

        size_t read_size =
            remaining < buffer_size
                ? remaining
                : buffer_size;

        int bytes_read = esp_http_client_read(
            client,
            (char *)buffer,
            read_size
        );

        if (bytes_read <= 0) {
            ESP_LOGE(TAG, "Firmware download interrupted");

            free(buffer);
            ota_manager_abort();
            esp_http_client_close(client);
            esp_http_client_cleanup(client);

            return ESP_FAIL;
        }

        err = ota_manager_write(
            update_handle,
            buffer,
            (size_t)bytes_read
        );

        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Firmware write failed: %s",
                     esp_err_to_name(err));

            free(buffer);
            ota_manager_abort();
            esp_http_client_close(client);
            esp_http_client_cleanup(client);

            return err;
        }

        total_received += (size_t)bytes_read;

        ESP_LOGI(TAG, "Downloaded: %lu / %lu bytes",
                 (unsigned long)total_received,
                 (unsigned long)firmware_size);
    }


    free(buffer);

    // Step 11: Verify download completeness
    if (total_received != (size_t)firmware_size ||
        !esp_http_client_is_complete_data_received(client)) {

        ESP_LOGE(TAG, "Incomplete firmware download");

        ota_manager_abort();
        esp_http_client_close(client);
        esp_http_client_cleanup(client);

        return ESP_ERR_INVALID_SIZE;
    }

    ESP_LOGI(TAG, "Firmware download completed");

    // Step 12: Finalize the OTA update
    err = ota_manager_finish();

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "OTA finalization failed: %s",
                 esp_err_to_name(err));

        ota_manager_abort();
        esp_http_client_close(client);
        esp_http_client_cleanup(client);

        return err;
    }

    // Step 13: Release HTTPS resources
    esp_http_client_close(client);
    esp_http_client_cleanup(client);

    ESP_LOGI(TAG, "HTTPS OTA update successful");
    ESP_LOGI(TAG, "New firmware selected for next boot");

    return ESP_OK;
}
