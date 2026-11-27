
#ifndef OTA_MANAGER_H
#define OTA_MANAGER_H

#include "esp_err.h"
#include "esp_partition.h"
#include "esp_ota_ops.h"

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
// Initialize the OTA manager
esp_err_t ota_manager_init(void);

// Get the currently running application partition
const esp_partition_t *ota_manager_get_running_partition(void);

// Get the partition available for the next firmware update
const esp_partition_t *ota_manager_get_next_partition(void);

// Begin an OTA firmware update
esp_err_t ota_manager_begin(
    size_t firmware_size,
    esp_ota_handle_t *update_handle
);

// Write a firmware chunk to the OTA partition
esp_err_t ota_manager_write(
    esp_ota_handle_t update_handle,
    const uint8_t *data,
    size_t data_size
);


esp_err_t ota_manager_abort(void);

esp_err_t ota_manager_finish(void);

esp_err_t ota_manager_check_pending_verification(void);

esp_err_t ota_manager_confirm_firmware(void);
bool ota_manager_is_active(void);
esp_err_t ota_manager_rollback(void);
#endif // OTA_MANAGER_H
