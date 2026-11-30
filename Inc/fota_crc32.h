#ifndef FOTA_CRC32_H_
#define FOTA_CRC32_H_
#include <stdint.h>
uint32_t fota_crc32(const uint8_t *data, uint32_t length);
uint32_t fota_crc32_memory(uint32_t address, uint32_t length);
#endif
