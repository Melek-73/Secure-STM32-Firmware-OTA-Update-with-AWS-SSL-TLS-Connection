#include "fota_crc32.h"
uint32_t fota_crc32(const uint8_t *data, uint32_t length)
{
    uint32_t crc = 0xFFFFFFFFU, i;
    uint8_t bit;
    if (data == 0) return 0U;
    for (i = 0U; i < length; ++i) {
        crc ^= data[i];
        for (bit = 0U; bit < 8U; ++bit)
            crc = (crc >> 1U) ^ ((crc & 1U) ? 0xEDB88320U : 0U);
    }
    return crc ^ 0xFFFFFFFFU;
}
uint32_t fota_crc32_memory(uint32_t address, uint32_t length)
{
    return fota_crc32((const uint8_t *)address, length);
}
