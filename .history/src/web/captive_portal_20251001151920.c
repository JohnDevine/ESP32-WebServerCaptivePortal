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
#include "esp_system.h"
#include "lwip/sockets.h"
#include "lwip/netdb.h"

// =============================
// Configuration Constants
// =============================
#define WIFI_AP_SSID "ESP32-CaptivePortal"
#define WIFI_AP_PASSWORD ""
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
static esp_err_t restart_get_handler(httpd_req_t *req);
static esp_err_t restart_post_handler(httpd_req_t *req);
static esp_err_t test_handler(httpd_req_t *req);
static esp_err_t test_post_handler(httpd_req_t *req);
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
    
    // Start DNS server for captive portal
    ret = start_dns_server();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start DNS server: %s", esp_err_to_name(ret));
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
    
    ESP_LOGI(TAG, "WiFi AP started. SSID: %s (Open Network)", WIFI_AP_SSID);
    
    return ESP_OK;
}

// =============================
// HTTP Server Functions
// =============================

static esp_err_t start_webserver(void)
{
    ESP_LOGI(TAG, "Starting HTTP server...");
    ESP_LOGI(TAG, "Webserver build timestamp: %s %s", __DATE__, __TIME__);
    
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = CAPTIVE_PORTAL_PORT;
    config.max_uri_handlers = 16;  // Increased from 10 to accommodate all handlers
    config.lru_purge_enable = true;
    
    if (httpd_start(&server, &config) == ESP_OK) {
        ESP_LOGI(TAG, "Registering URI handlers");
        
        // Test handler - should be first
        httpd_uri_t test_uri = {
            .uri = "/test",
            .method = HTTP_GET,
            .handler = test_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &test_uri);
        ESP_LOGI(TAG, "Test handler registered at /test");
        
        // Test POST handler
        httpd_uri_t test_post_uri = {
            .uri = "/testpost",
            .method = HTTP_POST,
            .handler = test_post_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &test_post_uri);
        ESP_LOGI(TAG, "Test POST handler registered at /testpost");
        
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
        
        httpd_uri_t restart_post_uri = {
            .uri = "/restart",
            .method = HTTP_POST,
            .handler = restart_post_handler,
            .user_ctx = NULL
        };
        esp_err_t restart_reg_result = httpd_register_uri_handler(server, &restart_post_uri);
        if (restart_reg_result == ESP_OK) {
            ESP_LOGI(TAG, "POST /restart handler registered successfully");
        } else {
            ESP_LOGE(TAG, "Failed to register POST /restart handler: %s", esp_err_to_name(restart_reg_result));
        }
        
        // Also register a GET handler for /restart for testing
        httpd_uri_t restart_get_uri = {
            .uri = "/restart",
            .method = HTTP_GET,
            .handler = restart_get_handler,
            .user_ctx = NULL
        };
        esp_err_t restart_get_reg_result = httpd_register_uri_handler(server, &restart_get_uri);
        if (restart_get_reg_result == ESP_OK) {
            ESP_LOGI(TAG, "GET /restart handler registered successfully");
        } else {
            ESP_LOGE(TAG, "Failed to register GET /restart handler: %s", esp_err_to_name(restart_get_reg_result));
        }
        
        httpd_uri_t sysinfo_uri = {
            .uri = "/systeminformation.html",
            .method = HTTP_GET,
            .handler = systeminformation_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &sysinfo_uri);
        
        // Specific captive portal detection handlers
        httpd_uri_t hotspot_detect_uri = {
            .uri = "/hotspot-detect.html",
            .method = HTTP_GET,
            .handler = captive_portal_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &hotspot_detect_uri);
        
        httpd_uri_t generate_204_uri = {
            .uri = "/generate_204",
            .method = HTTP_GET,
            .handler = captive_portal_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &generate_204_uri);
        
        // connecttest.txt handler removed to save handler slot
        
        // Wildcard handler for any other requests
        httpd_uri_t captive_uri = {
            .uri = "/*",
            .method = HTTP_GET,
            .handler = captive_portal_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &captive_uri);
        
        ESP_LOGI(TAG, "All URI handlers registered successfully!");
        ESP_LOGI(TAG, "Key endpoints: /test, /restart (GET & POST), restart.html");
        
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

static esp_err_t restart_get_handler(httpd_req_t *req) {
    ESP_LOGI(TAG, "=== RESTART GET HANDLER CALLED ===");
    const char* response_html = 
        "<html><body>"
        "<h2>Restart GET Handler Test</h2>"
        "<p>This confirms GET requests work.</p>"
        "<p>POST requests should trigger the actual restart.</p>"
        "<a href='/restart.html'>Back to Restart Page</a>"
        "</body></html>";
    
    httpd_resp_set_type(req, "text/html");
    httpd_resp_send(req, response_html, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

static esp_err_t restart_post_handler(httpd_req_t *req)
{
    ESP_LOGI(TAG, "=== RESTART POST HANDLER CALLED! ===");
    ESP_LOGI(TAG, "System restart requested from %s", req->uri);
    ESP_LOGI(TAG, "Request method: %s", http_method_str(req->method));
    ESP_LOGI(TAG, "Content length: %d", req->content_len);
    
    // Read and discard any request body if present
    if (req->content_len > 0) {
        char buffer[256];
        int remaining = req->content_len;
        while (remaining > 0) {
            int recv_len = httpd_req_recv(req, buffer, (remaining < sizeof(buffer)) ? remaining : sizeof(buffer));
            if (recv_len <= 0) {
                break;
            }
            remaining -= recv_len;
        }
        ESP_LOGD(TAG, "Discarded %d bytes of request body", req->content_len);
    }
    
    // Send simple response to client before restarting
    const char* response_html = 
        "<!DOCTYPE html>"
        "<html><head><title>Restarting...</title>"
        "<meta http-equiv=\"refresh\" content=\"15;url=/\">"
        "<style>"
        "body { font-family: Arial, sans-serif; text-align: center; padding: 50px; background: linear-gradient(135deg, #667eea 0%, #764ba2 100%); color: white; }"
        ".container { max-width: 600px; margin: 0 auto; }"
        ".spinner { border: 4px solid #f3f3f3; border-top: 4px solid #3498db; border-radius: 50%; width: 40px; height: 40px; animation: spin 2s linear infinite; margin: 20px auto; }"
        "@keyframes spin { 0% { transform: rotate(0deg); } 100% { transform: rotate(360deg); } }"
        "</style></head><body>"
        "<div class=\"container\">"
        "<h1>System Restarting...</h1>"
        "<div class=\"spinner\"></div>"
        "<p>The ESP32 is restarting. Please wait...</p>"
        "<p><strong>Remember:</strong> Press the boot button to re-enable the captive portal after restart.</p>"
        "<p>You will be redirected to the main page in 15 seconds.</p>"
        "</div></body></html>";
    
    // Set proper headers
    httpd_resp_set_type(req, "text/html");
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache, no-store, must-revalidate");
    httpd_resp_set_hdr(req, "Pragma", "no-cache");
    httpd_resp_set_hdr(req, "Expires", "0");
    
    esp_err_t send_result = httpd_resp_send(req, response_html, strlen(response_html));
    if (send_result != ESP_OK) {
        ESP_LOGE(TAG, "Failed to send restart response: %s", esp_err_to_name(send_result));
    }
    
    // Delay to ensure response is sent
    vTaskDelay(pdMS_TO_TICKS(1000));
    
    // Restart the system
    ESP_LOGI(TAG, "Performing system restart...");
    esp_restart();
    
    return ESP_OK;
}

static esp_err_t test_handler(httpd_req_t *req)
{
    ESP_LOGI(TAG, "TEST HANDLER CALLED! Method: %s, URI: %s", http_method_str(req->method), req->uri);
    
    const char* response = "TEST HANDLER WORKS!";
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_send(req, response, strlen(response));
    
    return ESP_OK;
}

static esp_err_t test_post_handler(httpd_req_t *req)
{
    ESP_LOGI(TAG, "=== TEST POST HANDLER CALLED! ===");
    ESP_LOGI(TAG, "Method: %s, URI: %s", http_method_str(req->method), req->uri);
    ESP_LOGI(TAG, "Content length: %d", req->content_len);
    
    // Read any POST data
    if (req->content_len > 0) {
        char content[256] = {0};
        int remaining = req->content_len;
        int received = 0;
        while (remaining > 0 && received < sizeof(content) - 1) {
            int ret = httpd_req_recv(req, content + received, remaining);
            if (ret <= 0) {
                ESP_LOGE(TAG, "Failed to receive POST data");
                break;
            }
            received += ret;
            remaining -= ret;
        }
        ESP_LOGI(TAG, "POST data received: %s", content);
    }
    
    const char* response = "POST test successful!";
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_send(req, response, strlen(response));
    return ESP_OK;
}

static esp_err_t systeminformation_handler(httpd_req_t *req)
{
    return serve_file(req, "systeminformation.html");
}

static esp_err_t captive_portal_handler(httpd_req_t *req)
{
    ESP_LOGI(TAG, "Captive portal request: %s", req->uri);
    
    // Handle root requests
    if (strcmp(req->uri, "/") == 0) {
        return serve_file(req, "index.html");
    }
    
    // Common captive portal detection URLs - respond with success/redirect
    if (strstr(req->uri, "generate_204") ||
        strstr(req->uri, "connecttest") ||
        strstr(req->uri, "hotspot-detect") ||
        strstr(req->uri, "success.txt") ||
        strstr(req->uri, "ncsi.txt") ||
        strstr(req->uri, "connectivity-check") ||
        strstr(req->uri, "gstatic.com") ||
        strstr(req->uri, "captive.apple.com") ||
        strstr(req->uri, "msftconnecttest.com") ||
        strstr(req->uri, "detectportal")) {
        
        // Some devices expect a 204 response for connectivity check
        if (strstr(req->uri, "generate_204") || strstr(req->uri, "ncsi.txt")) {
            httpd_resp_set_status(req, "204 No Content");
            httpd_resp_send(req, NULL, 0);
            return ESP_OK;
        }
        
        // Others expect a redirect to captive portal
        httpd_resp_set_status(req, "302 Found");
        httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
        httpd_resp_send(req, NULL, 0);
        return ESP_OK;
    }
    
    // For any other unknown requests, redirect to index page
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
    httpd_resp_send(req, NULL, 0);
    return ESP_OK;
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

// =============================
// DNS Server Implementation
// =============================

static void dns_server_task(void *pvParameters)
{
    char rx_buffer[DNS_MAX_LEN];
    char addr_str[128];
    int addr_family = AF_INET;
    int ip_protocol = IPPROTO_UDP;
    
    struct sockaddr_in dest_addr;
    dest_addr.sin_addr.s_addr = htonl(INADDR_ANY);
    dest_addr.sin_family = AF_INET;
    dest_addr.sin_port = htons(DNS_PORT);
    
    int sock = socket(addr_family, SOCK_DGRAM, ip_protocol);
    if (sock < 0) {
        ESP_LOGE(TAG, "Unable to create socket: errno %d", errno);
        vTaskDelete(NULL);
        return;
    }
    ESP_LOGI(TAG, "Socket created");
    
    int err = bind(sock, (struct sockaddr *)&dest_addr, sizeof(dest_addr));
    if (err < 0) {
        ESP_LOGE(TAG, "Socket unable to bind: errno %d", errno);
        close(sock);
        vTaskDelete(NULL);
        return;
    }
    ESP_LOGI(TAG, "DNS server socket bound, port %d", DNS_PORT);
    
    while (1) {
        struct sockaddr_storage source_addr;
        socklen_t socklen = sizeof(source_addr);
        int len = recvfrom(sock, rx_buffer, sizeof(rx_buffer) - 1, 0, 
                          (struct sockaddr *)&source_addr, &socklen);
        
        if (len < 0) {
            ESP_LOGE(TAG, "recvfrom failed: errno %d", errno);
            break;
        }
        // Data received
        else {
            // Get the sender's ip address as string
            if (source_addr.ss_family == PF_INET) {
                inet_ntoa_r(((struct sockaddr_in *)&source_addr)->sin_addr, addr_str, sizeof(addr_str) - 1);
            }
            
            ESP_LOGD(TAG, "Received DNS query from %s", addr_str);
            
            // Simple DNS response - redirect all queries to our IP
            if (len >= 12) { // Minimum DNS header size
                // Create DNS response
                uint8_t response[DNS_MAX_LEN];
                memcpy(response, rx_buffer, len); // Copy query
                
                // Set response flags
                response[2] = 0x81; // Response, no error
                response[3] = 0x80; // Recursive available
                
                // Answer count = 1
                response[6] = 0x00;
                response[7] = 0x01;
                
                // Add answer (A record pointing to our IP: 192.168.4.1)
                int pos = len;
                response[pos++] = 0xC0; // Pointer to domain name
                response[pos++] = 0x0C;
                response[pos++] = 0x00; // Type A
                response[pos++] = 0x01;
                response[pos++] = 0x00; // Class IN
                response[pos++] = 0x01;
                response[pos++] = 0x00; // TTL
                response[pos++] = 0x00;
                response[pos++] = 0x00;
                response[pos++] = 0x3C;
                response[pos++] = 0x00; // Data length
                response[pos++] = 0x04;
                response[pos++] = 192;  // IP: 192.168.4.1
                response[pos++] = 168;
                response[pos++] = 4;
                response[pos++] = 1;
                
                // Send response
                int err = sendto(sock, response, pos, 0, 
                               (struct sockaddr *)&source_addr, sizeof(source_addr));
                if (err < 0) {
                    ESP_LOGE(TAG, "Error occurred during sending DNS response: errno %d", errno);
                }
            }
        }
    }
    
    if (sock != -1) {
        ESP_LOGE(TAG, "Shutting down DNS server socket");
        shutdown(sock, 0);
        close(sock);
    }
    vTaskDelete(NULL);
}

static esp_err_t start_dns_server(void)
{
    ESP_LOGI(TAG, "Starting DNS server...");
    
    xTaskCreate(dns_server_task, "dns_server", 4096, NULL, 5, &dns_task_handle);
    
    if (dns_task_handle == NULL) {
        ESP_LOGE(TAG, "Failed to create DNS server task");
        return ESP_FAIL;
    }
    
    ESP_LOGI(TAG, "DNS server started successfully");
    return ESP_OK;
}