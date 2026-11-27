
#include "ota_manager.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include<string.h>
#include "esp_app_desc.h"
#include "esp_efuse.h"
#include "esp_image_format.h"

static bool ota_manager_check_firmware_header(
    const uint8_t *data,
    size_t data_size);

static const char *TAG = "OTA_MANAGER";

static bool ota_session_active = false;

static size_t ota_expected_size = 0;

static size_t ota_bytes_written = 0;

static esp_ota_handle_t ota_active_handle = 0;


static const esp_partition_t *ota_update_partition = NULL;

#define OTA_HEADER_SIZE \
    (sizeof(esp_image_header_t) + \
     sizeof(esp_image_segment_header_t) + \
     sizeof(esp_app_desc_t))

static uint8_t ota_header_buffer[OTA_HEADER_SIZE];

static size_t ota_header_bytes_received = 0;

static bool ota_header_validated = false;



static void ota_manager_reset_session(void)
{
    ota_session_active = false;
    ota_expected_size = 0;
    ota_bytes_written = 0;
    ota_active_handle = 0;
    ota_update_partition = NULL;
    ota_header_bytes_received = 0;
    ota_header_validated = false;
    memset(ota_header_buffer, 0, sizeof(ota_header_buffer));
}





esp_err_t ota_manager_init(void)
{
    ESP_LOGI(TAG, "Initializing OTA Manager");

    const esp_partition_t *running_partition =
        esp_ota_get_running_partition();

    if (running_partition == NULL) {
        ESP_LOGE(TAG, "Failed to identify running partition");
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "Running partition: %s",
             running_partition->label);

    return ESP_OK;
}


const esp_partition_t *ota_manager_get_running_partition(void)
{
    const esp_partition_t *partition =
        esp_ota_get_running_partition();

    if (partition == NULL) {
        ESP_LOGE(TAG, "Unable to get running partition");
        return NULL;
    }

    ESP_LOGI(TAG, "Running partition: %s", partition->label);
    ESP_LOGI(TAG, "Partition offset: 0x%lx",
             (unsigned long)partition->address);
    ESP_LOGI(TAG, "Partition size: %lu bytes",
             (unsigned long)partition->size);

    return partition;
}


const esp_partition_t *ota_manager_get_next_partition(void)
{
    const esp_partition_t *next_partition =
        esp_ota_get_next_update_partition(NULL);

    if (next_partition == NULL) {
        ESP_LOGE(TAG, "No OTA update partition found");
        return NULL;
    }

    ESP_LOGI(TAG, "Next OTA partition: %s",
             next_partition->label);

    ESP_LOGI(TAG, "Partition offset: 0x%lx",
             (unsigned long)next_partition->address);

    ESP_LOGI(TAG, "Partition size: %lu bytes",
             (unsigned long)next_partition->size);

    return next_partition;
}



esp_err_t ota_manager_begin(
    size_t firmware_size,
    esp_ota_handle_t *update_handle)
{
    if (update_handle == NULL) {
        ESP_LOGE(TAG, "Invalid OTA handle pointer");
        return ESP_ERR_INVALID_ARG;
    }

    *update_handle = 0;

    if (ota_session_active) {
        ESP_LOGE(TAG, "OTA session already active");
        return ESP_ERR_INVALID_STATE;
    }

    const esp_partition_t *next_partition =
        ota_manager_get_next_partition();

    if (next_partition == NULL) {
        ESP_LOGE(TAG, "No OTA partition available");
        return ESP_ERR_NOT_FOUND;
    }

    if (firmware_size == 0 ||
        firmware_size > next_partition->size) {
        ESP_LOGE(TAG, "Invalid firmware size");
        return ESP_ERR_INVALID_SIZE;
    }

    esp_ota_handle_t new_handle = 0;

    esp_err_t err = esp_ota_begin(
        next_partition,
        firmware_size,
        &new_handle
    );

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "OTA begin failed: %s",
                 esp_err_to_name(err));
        return err;
    }

    ota_expected_size = firmware_size;
    ota_bytes_written = 0;
    ota_active_handle = new_handle;
    ota_update_partition = next_partition;
    ota_session_active = true;
    ota_header_bytes_received = 0;
    ota_header_validated = false;
    memset(ota_header_buffer, 0, sizeof(ota_header_buffer));

    *update_handle = new_handle;

    ESP_LOGI(TAG, "OTA session started on %s",
             next_partition->label);

    ESP_LOGI(TAG, "Expected firmware size: %lu bytes",
             (unsigned long)ota_expected_size);

    return ESP_OK;
}


static esp_err_t ota_manager_collect_header(
    esp_ota_handle_t update_handle,
    const uint8_t *data,
    size_t data_size,
    size_t *bytes_consumed)
{
    if (data == NULL || bytes_consumed == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    *bytes_consumed = 0;

    if (ota_header_validated) {
        return ESP_OK;
    }

    size_t remaining_header =
        OTA_HEADER_SIZE - ota_header_bytes_received;

    size_t bytes_to_copy =
        (data_size < remaining_header)
            ? data_size
            : remaining_header;

    memcpy(
        ota_header_buffer + ota_header_bytes_received,
        data,
        bytes_to_copy
    );

    ota_header_bytes_received += bytes_to_copy;
    *bytes_consumed = bytes_to_copy;

    if (ota_header_bytes_received < OTA_HEADER_SIZE) {
        return ESP_OK;
    }

    if (!ota_manager_check_firmware_header(
            ota_header_buffer,
            OTA_HEADER_SIZE)) {
        ESP_LOGE(TAG, "Firmware header validation failed");
        return ESP_ERR_INVALID_VERSION;
    }

    esp_err_t err = esp_ota_write(
        update_handle,
        ota_header_buffer,
        OTA_HEADER_SIZE
    );

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to write firmware header");
        return err;
    }

    ota_header_validated = true;

    ESP_LOGI(TAG, "Firmware header validated");

    return ESP_OK;
}



esp_err_t ota_manager_write(
    esp_ota_handle_t update_handle,
    const uint8_t *data,
    size_t data_size)
{
    // Step 1: Check whether an OTA session is active
    if (!ota_session_active) {
        ESP_LOGE(TAG, "No active OTA session");
        return ESP_ERR_INVALID_STATE;
    }

    // Step 2: Validate the OTA handle
    if (update_handle != ota_active_handle) {
        ESP_LOGE(TAG, "Invalid OTA update handle");
        return ESP_ERR_INVALID_ARG;
    }

    // Step 3: Validate incoming firmware data
    if (data == NULL || data_size == 0) {
        ESP_LOGE(TAG, "Invalid firmware data");
        return ESP_ERR_INVALID_ARG;
    }

    if (data_size > 4096) {
        ESP_LOGE(TAG, "Firmware chunk exceeds maximum size");
        return ESP_ERR_INVALID_SIZE;
    }

    // Step 4: Prevent exceeding the expected firmware size
    if (ota_bytes_written > ota_expected_size ||
        data_size > ota_expected_size - ota_bytes_written) {
        ESP_LOGE(TAG, "Firmware exceeds expected size");
        return ESP_ERR_INVALID_SIZE;
    }

    size_t bytes_consumed = 0;

    // Step 5: Collect and validate the initial firmware header
    if (!ota_header_validated) {
        esp_err_t err = ota_manager_collect_header(
            update_handle,
            data,
            data_size,
            &bytes_consumed
        );

        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Firmware header processing failed");

            // Abort the failed OTA session
            esp_err_t abort_err = ota_manager_abort();

            if (abort_err != ESP_OK) {
                ESP_LOGE(TAG, "OTA abort failed: %s",
                         esp_err_to_name(abort_err));
            }

            return err;
        }
    }

    // Step 6: Write any bytes remaining after header processing
    size_t remaining_size = data_size - bytes_consumed;

    if (remaining_size > 0) {
        esp_err_t err = esp_ota_write(
            update_handle,
            data + bytes_consumed,
            remaining_size
        );

        if (err != ESP_OK) {
            ESP_LOGE(TAG, "OTA write failed: %s",
                     esp_err_to_name(err));

            esp_err_t abort_err = ota_manager_abort();

            if (abort_err != ESP_OK) {
                ESP_LOGE(TAG, "OTA abort failed: %s",
                         esp_err_to_name(abort_err));
            }

            return err;
        }
    }

    // Step 7: Update the number of firmware bytes received
    ota_bytes_written += data_size;

    ESP_LOGI(TAG, "OTA progress: %lu / %lu bytes",
             (unsigned long)ota_bytes_written,
             (unsigned long)ota_expected_size);

    return ESP_OK;
}


esp_err_t ota_manager_abort(void)
{
    if (!ota_session_active) {
        ESP_LOGW(TAG, "No active OTA session to abort");
        return ESP_ERR_INVALID_STATE;
    }

    ESP_LOGW(TAG, "Aborting OTA update");

    esp_err_t err = esp_ota_abort(ota_active_handle);

    ota_manager_reset_session();

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "OTA abort failed: %s",
                 esp_err_to_name(err));
        return err;
    }

    ESP_LOGI(TAG, "OTA session aborted successfully");

    return ESP_OK;
}




esp_err_t ota_manager_finish(void)
{
    if (!ota_session_active) {
        ESP_LOGE(TAG, "No active OTA session");
        return ESP_ERR_INVALID_STATE;
    }

    // Ensure the firmware header passed validation
    if (!ota_header_validated) {
        ESP_LOGE(TAG, "Firmware header not validated");
        return ESP_ERR_INVALID_STATE;
    }

    // Ensure all expected firmware bytes were received
    if (ota_bytes_written != ota_expected_size) {
        ESP_LOGE(TAG, "Incomplete firmware image");
        return ESP_ERR_INVALID_SIZE;
    }

    if (ota_update_partition == NULL) {
        ESP_LOGE(TAG, "Update partition not found");
        return ESP_ERR_INVALID_STATE;
    }

    // Finalize the OTA operation and validate the image
    esp_err_t err = esp_ota_end(ota_active_handle);

    // esp_ota_end() consumes the OTA handle.
    // Clear session state regardless of its result.
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "OTA image validation failed: %s",
                 esp_err_to_name(err));

        ota_manager_reset_session();
        return err;
    }

    // Save the partition pointer before resetting session state
    const esp_partition_t *new_partition =
        ota_update_partition;

    // Select the new firmware for the next boot
    err = esp_ota_set_boot_partition(new_partition);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to select boot partition: %s",
                 esp_err_to_name(err));

        ota_manager_reset_session();
        return err;
    }

    ESP_LOGI(TAG, "OTA firmware validated successfully");
    ESP_LOGI(TAG, "Next boot partition: %s",
             new_partition->label);

    ota_manager_reset_session();

    return ESP_OK;
}


esp_err_t ota_manager_check_pending_verification(void)
{
    const esp_partition_t *running_partition =
        esp_ota_get_running_partition();

    if (running_partition == NULL) {
        ESP_LOGE(TAG, "Running partition not found");
        return ESP_ERR_NOT_FOUND;
    }

    esp_ota_img_states_t ota_state;

    esp_err_t err = esp_ota_get_state_partition(
        running_partition, &ota_state);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to read OTA state: %s",
                 esp_err_to_name(err));
        return err;
    }

    if (ota_state == ESP_OTA_IMG_PENDING_VERIFY) {
        ESP_LOGW(TAG, "New firmware is pending verification");
    } else {
        ESP_LOGI(TAG, "Firmware is not pending verification");
    }

    return ESP_OK;
}


esp_err_t ota_manager_confirm_firmware(void)
{
    const esp_partition_t *running_partition =
        esp_ota_get_running_partition();

    if (running_partition == NULL) {
        ESP_LOGE(TAG, "Running partition not found");
        return ESP_ERR_NOT_FOUND;
    }

    esp_ota_img_states_t ota_state;

    esp_err_t err = esp_ota_get_state_partition(
        running_partition, &ota_state);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to read OTA state");
        return err;
    }

    if (ota_state != ESP_OTA_IMG_PENDING_VERIFY) {
        ESP_LOGI(TAG, "Firmware does not require confirmation");
        return ESP_OK;
    }

    err = esp_ota_mark_app_valid_cancel_rollback();

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Firmware confirmation failed: %s",
                 esp_err_to_name(err));
        return err;
    }

    ESP_LOGI(TAG, "Firmware confirmed successfully");

    return ESP_OK;
}


esp_err_t ota_manager_rollback(void)
{
    const esp_partition_t *running =
        esp_ota_get_running_partition();

    if (running == NULL) {
        ESP_LOGE(TAG, "Running partition not found");
        return ESP_ERR_NOT_FOUND;
    }

    esp_ota_img_states_t ota_state;

    esp_err_t err = esp_ota_get_state_partition(
        running, &ota_state);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to read OTA state: %s",
                 esp_err_to_name(err));
        return err;
    }

    if (ota_state != ESP_OTA_IMG_PENDING_VERIFY) {
        ESP_LOGW(TAG, "Firmware is not pending verification");
        return ESP_ERR_INVALID_STATE;
    }

    ESP_LOGW(TAG, "Health checks failed. Requesting rollback");

    err = esp_ota_mark_app_invalid_rollback_and_reboot();

    // Normally, a successful rollback request reboots the device.
    // This code handles a failure to initiate rollback.
    ESP_LOGE(TAG, "Rollback request failed: %s",
             esp_err_to_name(err));

    return err;
}

static bool ota_manager_validate_security_version(
    const esp_app_desc_t *new_app_info)
{
    if (new_app_info == NULL) {
        ESP_LOGE(TAG, "Firmware descriptor is NULL");
        return false;
    }

    uint32_t new_secure_version = new_app_info->secure_version;

    if (!esp_efuse_check_secure_version(new_secure_version)) {
        ESP_LOGE(TAG,
                 "Firmware rejected: Security version %lu is not allowed",
                 (unsigned long)new_secure_version);
        return false;
    }

    ESP_LOGI(TAG,
             "Firmware security version %lu accepted",
             (unsigned long)new_secure_version);

    return true;
}

static bool ota_manager_check_firmware_header(
    const uint8_t *data,
    size_t data_size)
{
    const size_t descriptor_offset =
        sizeof(esp_image_header_t) +
        sizeof(esp_image_segment_header_t);

    const size_t required_size =
        descriptor_offset + sizeof(esp_app_desc_t);

    if (data == NULL || data_size < required_size) {
        ESP_LOGE(TAG, "Incomplete firmware header");
        return false;
    }

    const esp_image_header_t *image_header =
        (const esp_image_header_t *)data;

    if (image_header->magic != ESP_IMAGE_HEADER_MAGIC) {
        ESP_LOGE(TAG, "Invalid firmware image header");
        return false;
    }

    esp_app_desc_t new_app_info;

    memcpy(&new_app_info,
           data + descriptor_offset,
           sizeof(new_app_info));

    if (new_app_info.magic_word != ESP_APP_DESC_MAGIC_WORD) {
        ESP_LOGE(TAG, "Invalid application descriptor");
        return false;
    }

    return ota_manager_validate_security_version(&new_app_info);
}
bool ota_manager_is_active(void)
{
    return ota_session_active;
}