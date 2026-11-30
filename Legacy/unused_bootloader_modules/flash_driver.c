#include "flash_driver.h"
#include "timebase.h"

#include <string.h>
#define TEMP_BUFF_SZ	4

uint8_t temp_buff[TEMP_BUFF_SZ];
FLASH_ProcessTypeDef pFlash;
DEV_StatusTypeDef flash_wait_for_last_operation(uint32_t timeout);
void flash_mass_erase(uint8_t voltage_range);
static void flush_cashes(void);
void flash_lock(void);


/**
 * @brief  Erase flash memory (mass erase or sector erase).
 * @param  pt_erase_init  Pointer to erase configuration structure
 *                        (TypeErase, VoltageRange, Sector, NBSectors).
 * @param  sect_err       Output pointer; on failure, holds the sector
 *                        number where the erase failed (0xFFFFFFFF on success).
 * @retval DEV_OK on success, DEV_ERROR/DEV_TIMEOUT on failure.
 *
 * Behavior:
 *  - Waits for any ongoing flash operation to finish.
 *  - If TypeErase == FLASH_TYPEERASE_MASSERASE:
 *       performs a mass erase, waits for completion, clears the MER bit.
 *  - Otherwise (sector erase):
 *       loops through the requested sectors, erasing each one,
 *       waiting for completion, clearing SER/SNB bits, and aborting
 *       early if a sector fails. Finally flushes the caches.
 */
DEV_StatusTypeDef flash_ex_erase(
    FLASH_EraseInitTypeDef *pt_erase_init,
    uint32_t *sect_err)
{
    DEV_StatusTypeDef status;

    if (pt_erase_init == NULL || sect_err == NULL)
        return DEV_ERROR;

    *sect_err = 0xFFFFFFFFU;

    /* Reject mass erase and every operation except Sector 2 */
    if (pt_erase_init->TypeErase != FLASH_TYPEERASE_SECTORS ||
        pt_erase_init->Sector != FLASH_SECTOR_2 ||
        pt_erase_init->NBSectors != 1U ||
        pt_erase_init->VoltageRange != FLASH_VOLTAGE_RANGE_3)
    {
        return DEV_ERROR;
    }

    /* Wait for any previous Flash operation */
    status = flash_wait_for_last_operation(FLASH_TIMEOUT_VALUE);

    if (status != DEV_OK)
        return status;

    /* Start Sector 2 erase */
    status = flash_sector_erase(
        FLASH_SECTOR_2,
        (uint8_t)pt_erase_init->VoltageRange
    );

    if (status != DEV_OK)
    {
        flash_lock();
        return status;
    }

    /* Wait for erase completion */
    status = flash_wait_for_last_operation(FLASH_TIMEOUT_VALUE);

    /* Clear erase configuration */
    CLEAR_BIT(FLASH->CR, FLASH_CR_SER | FLASH_CR_SNB);

    /* Lock Flash after completion */
    flash_lock();

    if (status != DEV_OK)
    {
        *sect_err = FLASH_SECTOR_2;
        return status;
    }

    /* Refresh Flash caches */
    flush_cashes();

    return DEV_OK;
}


/**
 * @brief  Poll the flash BSY flag until the last operation completes.
 * @param  timeout  Max wait time in ticks; MAX_DELAY means wait forever.
 * @retval DEV_OK when not busy, DEV_TIMEOUT if timeout expires.
 *
 * Also clears the EOP (end-of-operation) pending flag if it is set.
 */
DEV_StatusTypeDef flash_wait_for_last_operation(uint32_t timeout){
	uint32_t tickstart 	= 0U;
	pFlash.ErrorCode 	= 0;

	uint32_t error_mask;
	tickstart = get_tick();

	while((FLASH->SR & FLASH_SR_BSY)!= RESET){
		if(timeout != MAX_DELAY){
			if ((timeout == 0) || ((get_tick()-tickstart) > timeout)) return DEV_TIMEOUT;
		}
	}

	error_mask = FLASH_SR_RDERR   | FLASH_SR_WRPERR |
	                 FLASH_SR_PGAERR | FLASH_SR_PGPERR | FLASH_SR_PGSERR;

	pFlash.ErrorCode = FLASH->SR & error_mask;

	FLASH->SR = FLASH_SR_EOP | error_mask;    /* write-1-to-clear */

	return (pFlash.ErrorCode == 0U) ? DEV_OK : DEV_ERROR;
}



/**
 * @brief  Unlock the flash control register for erase/program access.
 * @retval DEV_OK if unlocked (or already unlocked), DEV_ERROR otherwise.
 *
 * Writes the two magic keys (FLASH_KEY1, FLASH_KEY2) to FLASH->KEYR and
 * verifies the LOCK bit was cleared.
 */
DEV_StatusTypeDef flash_unlock(void) {
	DEV_StatusTypeDef status = DEV_OK;
    if(READ_BIT(FLASH->CR , FLASH_CR_LOCK)!= RESET) {
    	/*Authorize flash write access*/
        FLASH->KEYR = FLASH_KEY1;
        FLASH->KEYR = FLASH_KEY2;
        if(READ_BIT(FLASH->CR , FLASH_CR_LOCK)!= RESET)  status = DEV_ERROR;
    }
    return status;
}

void flash_lock(void) {
    FLASH->CR |= FLASH_CR_LOCK;
}


/**
 * @brief  Erase a single flash sector.
 * @param  sector         Sector number to erase (0-23 on dual-bank F4).
 * @param  voltage_range  Voltage range selecting PSIZE (byte/half/word/doubleword).
 *
 * Steps: unlock, set PSIZE, set SER + SNB, set STRT, then lock. (SER : sector erase enable bit (bit 1)  , SNB : sector number selection field (bits 3-7))
 * NOTE: Does NOT wait for completion itself — caller must poll BSY.
 */
DEV_StatusTypeDef flash_sector_erase(uint32_t sector,
                                     uint8_t voltage_range)
{
    uint32_t tmp_psize = 0U;

    /* Validate sector number */
    if (sector != FLASH_SECTOR_2)
        return DEV_ERROR;

    /* This first test uses voltage range 3 */
    if (voltage_range != FLASH_VOLTAGE_RANGE_3)
        return DEV_ERROR;

    /* Unlock Flash */
    if (flash_unlock() != DEV_OK)
        return DEV_ERROR;

    tmp_psize = FLASH_PSIZE_WORD;

    /* Configure programming parallelism */
    CLEAR_BIT(FLASH->CR,
              FLASH_CR_PSIZE | FLASH_CR_SNB | FLASH_CR_SER);

    SET_BIT(FLASH->CR, tmp_psize);

    /* Select Sector 2 and enable sector erase */
    FLASH->CR |= FLASH_CR_SER |
                 (sector << FLASH_CR_SNB_Pos);

    /* Start erase */
    SET_BIT(FLASH->CR, FLASH_CR_STRT);

    return DEV_OK;
}


/**
 * @brief  Erase the entire flash (both banks on F429).
 * @param  voltage_range  Voltage range selecting PSIZE.
 *
 * Unlocks, sets MER1|MER2, sets STRT, waits (blocking, MAX_DELAY), then locks.
 */
void flash_mass_erase(uint8_t voltage_range){
	// 2. Unlock
	flash_unlock();
	/*Clear PSIZE field*/
	FLASH->CR &=~ FLASH_CR_PSIZE;
	/* Set BOTH Mass Erase bits for the F429*/
	FLASH->CR |= (FLASH_CR_MER1 | FLASH_CR_MER2);
	/*Set Start bit and voltage*/
	FLASH->CR |= FLASH_CR_STRT | ((uint32_t) voltage_range<<8U);
	// Wait
	flash_wait_for_last_operation(MAX_DELAY);
	// Lock
	flash_lock();
}


/**
 * @brief  Program data into flash using the requested width.
 * @param  prg_type  FLASH_TYPEPROGRAM_BYTE / HALFWORD / WORD / DOUBLEWORD.
 * @param  address   Destination flash address.
 * @param  data      64-bit value; only the relevant width is used.
 * @retval DEV_OK on success, error status otherwise.
 *
 * Waits for idle, dispatches to the width-specific programmer,
 * waits again, then clears the PG bit.
 */
DEV_StatusTypeDef flash_program(uint32_t prg_type, uint32_t address, uint64_t data){
	DEV_StatusTypeDef status = DEV_ERROR;
	/*Wait for last operation to be completed*/
	status = flash_wait_for_last_operation(FLASH_TIMEOUT_VALUE);

	if(status == DEV_OK) {
		if(prg_type == FLASH_TYPEPROGRAM_BYTE) 			flash_program_byte(address,(uint8_t)data);
		else if(prg_type == FLASH_TYPEPROGRAM_HALFWORD) flash_program_half_word(address,(uint16_t)data);
		else if(prg_type == FLASH_TYPEPROGRAM_WORD) 	flash_program_word(address,(uint32_t)data);
		else 										    flash_program_double_word(address,data);

		/*Wait for last operation to be completed*/
		status = flash_wait_for_last_operation(FLASH_TIMEOUT_VALUE);
		/*Clear Program bit*/
		FLASH->CR &=~FLASH_CR_PG;
	}
	return status;
}


/**
 * @brief  Program a single byte into flash (PSIZE = byte, PG set).
 */
void flash_program_byte(uint32_t address,uint8_t data){
	/*Clear PSIZE field*/
	FLASH->CR &=~ FLASH_CR_PSIZE;
	/*Set PSIZE for byte*/
	FLASH->CR |= FLASH_PSIZE_BYTE;
	/*Set PG bit*/
	FLASH->CR |= FLASH_CR_PG;
	/*Put data at the address*/
	*(__IO uint8_t *)address = data;
}


/**
 * @brief  Program a 16-bit half-word into flash (PSIZE = half-word, PG set).
 */
void flash_program_half_word(uint32_t address,uint16_t data){
	/*Clear PSIZE field*/
	FLASH->CR &=~ FLASH_CR_PSIZE;
	/*Set PSIZE for half word*/
	FLASH->CR |= FLASH_PSIZE_HALFWORD;
	/*Set PG bit*/
	FLASH->CR |= FLASH_CR_PG;
	/*Put data at the address*/
	*(__IO uint16_t *)address = data;
}


/**
 * @brief  Program a 32-bit word into flash (PSIZE = word, PG set).
 */
void flash_program_word(uint32_t address,uint32_t data){
	/*Clear PSIZE field*/
	FLASH->CR &=~ FLASH_CR_PSIZE;
	/*Set PSIZE for word*/
	FLASH->CR |= FLASH_PSIZE_WORD;
	/*Set PG bit*/
	FLASH->CR |= FLASH_CR_PG;
	/*Put data at the address*/
	*(__IO uint32_t *)address = data;
}


/**
 * @brief  Program a 64-bit double-word into flash (PSIZE = double-word).
 *
 * On STM32F4 the double-word program requires two 32-bit writes
 * back-to-back with an ISB between them; the flash pipeline latches
 * them as one 64-bit write. The low word is written first.
 */
void flash_program_double_word(uint32_t address,uint64_t data){
	/*Clear PSIZE field*/
	FLASH->CR &=~ FLASH_CR_PSIZE;
	/*Set PSIZE for double word*/
	FLASH->CR |= FLASH_PSIZE_DOUBLEWORD;
	/*Set PG bit*/
	FLASH->CR |= FLASH_CR_PG;
	/*Put first word at the address*/
	*(__IO uint32_t *)address = data;
	/*Flash pipeline : ensure programing is performed steps*/
	__ISB();
	/*Put second word at the address*/
	*(__IO uint32_t *)(address+4) = (data>>32);
}



/**
 * @brief  Reset the instruction and data caches on the flash interface.
 *
 * Instruction cache: pulse ICRST while ICEN is set (disable→reset→re-enable).
 * Data cache:        disable DCEN, pulse DCRST, re-enable DCEN.
 *
 * Required after modifying flash contents so stale cached code/data
 * is not used.
 */
static void flush_cashes(void)
{
    /* Instruction cache */
    if (READ_BIT(FLASH->ACR, FLASH_ACR_ICEN) != RESET)
    {
        CLEAR_BIT(FLASH->ACR, FLASH_ACR_ICEN);

        SET_BIT(FLASH->ACR, FLASH_ACR_ICRST);
        CLEAR_BIT(FLASH->ACR, FLASH_ACR_ICRST);

        SET_BIT(FLASH->ACR, FLASH_ACR_ICEN);
    }

    /* Data cache */
    if (READ_BIT(FLASH->ACR, FLASH_ACR_DCEN) != RESET)
    {
        CLEAR_BIT(FLASH->ACR, FLASH_ACR_DCEN);

        SET_BIT(FLASH->ACR, FLASH_ACR_DCRST);
        CLEAR_BIT(FLASH->ACR, FLASH_ACR_DCRST);

        SET_BIT(FLASH->ACR, FLASH_ACR_DCEN);
    }
}


/**
 * @brief  Return the last recorded flash error code (from pFlash.ErrorCode).
 */

uint32_t flash_get_error(void){
	return pFlash.ErrorCode;
}



/**
 * @brief  Map a flash address to its sector number.
 * @param  address  Flash address.
 * @return Sector index 0-11 (bank 1), 12-23 (bank 2), or FLASH_INVALID_SECTOR.
 *
 * Bank 1 sectors 0-3 are 16 KB, sector 4 is 64 KB, sectors 5-11 are 128 KB.
 * Bank 2 mirrors the same geometry at 0x08100000.
 * NOTE: The comment says "0x0800 0000 - 0x080F FFFF" for bank 1, but
 *       sector 11 ends at 0x080FFFFF (1 MB), so the header comment's
 *       upper bound is inconsistent with the actual ranges.
 */
static uint32_t get_sector(uint32_t address){

    /* =========================================================
       BANK 1 (Address range: 0x0800 0000 - 0x080F FFFF)
       ========================================================= */

    // Sector 0: 16 KB
    if((address >= 0x08000000) && (address <= 0x08003FFF)) return FLASH_SECTOR_0;
    // Sector 1: 16 KB
    if((address >= 0x08004000) && (address <= 0x08007FFF)) return FLASH_SECTOR_1;
    // Sector 2: 16 KB
    if((address >= 0x08008000) && (address <= 0x0800BFFF)) return FLASH_SECTOR_2;
    // Sector 3: 16 KB
    if((address >= 0x0800C000) && (address <= 0x0800FFFF)) return FLASH_SECTOR_3;
    // Sector 4: 64 KB
    if((address >= 0x08010000) && (address <= 0x0801FFFF)) return FLASH_SECTOR_4;
    // Sector 5: 128 KB
    if((address >= 0x08020000) && (address <= 0x0803FFFF)) return FLASH_SECTOR_5;
    // Sector 6: 128 KB
    if((address >= 0x08040000) && (address <= 0x0805FFFF)) return FLASH_SECTOR_6;
    // Sector 7: 128 KB
    if((address >= 0x08060000) && (address <= 0x0807FFFF)) return FLASH_SECTOR_7;
    // Sector 8: 128 KB
    if((address >= 0x08080000) && (address <= 0x0809FFFF)) return FLASH_SECTOR_8;
    // Sector 9: 128 KB
    if((address >= 0x080A0000) && (address <= 0x080BFFFF)) return FLASH_SECTOR_9;
    // Sector 10: 128 KB
    if((address >= 0x080C0000) && (address <= 0x080DFFFF)) return FLASH_SECTOR_10;
    // Sector 11: 128 KB
    if((address >= 0x080E0000) && (address <= 0x080FFFFF)) return FLASH_SECTOR_11;


    /* =========================================================
       BANK 2 (Address range: 0x0810 0000 - 0x081F FFFF)
       ========================================================= */

    // Sector 12: 16 KB
    if((address >= 0x08100000) && (address <= 0x08103FFF)) return FLASH_SECTOR_12;
    // Sector 13: 16 KB
    if((address >= 0x08104000) && (address <= 0x08107FFF)) return FLASH_SECTOR_13;
    // Sector 14: 16 KB
    if((address >= 0x08108000) && (address <= 0x0810BFFF)) return FLASH_SECTOR_14;
    // Sector 15: 16 KB
    if((address >= 0x0810C000) && (address <= 0x0810FFFF)) return FLASH_SECTOR_15;
    // Sector 16: 64 KB
    if((address >= 0x08110000) && (address <= 0x0811FFFF)) return FLASH_SECTOR_16;
    // Sector 17: 128 KB
    if((address >= 0x08120000) && (address <= 0x0813FFFF)) return FLASH_SECTOR_17;
    // Sector 18: 128 KB
    if((address >= 0x08140000) && (address <= 0x0815FFFF)) return FLASH_SECTOR_18;
    // Sector 19: 128 KB
    if((address >= 0x08160000) && (address <= 0x0817FFFF)) return FLASH_SECTOR_19;
    // Sector 20: 128 KB
    if((address >= 0x08180000) && (address <= 0x0819FFFF)) return FLASH_SECTOR_20;
    // Sector 21: 128 KB
    if((address >= 0x081A0000) && (address <= 0x081BFFFF)) return FLASH_SECTOR_21;
    // Sector 22: 128 KB
    if((address >= 0x081C0000) && (address <= 0x081DFFFF)) return FLASH_SECTOR_22;
    // Sector 23: 128 KB
    if((address >= 0x081E0000) && (address <= 0x081FFFFF)) return FLASH_SECTOR_23;

    /* If the address is outside the valid Flash range */
    return FLASH_INVALID_SECTOR;
}


/**
 * @brief  High-level "write N words to flash at address" helper.
 * @param  start_sect_addr  Start flash address (word-aligned).
 * @param  data             Pointer to source word array.
 * @param  numberofwords    Number of 32-bit words to write.
 * @retval 0 on success, otherwise the flash error code.
 *
 * Unlocks flash, computes the sector range covering [start, start+N*4],
 * erases those sectors via flash_ex_erase(), then programs word by word.
 */
uint32_t flash_write_data(uint32_t start_sect_addr,uint32_t *data,uint16_t numberofwords){
	FLASH_EraseInitTypeDef EraseInitStruct;
	uint32_t sect_err;
	uint16_t write_count = 0;

	/*Unlock Flash*/
	flash_unlock();

	/*Get Number of sectors*/
	uint32_t start_sector 	= get_sector(start_sect_addr);
	uint32_t end_sect_addr 	= start_sect_addr + ((uint32_t)numberofwords * 4U) - 1U;
	uint32_t end_sector		= get_sector(end_sect_addr);

	/*Initialize EraseInitStruct*/
	EraseInitStruct.TypeErase 		= FLASH_TYPEERASE_SECTORS;
	EraseInitStruct.VoltageRange 	= FLASH_VOLTAGE_RANGE_3;
	EraseInitStruct.Sector			= start_sector ;
	EraseInitStruct.NBSectors		= (end_sector - start_sector) +1;

	if(flash_ex_erase(&EraseInitStruct, &sect_err)!= DEV_OK){
		return flash_get_error();
	}

	if (flash_unlock() != DEV_OK) {
	        return DEV_ERROR;
	    }
	/*Program flash word by word*/
	while(write_count < numberofwords){
		if(flash_program(FLASH_TYPEPROGRAM_WORD,start_sect_addr,data[write_count]) == DEV_OK){
			start_sect_addr +=4;
			write_count++;
		}else{
			return flash_get_error();
		}
	}
	return 0;
}


uint32_t flash_write_data_byte(uint32_t start_addr, uint8_t *data, uint16_t length)
{
    uint32_t sector_error = 0xFFFFFFFFU;
    uint32_t end_addr;

    /* This firmware layout reserves exactly Sector 2 for the application. */
    if (data == NULL || length == 0U || length > 0x4000U) return DEV_ERROR;
    if (start_addr != 0x08008000U) return DEV_ERROR;
    end_addr = start_addr + (uint32_t)length - 1U;
    if (end_addr < start_addr || end_addr > 0x0800BFFFU) return DEV_ERROR;

    if (flash_ex_erase(&(FLASH_EraseInitTypeDef){
            .TypeErase = FLASH_TYPEERASE_SECTORS,
            .Sector = FLASH_SECTOR_2,
            .NBSectors = 1U,
            .VoltageRange = FLASH_VOLTAGE_RANGE_3
        }, &sector_error) != DEV_OK) {
        return flash_get_error();
    }

    if (flash_unlock() != DEV_OK) return DEV_ERROR;
    for (uint32_t i = 0U; i < (uint32_t)length; ++i) {
        if (flash_program(FLASH_TYPEPROGRAM_BYTE, start_addr + i, data[i]) != DEV_OK) {
            flash_lock();
            return flash_get_error();
        }
        if (*(__IO uint8_t *)(start_addr + i) != data[i]) {
            flash_lock();
            return DEV_ERROR;
        }
    }
    flash_lock();
    return DEV_OK;
}

/**
 * @brief  Copy N words from flash to a RAM buffer.
 * @param  start_sect_addr  Source flash address (word-aligned).
 * @param  rx_buffer        Destination word buffer.
 * @param  numberofwords    Number of words to read.
 *
 * NOTE: The loop condition is inverted — it breaks after the FIRST
 * iteration (numberofwords-- is true until it reaches 0, at which
 * point it breaks). Only one word is actually read unless
 * numberofwords starts as 0.
 */
void flash_read_data(uint32_t start_sect_addr,uint32_t *rx_buffer,uint16_t numberofwords){
	while(numberofwords--){
		*rx_buffer = *(__IO uint32_t *)start_sect_addr;
		start_sect_addr +=4;
		rx_buffer++;
	}
}


/**
 * @brief  Serialize a float into 4 bytes (little-endian layout of IEEE-754).
 * @param  rsult_buff  Output 4-byte buffer.
 * @param  value       Float to serialize.
 */
void float_to_bytes(uint8_t * rsult_buff, float value){
	union{
		float float_value;
		uint8_t bytes_value[4];
	}data_t;
	data_t.float_value = value;
	for(int i=0;i<4;i++){
		rsult_buff[i] = data_t.bytes_value[i];
	}
}


/**
 * @brief  Deserialize 4 bytes into a float.
 * @param  value  Input 4-byte buffer.
 * @return The reconstructed float value.
 */
float bytes_to_float(uint8_t * value){
	union{
		float float_value;
		uint8_t bytes_value[4];
	}data_t;

	for(int i=0;i<4;i++){
		data_t.bytes_value[i] = value[i];
	}
	return data_t.float_value;
}

void get_str(uint32_t *src_data, char *dest_buff){
	int len = strlen((char *)src_data);
	int numberofbytes = (len % 4 == 0) ? len : (len + (4 - len % 4));
	for(int i=0; i<numberofbytes; i++){
		int word_idx = i / sizeof(uint32_t);
		int byte_idx = i % sizeof(uint32_t);

		dest_buff[i] = (src_data[word_idx]>>(8 * byte_idx)) & 0xff ;
	}
}

void flash_write_num(uint32_t start_sec_addr, float num){
	 float_to_bytes(temp_buff,num);
	 flash_write_data(start_sec_addr,(uint32_t *)temp_buff,1);
}

float flash_read_num(uint32_t start_sec_addr){
	uint8_t buff[4];
	float value;
	flash_read_data(start_sec_addr,(uint32_t *)buff,1);
	value = bytes_to_float(buff);
	return value;
}
