/**
 * @file captive_portal.h
 * @brief WiFi Access Point with Captive Portal Header
 * @version 1.0.0
 * @date 2025-10-01
 * @author john.h.devine@gmail.com
 * @copyright Copyright (c) 2025 John Devine
 */

#ifndef CAPTIVE_PORTAL_H
#define CAPTIVE_PORTAL_H

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Setup WiFi Access Point with Captive Portal
 * 
 * This function initializes the ESP32 as a WiFi Access Point and sets up
 * a captive portal that serves web pages from the SPIFFS filesystem.
 * 
 * Features:
 * - WiFi AP initialization with configurable parameters
 * - HTTP server to serve HTML files from /data SPIFFS mount
 * - DNS redirection for captive portal functionality
 * - Handles all common captive portal detection requests
 * - Serves the web interface created in the data directory
 * 
 * @return ESP_OK on success, appropriate ESP error code on failure
 * 
 * @note SPIFFS must be initialized before calling this function
 * @note NVS flash must be initialized for WiFi functionality
 * 
 * @version 1.0.0
 * @author john.h.devine@gmail.com
 */
esp_err_t setup_wifi_ap_captive_portal(void);

#ifdef __cplusplus
}
#endif

#endif // CAPTIVE_PORTAL_H