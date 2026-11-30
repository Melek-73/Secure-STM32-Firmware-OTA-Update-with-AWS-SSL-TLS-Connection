#include "stm32f4xx.h"
#include "fota_app_confirm.h"
#include <stdint.h>

#define FOTA_META_BASE       0x08010000U
#define FOTA_META_MAGIC      0x464F5441U
#define FOTA_META_FORMAT     0x00000001U
#define FOTA_META_STATE_ADDR (FOTA_META_BASE + 24U)
#define FOTA_META_TRIAL      0xFFFFFFFCU
#define FOTA_META_CONFIRMED  0xFFFFFFF8U
#define FLASH_KEY1_LOCAL     0x45670123U
#define FLASH_KEY2_LOCAL     0xCDEF89ABU
#define FLASH_PSIZE_WORD_LOCAL (2U << FLASH_CR_PSIZE_Pos)

void fota_app_watchdog_refresh(void);

static uint32_t crc32_local(const uint8_t *data, uint32_t length)
{
    uint32_t crc = 0xFFFFFFFFU, i; uint8_t bit;
    for (i = 0U; i < length; ++i) {
        if ((i & 0xFFU) == 0U) fota_app_watchdog_refresh();
        crc ^= data[i];
        for (bit = 0U; bit < 8U; ++bit)
            crc = (crc >> 1U) ^ ((crc & 1U) ? 0xEDB88320U : 0U);
    }
    return crc ^ 0xFFFFFFFFU;
}

static void fota_flash_cache_refresh(void)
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

void fota_app_watchdog_refresh(void)
{
    RCC->APB1ENR |= RCC_APB1ENR_WWDGEN;
    if ((WWDG->CR & WWDG_CR_WDGA) &&
        ((WWDG->CR & 0x7FU) <= (WWDG->CFR & WWDG_CFR_W)))
        WWDG->CR = WWDG_CR_WDGA | 0x7FU;
}

int fota_app_confirm(void)
{
    volatile uint32_t *m = (volatile uint32_t *)FOTA_META_BASE;
    uint32_t fields[5], timeout = 0x00100000U;
    volatile uint32_t *state = (volatile uint32_t *)FOTA_META_STATE_ADDR;
    if (m[0] != FOTA_META_MAGIC || m[1] != FOTA_META_FORMAT || *state != FOTA_META_TRIAL) return -1;
    fields[0] = m[0]; fields[1] = m[1]; fields[2] = m[2]; fields[3] = m[3]; fields[4] = m[4];
    if (m[2] == 0U || m[2] > 0x4000U) return -2;
    if (crc32_local((const uint8_t *)fields, sizeof(fields)) != m[5]) return -2;
    if (crc32_local((const uint8_t *)0x08008000U, m[2]) != m[3]) return -6;
    if (FLASH->CR & FLASH_CR_LOCK) {
        FLASH->KEYR = FLASH_KEY1_LOCAL; FLASH->KEYR = FLASH_KEY2_LOCAL;
        if (FLASH->CR & FLASH_CR_LOCK) return -3;
    }
    while ((FLASH->SR & FLASH_SR_BSY) && timeout--) {
        if ((timeout & 0x3FFFU) == 0U) fota_app_watchdog_refresh();
    }
    if (timeout == 0U) { FLASH->CR |= FLASH_CR_LOCK; return -4; }
    FLASH->CR &= ~(FLASH_CR_PSIZE | FLASH_CR_SER | FLASH_CR_SNB | FLASH_CR_PG);
    FLASH->CR |= FLASH_PSIZE_WORD_LOCAL | FLASH_CR_PG;
    *state = FOTA_META_CONFIRMED;
    timeout = 0x00100000U;
    while ((FLASH->SR & FLASH_SR_BSY) && timeout--) {
        if ((timeout & 0x3FFFU) == 0U) fota_app_watchdog_refresh();
    }
    FLASH->CR &= ~FLASH_CR_PG;
    FLASH->CR |= FLASH_CR_LOCK;
    fota_flash_cache_refresh();
    if (timeout == 0U || *state != FOTA_META_CONFIRMED) return -5;
    /* A system reset clears the software-started WWDG. The bootloader then
     * observes CONFIRMED and starts the application without trial watchdog. */
    fota_app_watchdog_refresh();
    NVIC_SystemReset();
    while (1) { }
    /* Unreachable; keeps the public function's int signature. */
    return 0;
}
