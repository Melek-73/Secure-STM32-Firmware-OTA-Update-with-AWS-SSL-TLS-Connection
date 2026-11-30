#ifndef FOTA_STORAGE_H_
#define FOTA_STORAGE_H_
#include <stdint.h>

typedef enum {
    FOTA_META_EMPTY = 0,
    FOTA_META_READY,
    FOTA_META_TRIAL,
    FOTA_META_CONFIRMED,
    FOTA_META_ROLLED_BACK,
    FOTA_META_INVALID
} fota_meta_state_t;

int fota_storage_update(const uint8_t *image, uint32_t image_size, uint32_t image_crc);
int fota_storage_recover_if_needed(void);
fota_meta_state_t fota_storage_get_state(void);
int fota_storage_application_confirmed(void);
int fota_storage_was_rolled_back(void);
int fota_storage_application_valid(void);
void fota_storage_refresh_watchdog(void);
void fota_storage_start_trial_watchdog(void);
#endif
