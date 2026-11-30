#include "fota_processor.h"
#include "fota_crc32.h"
#include "timebase.h"
#include <stdint.h>
#include <string.h>

volatile int g_fota_status = 0;
volatile uint32_t g_fota_download_size = 0U;
volatile uint32_t g_fota_download_crc = 0U;
static uint8_t firmware_buffer[FOTA_APP_MAX_SIZE];
static uint8_t manifest_buffer[128U];

typedef void (*app_entry_t)(void);

static int parse_line_end(const char **cursor)
{
    if (**cursor == '\r') ++(*cursor);
    if (**cursor != '\n') return -1;
    ++(*cursor);
    return 0;
}

static int parse_manifest(const uint8_t *data, uint32_t length,
                          uint32_t *image_size, uint32_t *image_crc)
{
    char text[129];
    const char *p;
    uint32_t size = 0U, crc = 0U;
    uint8_t digits = 0U, i;
    if (!data || !image_size || !image_crc || length == 0U || length >= sizeof(text)) return -1;
    memcpy(text, data, length); text[length] = '\0';
    p = text;
    if (strncmp(p, "FOTA-MANIFEST-1", 15U) != 0) return -2;
    p += 15U;
    if (parse_line_end(&p) != 0 || strncmp(p, "size=", 5U) != 0) return -3;
    p += 5U;
    while (*p >= '0' && *p <= '9') {
        if (digits >= 6U) return -4;
        size = (size * 10U) + (uint32_t)(*p - '0'); ++p; ++digits;
    }
    if (!digits || parse_line_end(&p) != 0 || strncmp(p, "crc32=", 6U) != 0) return -5;
    p += 6U;
    for (i = 0U; i < 8U; ++i) {
        uint8_t c = (uint8_t)*p++; uint8_t value;
        if (c >= '0' && c <= '9') value = (uint8_t)(c - '0');
        else if (c >= 'A' && c <= 'F') value = (uint8_t)(c - 'A' + 10U);
        else if (c >= 'a' && c <= 'f') value = (uint8_t)(c - 'a' + 10U);
        else return -6;
        crc = (crc << 4U) | value;
    }
    if (*p == '\r') ++p;
    if (*p == '\n') ++p;
    if (*p != '\0' || size < 8U || size > FOTA_APP_MAX_SIZE) return -7;
    *image_size = size; *image_crc = crc;
    return 0;
}

int application_is_valid(uint32_t address)
{
    uint32_t sp = *(__IO uint32_t *)address;
    uint32_t reset = *(__IO uint32_t *)(address + 4U);
    int sp_ok = (((sp >= 0x20000000U && sp <= 0x20030000U) ||
                  (sp >= 0x10000000U && sp <= 0x10010000U)) && ((sp & 7U) == 0U));
    int reset_ok = ((reset & 1U) != 0U) && ((reset & ~1U) >= address) &&
                   ((reset & ~1U) < (address + FOTA_APP_MAX_SIZE));
    return sp_ok && reset_ok;
}

void jump_to_app(uint32_t address, int trial_watchdog)
{
    uint32_t app_sp, app_reset;
    app_entry_t entry;
    if (!application_is_valid(address)) return;

    app_sp = *(__IO uint32_t *)address;
    app_reset = *(__IO uint32_t *)(address + 4U);
    entry = (app_entry_t)app_reset;

    __disable_irq();
    SysTick->CTRL = 0U; SysTick->LOAD = 0U; SysTick->VAL = 0U;
    NVIC->ICER[0] = 0xFFFFFFFFU; NVIC->ICER[1] = 0xFFFFFFFFU; NVIC->ICER[2] = 0xFFFFFFFFU;
    NVIC->ICPR[0] = 0xFFFFFFFFU; NVIC->ICPR[1] = 0xFFFFFFFFU; NVIC->ICPR[2] = 0xFFFFFFFFU;
    USART1->CR1 &= ~(USART_CR1_RXNEIE | USART_CR1_TXEIE);
    USART6->CR1 &= ~(USART_CR1_RXNEIE | USART_CR1_TXEIE);
    SCB->VTOR = address;
    __DSB(); __ISB();
    if (trial_watchdog) fota_storage_start_trial_watchdog();
    __set_MSP(app_sp);
    __set_CONTROL(0U);
    __ISB();
    __enable_irq();
    entry();
    while (1) { }
}

void firmware_update(void)
{
    int rc; uint32_t actual_crc, downloaded_size = 0U;
    uint32_t manifest_size = 0U, manifest_crc = 0U;
    g_fota_status = -1; g_fota_download_size = 0U; g_fota_download_crc = 0U;

    rc = esp32_client_connect_wifi(FOTA_WIFI_SSID, FOTA_WIFI_PASSWORD);
    if (rc != 0) { g_fota_status = -100 + rc; return; }

    /* Fetch the small CRC manifest first; it uses the same dynamic 302 redirect path. */
    rc = esp32_client_download_asset(FOTA_MANIFEST_PATH, manifest_buffer,
                                     sizeof(manifest_buffer), &downloaded_size);
    if (rc != 0) { g_fota_status = -150 + rc; return; }
    rc = parse_manifest(manifest_buffer, downloaded_size, &manifest_size, &manifest_crc);
    if (rc != 0) { g_fota_status = -170 + rc; return; }
    if (FOTA_EXPECTED_CRC32 != 0U && manifest_crc != FOTA_EXPECTED_CRC32) {
        g_fota_status = -180; return;
    }

    downloaded_size = 0U;
    rc = esp32_client_download_asset(FOTA_GITHUB_PATH, firmware_buffer,
                                     sizeof(firmware_buffer), &downloaded_size);
    if (rc != 0) { g_fota_status = -200 + rc; return; }
    g_fota_download_size = downloaded_size;
    if (downloaded_size != manifest_size) { g_fota_status = -250; return; }

    actual_crc = fota_crc32(firmware_buffer, downloaded_size);
    g_fota_download_crc = actual_crc;
    if (actual_crc != manifest_crc) { g_fota_status = -301; return; }
    if (FOTA_EXPECTED_CRC32 != 0U && actual_crc != FOTA_EXPECTED_CRC32) {
        g_fota_status = -302; return;
    }

    rc = fota_storage_update(firmware_buffer, downloaded_size, actual_crc);
    if (rc != 0) { g_fota_status = -400 + rc; return; }
    g_fota_status = 0;
}
