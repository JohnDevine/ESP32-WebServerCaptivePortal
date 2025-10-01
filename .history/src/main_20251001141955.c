/**
 * @file main.c
 * @brief Main application entry point
 * @version 0.2
 * @date 2025-09-17
 * @author john.h.devine@gmail.com
 */

#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "driver/gpio.h"
#include "esp_spiffs.h"
#include "esp_vfs.h"
#include "version.h"
#include "SystemMetrics.h"
#include "web/captive_portal.h"

// =============================
// Configuration
// =============================
#define BOOT_BUTTON_GPIO GPIO_NUM_0
#define SPIFFS_PARTITION_LABEL "spiffs"
#define SPIFFS_BASE_PATH "/data"
#define SPIFFS_MAX_FILES 5

// =============================
// Function Prototypes
// =============================
static void test_system_metrics(void);
static void display_startup_info(void);
static esp_err_t init_gpio_boot_button(void);
static esp_err_t init_spiffs(void);

// =============================
// Main Application
// =============================

void app_main() {
    // Start your application here
    printf("Gidday Mate\n");
    
    // Display startup information
    display_startup_info();
    
    // Initialize system metrics library
    ESP_LOGI("app_main", "Initializing System Metrics Library...");
    if (!system_metrics_init()) {
        ESP_LOGE("app_main", "Failed to initialize System Metrics Library");
        return;
    }

    
    // Test all system metrics
    // test_system_metrics();
    
    // ESP_LOGI("app_main", "System metrics test completed");

    // initialise the gpio boot button
    esp_err_t gpio_ret = init_gpio_boot_button();
    if (gpio_ret != ESP_OK) {
        ESP_LOGE("app_main", "Failed to initialize GPIO boot button: %s", esp_err_to_name(gpio_ret));
        return;
    }

    // wait for up to 10 seconds for the user to press the boot button
    ESP_LOGI("app_main", "Waiting up to 10 seconds for boot button press...");
    bool button_pressed = false;
    for (int i = 0; i < 100; i++) {
        int level = gpio_get_level(BOOT_BUTTON_GPIO);
        if (level == 0) { // Button pressed (active low)
            button_pressed = true;
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    if (button_pressed) {
        ESP_LOGI("app_main", "Boot button pressed!");
        // Initialise the SPIFFS filesystem
        ESP_LOGI("app_main", "Initializing SPIFFS filesystem...");
        esp_err_t spiffs_ret = init_spiffs();
        if (spiffs_ret != ESP_OK) {
            ESP_LOGE("app_main", "Failed to initialize SPIFFS: %s", esp_err_to_name(spiffs_ret));
            return;
        }
        // Initialize the wifi ap with captive portal
        esp_err_t ap_ret = setup_wifi_ap_captive_portal();
        if (ap_ret != ESP_OK) {
            ESP_LOGE("app_main", "Failed to setup WiFi AP with captive portal: %s", esp_err_to_name(ap_ret));
            return;
        }

        // Keep the captive portal running
        ESP_LOGI("app_main", "Captive portal is running. Connect to WiFi: ESP32-CaptivePortal (Open Network)");
        ESP_LOGI("app_main", "Captive portal should automatically appear when you connect!");
        
        // Keep the task alive to maintain the captive portal
        while (1) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    } else {
        ESP_LOGI("app_main", "No boot button press detected.");
    }
}

// =============================
// Helper Functions
// =============================

static void display_startup_info(void)
{
    ESP_LOGI("app_init", "=== ESP32 Weather Station - System Information ===");
    ESP_LOGI("app_init", "Project name:     %s", PROJECT_NAME);
    ESP_LOGI("app_init", "App version:      %s", PROJECT_VERSION);
    ESP_LOGI("app_init", "Compile time:     %s %s", PROJECT_BUILD_DATE, PROJECT_BUILD_TIME);
    ESP_LOGI("app_init", "===================================================");
}

static void test_system_metrics(void)
{
    ESP_LOGI("metrics_test", "=== System Metrics Test ===");
    
    // Test each metric individually
    for (int i = 0; i < METRIC_COUNT; i++) {
        system_metric_t metric = (system_metric_t)i;
        const char* description = get_metric_description(metric);
        const char* value = get_system_metric(metric);
        metric_error_t error = get_metric_error();
        
        if (error == METRIC_OK) {
            ESP_LOGI("metrics_test", "%-30s: %s", description, value);
        } else {
            ESP_LOGW("metrics_test", "%-30s: %s (Error: %d)", description, value, error);
        }
        
        // Small delay to prevent overwhelming the log output
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    
    ESP_LOGI("metrics_test", "=== End System Metrics Test ===");
}

static esp_err_t init_gpio_boot_button(void)
{
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << BOOT_BUTTON_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    
    esp_err_t ret = gpio_config(&io_conf);
    if (ret == ESP_OK) {
        ESP_LOGI("gpio_init", "Boot button GPIO %d initialized successfully", BOOT_BUTTON_GPIO);
    } else {
        ESP_LOGE("gpio_init", "Failed to initialize boot button GPIO %d: %s", BOOT_BUTTON_GPIO, esp_err_to_name(ret));
    }
    
    return ret;
}

static esp_err_t init_spiffs(void)
{
    ESP_LOGI("spiffs_init", "Initializing SPIFFS...");
    
    esp_vfs_spiffs_conf_t conf = {
        .base_path = SPIFFS_BASE_PATH,
        .partition_label = SPIFFS_PARTITION_LABEL,
        .max_files = SPIFFS_MAX_FILES,
        .format_if_mount_failed = true
    };
    
    esp_err_t ret = esp_vfs_spiffs_register(&conf);
    
    if (ret != ESP_OK) {
        if (ret == ESP_FAIL) {
            ESP_LOGE("spiffs_init", "Failed to mount or format filesystem");
        } else if (ret == ESP_ERR_NOT_FOUND) {
            ESP_LOGE("spiffs_init", "Failed to find SPIFFS partition");
        } else {
            ESP_LOGE("spiffs_init", "Failed to initialize SPIFFS (%s)", esp_err_to_name(ret));
        }
        return ret;
    }
    
    size_t total = 0, used = 0;
    ret = esp_spiffs_info(SPIFFS_PARTITION_LABEL, &total, &used);
    if (ret != ESP_OK) {
        ESP_LOGE("spiffs_init", "Failed to get SPIFFS partition information (%s)", esp_err_to_name(ret));
    } else {
        ESP_LOGI("spiffs_init", "Partition size: total: %d, used: %d", total, used);
    }
    
    ESP_LOGI("spiffs_init", "SPIFFS mounted successfully at %s", SPIFFS_BASE_PATH);
    return ESP_OK;
}
