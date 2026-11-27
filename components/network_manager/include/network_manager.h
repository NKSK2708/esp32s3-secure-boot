
#ifndef NETWORK_MANAGER_H
#define NETWORK_MANAGER_H

#include "esp_err.h"
#include <stdbool.h>

// Initialize network infrastructure
esp_err_t network_manager_init(void);

// Connect to a Wi-Fi network
esp_err_t network_manager_connect(
    const char *ssid,
    const char *password
);

// Check network connection status
bool network_manager_is_connected(void);

// Disconnect from Wi-Fi
esp_err_t network_manager_disconnect(void);
esp_err_t network_manager_sync_time(void);

#endif
