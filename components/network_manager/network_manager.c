
#include "network_manager.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "nvs_flash.h"
#include "esp_log.h"
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_netif_sntp.h"
#include <time.h>

static const char *TAG = "NETWORK_MANAGER";
static bool sntp_initialized = false;
static bool network_initialized = false;
static bool wifi_started = false;
static EventGroupHandle_t wifi_event_group = NULL;

#define WIFI_CONNECTED_BIT     BIT0
#define WIFI_DISCONNECTED_BIT  BIT1
#define WIFI_MAX_ATTEMPTS     3
#define WIFI_RETRY_DELAY_MS   2000

static void wifi_event_handler(
    void *arg,
    esp_event_base_t event_base,
    int32_t event_id,
    void *event_data)
{
    if (event_base == WIFI_EVENT &&
        event_id == WIFI_EVENT_STA_DISCONNECTED)
    {
        xEventGroupClearBits(
            wifi_event_group,
            WIFI_CONNECTED_BIT);

        xEventGroupSetBits(
            wifi_event_group,
            WIFI_DISCONNECTED_BIT);

        ESP_LOGW(TAG, "Wi-Fi disconnected");
    }
    else if (event_base == IP_EVENT &&
             event_id == IP_EVENT_STA_GOT_IP)
    {
        xEventGroupClearBits(
            wifi_event_group,
            WIFI_DISCONNECTED_BIT);

        xEventGroupSetBits(
            wifi_event_group,
            WIFI_CONNECTED_BIT);

        ESP_LOGI(TAG, "Wi-Fi connected and IP obtained");
    }
}

esp_err_t network_manager_init(void)
{
    if (network_initialized) {
        return ESP_OK;
    }

    // Step 1: Initialize NVS
    esp_err_t err = nvs_flash_init();

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "NVS initialization failed");
        return err;
    }

    // Step 2: Initialize TCP/IP infrastructure
    err = esp_netif_init();

    if (err != ESP_OK) {
        return err;
    }

    // Step 3: Create the default event loop
    err = esp_event_loop_create_default();

    if (err != ESP_OK) {
        return err;
    }

    // Step 4: Create Wi-Fi station interface
    esp_netif_t *station =
        esp_netif_create_default_wifi_sta();

    if (station == NULL) {
        return ESP_FAIL;
    }

    // Step 5: Initialize Wi-Fi driver
    wifi_init_config_t config =
        WIFI_INIT_CONFIG_DEFAULT();

    err = esp_wifi_init(&config);

    if (err != ESP_OK) {
        return err;
    }

    // Step 6: Store Wi-Fi credentials in RAM
    err = esp_wifi_set_storage(WIFI_STORAGE_RAM);

    if (err != ESP_OK) {
        return err;
    }


    // Step 7: Configure Wi-Fi station mode
    err = esp_wifi_set_mode(WIFI_MODE_STA);

    if (err != ESP_OK) {
        return err;
    }

    // Step 8: Create Wi-Fi event group
    wifi_event_group = xEventGroupCreate();

    if (wifi_event_group == NULL) {
        return ESP_ERR_NO_MEM;
    }

    // Step 9: Register disconnection event handler
    err = esp_event_handler_register(
        WIFI_EVENT,
        WIFI_EVENT_STA_DISCONNECTED,
        wifi_event_handler,
        NULL);

    if (err != ESP_OK) {
        vEventGroupDelete(wifi_event_group);
        wifi_event_group = NULL;
        return err;
    }

    // Step 10: Register IP acquisition event handler
    err = esp_event_handler_register(
        IP_EVENT,
        IP_EVENT_STA_GOT_IP,
        wifi_event_handler,
        NULL);

    if (err != ESP_OK) {
        esp_event_handler_unregister(
            WIFI_EVENT,
            WIFI_EVENT_STA_DISCONNECTED,
            wifi_event_handler);

        vEventGroupDelete(wifi_event_group);
        wifi_event_group = NULL;
        return err;
    }
    wifi_event_group = xEventGroupCreate();

    if (wifi_event_group == NULL) {
        return ESP_ERR_NO_MEM;
    }

    err = esp_event_handler_register(
        WIFI_EVENT,
        WIFI_EVENT_STA_DISCONNECTED,
        wifi_event_handler,
        NULL);

    if (err != ESP_OK) {
        vEventGroupDelete(wifi_event_group);
        wifi_event_group = NULL;
        return err;
    }

    err = esp_event_handler_register(
        IP_EVENT,
        IP_EVENT_STA_GOT_IP,
        wifi_event_handler,
        NULL);

    if (err != ESP_OK) {
        esp_event_handler_unregister(
            WIFI_EVENT,
            WIFI_EVENT_STA_DISCONNECTED,
            wifi_event_handler);

        vEventGroupDelete(wifi_event_group);
        wifi_event_group = NULL;
        return err;
    }
    network_initialized = true;

    ESP_LOGI(TAG, "Network initialization successful");

    return ESP_OK;
}

static esp_err_t network_manager_connect_once(
    const char *ssid,
    const char *password)
{
    if (!network_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    if (ssid == NULL || password == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    size_t ssid_len = strlen(ssid);
    size_t password_len = strlen(password);

    if (ssid_len == 0 || ssid_len > 32 ||
        password_len > 63 ||
        (password_len > 0 && password_len < 8)) {
        return ESP_ERR_INVALID_ARG;
    }

    if (xEventGroupGetBits(wifi_event_group)
        & WIFI_CONNECTED_BIT) {
        return ESP_ERR_INVALID_STATE;
    }

    wifi_config_t wifi_config = {0};

    memcpy(wifi_config.sta.ssid,
           ssid, ssid_len);

    memcpy(wifi_config.sta.password,
           password, password_len);

    esp_err_t err = esp_wifi_set_config(
        WIFI_IF_STA, &wifi_config);

    if (err != ESP_OK) {
        return err;
    }

    if (!wifi_started) {

        err = esp_wifi_start();

        if (err != ESP_OK) {
            return err;
        }

        wifi_started = true;
    }

    xEventGroupClearBits(
        wifi_event_group,
        WIFI_CONNECTED_BIT |
        WIFI_DISCONNECTED_BIT);

    err = esp_wifi_connect();

    if (err != ESP_OK) {
        return err;
    }

    EventBits_t bits = xEventGroupWaitBits(
        wifi_event_group,
        WIFI_CONNECTED_BIT |
        WIFI_DISCONNECTED_BIT,
        pdFALSE,
        pdFALSE,
        pdMS_TO_TICKS(15000));

    if ((bits & WIFI_CONNECTED_BIT) &&
        !(bits & WIFI_DISCONNECTED_BIT)) {

        ESP_LOGI(TAG, "Wi-Fi connection successful");

        return ESP_OK;
    }

    esp_wifi_disconnect();

    if (bits & WIFI_DISCONNECTED_BIT) {

        ESP_LOGE(TAG, "Wi-Fi connection failed");

        return ESP_FAIL;
    }

    ESP_LOGE(TAG, "Wi-Fi connection timed out");

    return ESP_ERR_TIMEOUT;
}



esp_err_t network_manager_connect(
    const char *ssid,
    const char *password)
{
    esp_err_t err = ESP_FAIL;

    for (int attempt = 1;
         attempt <= WIFI_MAX_ATTEMPTS;
         attempt++) {

        ESP_LOGI(TAG,
                 "Wi-Fi connection attempt %d/%d",
                 attempt,
                 WIFI_MAX_ATTEMPTS);

        err = network_manager_connect_once(
            ssid, password);

        if (err == ESP_OK) {
            return ESP_OK;
        }

        // Do not retry permanent or unexpected errors
        if (err != ESP_FAIL &&
            err != ESP_ERR_TIMEOUT) {
            return err;
        }

        if (attempt < WIFI_MAX_ATTEMPTS) {

            ESP_LOGW(TAG, "Retrying Wi-Fi connection");

            vTaskDelay(
                pdMS_TO_TICKS(WIFI_RETRY_DELAY_MS));
        }
    }

    ESP_LOGE(TAG, "All Wi-Fi connection attempts failed");

    return err;
}

esp_err_t network_manager_disconnect(void)
{
    if (!network_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    if (!wifi_started) {
        return ESP_OK;
    }

    esp_err_t err = esp_wifi_disconnect();

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi disconnection failed");
        return err;
    }

    xEventGroupClearBits(
        wifi_event_group,
        WIFI_CONNECTED_BIT);

    ESP_LOGI(TAG, "Wi-Fi disconnection requested");

    return ESP_OK;
}
bool network_manager_is_connected(void)
{
    if (!network_initialized) {
        return false;
    }

    EventBits_t bits =
        xEventGroupGetBits(wifi_event_group);

    return (bits & WIFI_CONNECTED_BIT) != 0;
}
esp_err_t network_manager_sync_time(void)
{
    if (!network_manager_is_connected()) {
        ESP_LOGE(TAG, "Network unavailable");
        return ESP_ERR_INVALID_STATE;
    }

    if (!sntp_initialized) {

        esp_sntp_config_t config =
            ESP_NETIF_SNTP_DEFAULT_CONFIG(
                "pool.ntp.org");

        esp_err_t err =
            esp_netif_sntp_init(&config);

        if (err != ESP_OK) {
            return err;
        }

        sntp_initialized = true;
    }

    ESP_LOGI(TAG, "Waiting for time synchronization");

    esp_err_t err = esp_netif_sntp_sync_wait(
        pdMS_TO_TICKS(15000));

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Time synchronization failed");
        return err;
    }

    time_t now;
    time(&now);

    struct tm timeinfo;
    gmtime_r(&now, &timeinfo);

    char time_buffer[64];

    strftime(
        time_buffer,
        sizeof(time_buffer),
        "%Y-%m-%d %H:%M:%S UTC",
        &timeinfo);

    ESP_LOGI(TAG, "System time: %s", time_buffer);

    return ESP_OK;
}