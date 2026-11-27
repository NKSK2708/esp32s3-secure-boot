
#ifndef HTTPS_OTA_TRANSPORT_H
#define HTTPS_OTA_TRANSPORT_H

#include "esp_err.h"

esp_err_t https_ota_transport_update(
    const char *firmware_url
);

#endif
