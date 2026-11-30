#include "fota_storage.h"
#include "fota_config.h"
#include "fota_crc32.h"
#include "stm32f4xx.h"
#include <string.h>

#define META_STATE_OFFSET       24U
#define META_STATE_READY        0xFFFFFFFEU
#define META_STATE_TRIAL        0xFFFFFFFCU
#define META_STATE_CONFIRMED    0xFFFFFFF8U
#define META_STATE_ROLLED_BACK  0xFFFFFFF0U
#define FLASH_ERROR_MASK        (FLASH_SR_RDERR | FLASH_SR_WRPERR | FLASH_SR_PGAERR | FLASH_SR_PGPERR | FLASH_SR_PGSERR)
#define FOTA_BACKUP_BYTES       FOTA_FLASH_SECTOR_SIZE

static void watchdog_refresh_raw(void)
{
    RCC->APB1ENR |= RCC_APB1ENR_WWDGEN;
    if ((WWDG->CR & WWDG_CR_WDGA) &&
        ((WWDG->CR & 0x7FU) <= (WWDG->CFR & WWDG_CFR_W)))
        WWDG->CR = WWDG_CR_WDGA | 0x7FU;
}

static int flash_wait(uint32_t timeout)
{
    while (FLASH->SR & FLASH_SR_BSY) {
        if ((timeout & 0x3FFFU) == 0U) watchdog_refresh_raw();
        if (timeout-- == 0U) return -1;
    }
    if (FLASH->SR & FLASH_ERROR_MASK) { FLASH->SR = FLASH_ERROR_MASK | FLASH_SR_EOP; return -2; }
    if (FLASH->SR & FLASH_SR_EOP) FLASH->SR = FLASH_SR_EOP;
    return 0;
}

static int flash_unlock_local(void)
{
    if (FLASH->CR & FLASH_CR_LOCK) {
        FLASH->KEYR = 0x45670123U;
        FLASH->KEYR = 0xCDEF89ABU;
    }
    return (FLASH->CR & FLASH_CR_LOCK) ? -1 : 0;
}

static void flash_lock_local(void) { FLASH->CR |= FLASH_CR_LOCK; }

static int sector_erase_local(uint32_t sector)
{
    int rc;
    if (sector != 2U && sector != 3U && sector != 4U) return -1;
    if (flash_wait(0x00FFFFFFU) != 0 || flash_unlock_local() != 0) return -2;
    FLASH->CR &= ~(FLASH_CR_PSIZE | FLASH_CR_SNB | FLASH_CR_SER | FLASH_CR_PG);
    FLASH->CR |= (2U << FLASH_CR_PSIZE_Pos); /* 32-bit programming parallelism, VDD 2.7..3.6 V */
    FLASH->CR |= FLASH_CR_SER | (sector << FLASH_CR_SNB_Pos);
    FLASH->CR |= FLASH_CR_STRT;
    rc = flash_wait(0x00FFFFFFU);
    FLASH->CR &= ~(FLASH_CR_SER | FLASH_CR_SNB);
    flash_lock_local();
    return rc;
}

static int program_word_local(uint32_t address, uint32_t value)
{
    int rc;
    if ((address & 3U) != 0U) return -1;
    if (flash_wait(0x00FFFFFFU) != 0 || flash_unlock_local() != 0) return -2;
    FLASH->CR &= ~(FLASH_CR_PSIZE | FLASH_CR_SER | FLASH_CR_SNB);
    FLASH->CR |= (2U << FLASH_CR_PSIZE_Pos) | FLASH_CR_PG;
    *(__IO uint32_t *)address = value;
    rc = flash_wait(0x00FFFFFFU);
    FLASH->CR &= ~FLASH_CR_PG;
    flash_lock_local();
    return rc;
}

static void flash_cache_refresh(void)
{
    if (FLASH->ACR & FLASH_ACR_ICEN) {
        FLASH->ACR &= ~FLASH_ACR_ICEN; FLASH->ACR |= FLASH_ACR_ICRST;
        FLASH->ACR &= ~FLASH_ACR_ICRST; FLASH->ACR |= FLASH_ACR_ICEN;
    }
    if (FLASH->ACR & FLASH_ACR_DCEN) {
        FLASH->ACR &= ~FLASH_ACR_DCEN; FLASH->ACR |= FLASH_ACR_DCRST;
        FLASH->ACR &= ~FLASH_ACR_DCRST; FLASH->ACR |= FLASH_ACR_DCEN;
    }
    __DSB(); __ISB();
}

static uint32_t metadata_state_raw(void)
{
    return *(__IO uint32_t *)(FOTA_META_START + META_STATE_OFFSET);
}

static int metadata_valid(void)
{
    const volatile uint32_t *m = (const volatile uint32_t *)FOTA_META_START;
    uint32_t fields[5]; uint32_t crc;
    if (m[0] != FOTA_META_MAGIC || m[1] != FOTA_META_FORMAT) return 0;
    if (m[2] == 0U || m[2] > FOTA_APP_MAX_SIZE) return 0;
    fields[0] = m[0]; fields[1] = m[1]; fields[2] = m[2]; fields[3] = m[3]; fields[4] = m[4];
    crc = fota_crc32((const uint8_t *)fields, sizeof(fields));
    return crc == m[5];
}

static int copy_flash_words(uint32_t source, uint32_t destination, uint32_t bytes)
{
    uint32_t offset;
    for (offset = 0U; offset < bytes; offset += 4U) {
        if ((offset & 0xFFU) == 0U) watchdog_refresh_raw();
        uint32_t word = *(__IO uint32_t *)(source + offset);
        if (program_word_local(destination + offset, word) != 0) return -1;
    }
    flash_cache_refresh();
    return 0;
}

static int restore_backup(void)
{
    const volatile uint32_t *m = (const volatile uint32_t *)FOTA_META_START;
    uint32_t expected_backup_crc = m[4];
    uint32_t actual_backup_crc = fota_crc32_memory(FOTA_BACKUP_START, FOTA_BACKUP_BYTES);
    if (actual_backup_crc != expected_backup_crc) return -1;
    if (sector_erase_local(2U) != 0) return -2;
    if (copy_flash_words(FOTA_BACKUP_START, FOTA_APP_START, FOTA_BACKUP_BYTES) != 0) return -3;
    if (fota_crc32_memory(FOTA_APP_START, FOTA_BACKUP_BYTES) != expected_backup_crc) return -4;
    if (program_word_local(FOTA_META_START + META_STATE_OFFSET, META_STATE_ROLLED_BACK) != 0) return -5;
    flash_cache_refresh();
    return 0;
}

static int vector_is_valid_ram(const uint8_t *image, uint32_t size)
{
    uint32_t sp, reset;
    if (!image || size < 8U) return 0;
    memcpy(&sp, image, 4U); memcpy(&reset, image + 4U, 4U);
    if (!(((sp >= 0x20000000U) && (sp <= 0x20030000U)) ||
          ((sp >= 0x10000000U) && (sp <= 0x10010000U))) || ((sp & 7U) != 0U)) return 0;
    if ((reset & 1U) == 0U) return 0;
    if ((reset & ~1U) < FOTA_APP_START || (reset & ~1U) >= (FOTA_APP_START + size)) return 0;
    return 1;
}

static int vector_is_valid_flash(uint32_t image_size)
{
    uint32_t sp = *(__IO uint32_t *)FOTA_APP_START;
    uint32_t reset = *(__IO uint32_t *)(FOTA_APP_START + 4U);
    int sp_ok = (((sp >= 0x20000000U) && (sp <= 0x20030000U)) ||
                 ((sp >= 0x10000000U) && (sp <= 0x10010000U))) && ((sp & 7U) == 0U);
    int reset_ok = ((reset & 1U) != 0U) && ((reset & ~1U) >= FOTA_APP_START) &&
                   ((reset & ~1U) < (FOTA_APP_START + image_size));
    return sp_ok && reset_ok;
}

int fota_storage_update(const uint8_t *image, uint32_t image_size, uint32_t image_crc)
{
    uint32_t backup_crc, i, word, bytes_to_program;
    uint32_t meta[6];
    if (!image || image_size < 8U || image_size > FOTA_APP_MAX_SIZE) return -1;
    if (fota_crc32(image, image_size) != image_crc || !vector_is_valid_ram(image, image_size)) return -2;

    /* 1) Preserve the complete old application sector before touching Sector 2. */
    if (sector_erase_local(3U) != 0) return -3;
    if (copy_flash_words(FOTA_APP_START, FOTA_BACKUP_START, FOTA_BACKUP_BYTES) != 0) return -4;
    backup_crc = fota_crc32_memory(FOTA_BACKUP_START, FOTA_BACKUP_BYTES);
    if (backup_crc != fota_crc32_memory(FOTA_APP_START, FOTA_BACKUP_BYTES)) return -5;

    /* 2) Commit metadata only after the backup has been fully verified. */
    if (sector_erase_local(4U) != 0) return -6;
    meta[0] = FOTA_META_MAGIC; meta[1] = FOTA_META_FORMAT;
    meta[2] = image_size; meta[3] = image_crc; meta[4] = backup_crc;
    meta[5] = fota_crc32((const uint8_t *)meta, 5U * sizeof(uint32_t));
    for (i = 0U; i < 6U; ++i)
        if (program_word_local(FOTA_META_START + (i * 4U), meta[i]) != 0) return -7;
    if (program_word_local(FOTA_META_START + META_STATE_OFFSET, META_STATE_READY) != 0) return -8;

    /* 3) Only now may the active application sector be erased and replaced. */
    if (sector_erase_local(2U) != 0) return -9;
    bytes_to_program = (image_size + 3U) & ~3U;
    for (i = 0U; i < bytes_to_program; i += 4U) {
        if ((i & 0xFFU) == 0U) watchdog_refresh_raw();
        word = 0xFFFFFFFFU;
        if (i < image_size) {
            uint32_t j;
            for (j = 0U; j < 4U && (i + j) < image_size; ++j)
                word = (word & ~(0xFFU << (8U * j))) | ((uint32_t)image[i + j] << (8U * j));
        }
        if (program_word_local(FOTA_APP_START + i, word) != 0) return -10;
    }
    flash_cache_refresh();
    if (fota_crc32_memory(FOTA_APP_START, image_size) != image_crc) return -11;
    if (!vector_is_valid_flash(image_size)) return -12;

    /* 4) Trial is durable before the bootloader starts the new application. */
    if (program_word_local(FOTA_META_START + META_STATE_OFFSET, META_STATE_TRIAL) != 0) return -13;
    flash_cache_refresh();
    if (!fota_storage_application_valid()) return -14;
    return 0;
}

int fota_storage_recover_if_needed(void)
{
    uint32_t state = metadata_state_raw();
    if (state == 0xFFFFFFFFU) return 0;
    if (!metadata_valid()) return -1;
    if (state == META_STATE_CONFIRMED || state == META_STATE_ROLLED_BACK) return 0;
    /* Any other programmed state is an interrupted transition: restore the backup. */
    return restore_backup();
}

fota_meta_state_t fota_storage_get_state(void)
{
    uint32_t s = metadata_state_raw();
    if (s == 0xFFFFFFFFU) return FOTA_META_EMPTY;
    if (!metadata_valid()) return FOTA_META_INVALID;
    if (s == META_STATE_READY) return FOTA_META_READY;
    if (s == META_STATE_TRIAL) return FOTA_META_TRIAL;
    if (s == META_STATE_CONFIRMED) return FOTA_META_CONFIRMED;
    if (s == META_STATE_ROLLED_BACK) return FOTA_META_ROLLED_BACK;
    return FOTA_META_INVALID;
}

int fota_storage_application_confirmed(void) { return fota_storage_get_state() == FOTA_META_CONFIRMED; }
int fota_storage_was_rolled_back(void) { return fota_storage_get_state() == FOTA_META_ROLLED_BACK; }

int fota_storage_application_valid(void)
{
    uint32_t sp = *(__IO uint32_t *)FOTA_APP_START;
    uint32_t reset = *(__IO uint32_t *)(FOTA_APP_START + 4U);
    uint32_t state = metadata_state_raw();
    int sp_ok = (((sp >= 0x20000000U) && (sp <= 0x20030000U)) ||
                 ((sp >= 0x10000000U) && (sp <= 0x10010000U))) && ((sp & 7U) == 0U);
    int reset_ok = ((reset & 1U) != 0U) && ((reset & ~1U) >= FOTA_APP_START) &&
                   ((reset & ~1U) < (FOTA_APP_START + FOTA_APP_MAX_SIZE));
    if (!sp_ok || !reset_ok) return 0;
    if (state == 0xFFFFFFFFU) return 1; /* Legacy/first-install application: vector check only. */
    if (!metadata_valid()) return 0;
    if (state == META_STATE_CONFIRMED || state == META_STATE_TRIAL) {
        uint32_t image_size = ((volatile uint32_t *)FOTA_META_START)[2];
        if ((reset & ~1U) >= (FOTA_APP_START + image_size)) return 0;
        return fota_crc32_memory(FOTA_APP_START, image_size) ==
               ((volatile uint32_t *)FOTA_META_START)[3];
    }
    if (state == META_STATE_ROLLED_BACK)
        return fota_crc32_memory(FOTA_APP_START, FOTA_BACKUP_BYTES) ==
               ((volatile uint32_t *)FOTA_META_START)[4];
    return 0; /* READY/unknown must be recovered, never executed. */
}

void fota_storage_refresh_watchdog(void)
{
    watchdog_refresh_raw();
}

void fota_storage_start_trial_watchdog(void)
{
    /* Software-started WWDG resets with the MCU. That lets a restored old app
     * run without depending on watchdog support in the previous firmware. */
    RCC->APB1ENR |= RCC_APB1ENR_WWDGEN;
    if (WWDG->CR & WWDG_CR_WDGA) {
        watchdog_refresh_raw();
        return;
    }
    WWDG->CFR = (3U << WWDG_CFR_WDGTB_Pos) | 0x7EU; /* /8 prescaler; allow refresh after first decrement */
    WWDG->CR = WWDG_CR_WDGA | 0x7FU; /* start at maximum counter */
}
