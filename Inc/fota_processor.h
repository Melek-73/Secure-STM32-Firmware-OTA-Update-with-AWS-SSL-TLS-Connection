#ifndef FOTA_PROCESSOR_H_
#define FOTA_PROCESSOR_H_
#include <stdint.h>
#include "esp32_client.h"
#include "fota_config.h"
#include "fota_storage.h"

extern volatile int g_fota_status;
extern volatile uint32_t g_fota_download_size;
extern volatile uint32_t g_fota_download_crc;
void firmware_update(void);
int application_is_valid(uint32_t address);
void jump_to_app(uint32_t address, int trial_watchdog);
#endif
