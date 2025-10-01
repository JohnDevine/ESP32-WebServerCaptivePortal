/**
 * @file captive_portal.c
 * @brief WiFi Access Point with Captive Portal Implementation
 * @version 1.0.0
 * @date 2025-10-01
 * @author john.h.devine@gmail.com
 * @copyright Copyright (c) 2025 John Devine
 */

#include "captive_portal.h"

// ESP-IDF includes
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "lwip/err.h"
#include "lwip/sys.h"
#include "lwip/ip4_addr.h"
#include "esp_mac.h"
#include "esp_vfs.h"
#include "lwip/sockets.h"
#include "lwip/netdb.h"

// =============================
// Configuration Constants
// =============================
#define WIFI_AP_SSID "ESP32-CaptivePortal"
#define WIFI_AP_PASSWORD "password123"
#define WIFI_AP_CHANNEL 1
#define WIFI_AP_MAX_CONNECTIONS 4
#define CAPTIVE_PORTAL_PORT 80
#define AP_IP_ADDR "192.168.4.1"
#define AP_GATEWAY "192.168.4.1"
#define AP_NETMASK "255.255.255.0"
#define MAX_FILE_SIZE 65536
#define WEB_MOUNT_POINT "/data"
#define DNS_PORT 53
#define DNS_MAX_LEN 512

static const char *TAG = "CAPTIVE_PORTAL";

// Global HTTP server handle
static httpd_handle_t server = NULL;

// DNS server task handle
static TaskHandle_t dns_task_handle = NULL;

// =============================
// Function Prototypes
// =============================
static esp_err_t init_nvs(void);
static esp_err_t init_wifi_ap(void);
static esp_err_t start_webserver(void);
static esp_err_t serve_file(httpd_req_t *req, const char *filename);
static esp_err_t index_handler(httpd_req_t *req);
static esp_err_t about_handler(httpd_req_t *req);
static esp_err_t configuration_handler(httpd_req_t *req);
static esp_err_t restart_handler(httpd_req_t *req);
static esp_err_t systeminformation_handler(httpd_req_t *req);
static esp_err_t captive_portal_handler(httpd_req_t *req);
static void dns_server_task(void *pvParameters);
static esp_err_t start_dns_server(void);
static void wifi_event_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data);

// =============================
// Main Setup Function
// =============================

esp_err_t setup_wifi_ap_captive_portal(void)
{
    ESP_LOGI(TAG, "Setting up WiFi Access Point with Captive Portal v1.0.0");
    ESP_LOGI(TAG, "Author: john.h.devine@gmail.com");
    
    esp_err_t ret;
    
    // Initialize NVS
    ret = init_nvs();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to initialize NVS: %s", esp_err_to_name(ret));
        return ret;
    }
    
    // Initialize WiFi Access Point
    ret = init_wifi_ap();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to initialize WiFi AP: %s", esp_err_to_name(ret));
        return ret;
    }
    
    // Start web server
    ret = start_webserver();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start web server: %s", esp_err_to_name(ret));
        return ret;
    }
    
    ESP_LOGI(TAG, "Captive Portal started successfully");
    ESP_LOGI(TAG, "AP SSID: %s", WIFI_AP_SSID);
    ESP_LOGI(TAG, "AP IP: %s", AP_IP_ADDR);
    ESP_LOGI(TAG, "Web server running on port %d", CAPTIVE_PORTAL_PORT);
    
    return ESP_OK;
}

// =============================
// Initialization Functions
// =============================

static esp_err_t init_nvs(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    return ret;
}

static esp_err_t init_wifi_ap(void)
{
    ESP_LOGI(TAG, "Initializing WiFi Access Point...");
    
    // Initialize network interface
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    
    esp_netif_t *ap_netif = esp_netif_create_default_wifi_ap();
    
    // Configure static IP for AP
    esp_netif_ip_info_t ip_info;
    IP4_ADDR(&ip_info.ip, 192, 168, 4, 1);
    IP4_ADDR(&ip_info.gw, 192, 168, 4, 1);
    IP4_ADDR(&ip_info.netmask, 255, 255, 255, 0);
    
    ESP_ERROR_CHECK(esp_netif_dhcps_stop(ap_netif));
    ESP_ERROR_CHECK(esp_netif_set_ip_info(ap_netif, &ip_info));
    ESP_ERROR_CHECK(esp_netif_dhcps_start(ap_netif));
    
    // Initialize WiFi
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    
    // Register event handler
    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT,
                                                        ESP_EVENT_ANY_ID,
                                                        &wifi_event_handler,
                                                        NULL,
                                                        NULL));
    
    // Configure WiFi AP
    wifi_config_t wifi_config = {
        .ap = {
            .ssid = WIFI_AP_SSID,
            .ssid_len = strlen(WIFI_AP_SSID),
            .channel = WIFI_AP_CHANNEL,
            .password = WIFI_AP_PASSWORD,
            .max_connection = WIFI_AP_MAX_CONNECTIONS,
            .authmode = WIFI_AUTH_WPA_WPA2_PSK
        },
    };
    
    if (strlen(WIFI_AP_PASSWORD) == 0) {
        wifi_config.ap.authmode = WIFI_AUTH_OPEN;
    }
    
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());
    
    ESP_LOGI(TAG, "WiFi AP started. SSID: %s, Password: %s", WIFI_AP_SSID, WIFI_AP_PASSWORD);
    
    return ESP_OK;
}

// =============================
// HTTP Server Functions
// =============================

static esp_err_t start_webserver(void)
{
    ESP_LOGI(TAG, "Starting HTTP server...");
    
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = CAPTIVE_PORTAL_PORT;
    config.max_uri_handlers = 10;
    config.lru_purge_enable = true;
    
    if (httpd_start(&server, &config) == ESP_OK) {
        ESP_LOGI(TAG, "Registering URI handlers");
        
        // Main page handlers
        httpd_uri_t index_uri = {
            .uri = "/",
            .method = HTTP_GET,
            .handler = index_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &index_uri);
        
        httpd_uri_t index_html_uri = {
            .uri = "/index.html",
            .method = HTTP_GET,
            .handler = index_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &index_html_uri);
        
        // Other page handlers
        httpd_uri_t about_uri = {
            .uri = "/about.html",
            .method = HTTP_GET,
            .handler = about_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &about_uri);
        
        httpd_uri_t config_uri = {
            .uri = "/configuration.html",
            .method = HTTP_GET,
            .handler = configuration_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &config_uri);
        
        httpd_uri_t restart_uri = {
            .uri = "/restart.html",
            .method = HTTP_GET,
            .handler = restart_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &restart_uri);
        
        httpd_uri_t sysinfo_uri = {
            .uri = "/systeminformation.html",
            .method = HTTP_GET,
            .handler = systeminformation_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &sysinfo_uri);
        
        // Captive portal detection handlers
        httpd_uri_t captive_uri = {
            .uri = "/*",
            .method = HTTP_GET,
            .handler = captive_portal_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &captive_uri);
        
        return ESP_OK;
    }
    
    ESP_LOGE(TAG, "Failed to start HTTP server");
    return ESP_FAIL;
}

// =============================
// HTTP Request Handlers
// =============================

static esp_err_t serve_file(httpd_req_t *req, const char *filename)
{
    char filepath[256];
    snprintf(filepath, sizeof(filepath), "%s/%s", WEB_MOUNT_POINT, filename);
    
    FILE *file = fopen(filepath, "r");
    if (file == NULL) {
        ESP_LOGE(TAG, "Failed to open file: %s", filepath);
        httpd_resp_send_404(req);
        return ESP_FAIL;
    }
    
    // Get file size
    fseek(file, 0, SEEK_END);
    long file_size = ftell(file);
    fseek(file, 0, SEEK_SET);
    
    if (file_size > MAX_FILE_SIZE) {
        ESP_LOGE(TAG, "File too large: %s (%ld bytes)", filepath, file_size);
        fclose(file);
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    
    // Set content type
    if (strstr(filename, ".html")) {
        httpd_resp_set_type(req, "text/html");
    } else if (strstr(filename, ".css")) {
        httpd_resp_set_type(req, "text/css");
    } else if (strstr(filename, ".js")) {
        httpd_resp_set_type(req, "application/javascript");
    }
    
    // Add captive portal headers
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache, no-store, must-revalidate");
    httpd_resp_set_hdr(req, "Pragma", "no-cache");
    httpd_resp_set_hdr(req, "Expires", "0");
    
    // Read and send file content
    char *buffer = malloc(file_size + 1);
    if (buffer == NULL) {
        ESP_LOGE(TAG, "Failed to allocate memory for file: %s", filepath);
        fclose(file);
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    
    size_t bytes_read = fread(buffer, 1, file_size, file);
    buffer[bytes_read] = '\0';
    
    fclose(file);
    
    esp_err_t ret = httpd_resp_send(req, buffer, bytes_read);
    free(buffer);
    
    if (ret == ESP_OK) {
        ESP_LOGI(TAG, "Served file: %s (%zu bytes)", filename, bytes_read);
    }
    
    return ret;
}

static esp_err_t index_handler(httpd_req_t *req)
{
    return serve_file(req, "index.html");
}

static esp_err_t about_handler(httpd_req_t *req)
{
    return serve_file(req, "about.html");
}

static esp_err_t configuration_handler(httpd_req_t *req)
{
    return serve_file(req, "configuration.html");
}

static esp_err_t restart_handler(httpd_req_t *req)
{
    return serve_file(req, "restart.html");
}

static esp_err_t systeminformation_handler(httpd_req_t *req)
{
    return serve_file(req, "systeminformation.html");
}

static esp_err_t captive_portal_handler(httpd_req_t *req)
{
    ESP_LOGI(TAG, "Captive portal request: %s", req->uri);
    
    // Common captive portal detection URLs
    if (strstr(req->uri, "generate_204") ||
        strstr(req->uri, "connecttest") ||
        strstr(req->uri, "hotspot-detect") ||
        strstr(req->uri, "success.txt")) {
        
        // Redirect to captive portal
        httpd_resp_set_status(req, "302 Found");
        httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
        httpd_resp_send(req, NULL, 0);
        return ESP_OK;
    }
    
    // For any other unknown requests, serve the index page
    return serve_file(req, "index.html");
}

// =============================
// Event Handlers
// =============================

static void wifi_event_handler(void* arg, esp_event_base_t event_base,
                               int32_t event_id, void* event_data)
{
    if (event_id == WIFI_EVENT_AP_STACONNECTED) {
        wifi_event_ap_staconnected_t* event = (wifi_event_ap_staconnected_t*) event_data;
        ESP_LOGI(TAG, "Station "MACSTR" joined, AID=%d",
                 MAC2STR(event->mac), event->aid);
    } else if (event_id == WIFI_EVENT_AP_STADISCONNECTED) {
        wifi_event_ap_stadisconnected_t* event = (wifi_event_ap_stadisconnected_t*) event_data;
        ESP_LOGI(TAG, "Station "MACSTR" left, AID=%d",
                 MAC2STR(event->mac), event->aid);
    }
}