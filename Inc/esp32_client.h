#ifndef ESP32_CLIENT_H_
#define ESP32_CLIENT_H_
#include "esp32_lib.h"
#include <stdint.h>
int esp32_client_test(void);
int esp32_client_connect_wifi(const char *ssid, const char *password);
int esp32_client_connect_server(const char *hostname, uint16_t port);
int esp32_client_send_http(const char *request);
int esp32_client_download_asset(const char *github_path, uint8_t *destination, uint32_t capacity, uint32_t *downloaded_size);
#endif
