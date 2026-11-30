#ifndef FLASH_DRIVER_H_
#define FLASH_DRIVER_H_

#include "stm32f4xx.h"

#define FLASH_VOLTAGE_RANGE_1 0x00000000U /*Device operating range: 1.8 to 2.1V*/
#define FLASH_VOLTAGE_RANGE_2 0x00000001U /*Device operating range: 2.1 to 2.7V*/
#define FLASH_VOLTAGE_RANGE_3 0x00000002U /*Device operating range: 2.7 to 3.6V*/
#define FLASH_VOLTAGE_RANGE_4 0x00000003U /*Device operating range: 2.7 to 3.6+ external Vpp */

#define FLASH_PSIZE_BYTE			0x00000000U	/*Program byte (8-bit) at a sequence*/
#define FLASH_PSIZE_HALFWORD		0x00000100U	/*Program half-word (16-bit) at a sequence*/
#define FLASH_PSIZE_WORD			0x00000200U	/*Program a word (32-bit) at a sequence*/
#define FLASH_PSIZE_DOUBLEWORD		0x00000300U	/*Program a double word (64-bit) at a sequence*/

#define FLASH_TYPEPROGRAM_BYTE			0x00000000U
#define FLASH_TYPEPROGRAM_HALFWORD		0x00000001U
#define FLASH_TYPEPROGRAM_WORD			0x00000002U
#define FLASH_TYPEPROGRAM_DOUBLEWORD	0x00000003U

#define FLASH_TIMEOUT_VALUE 		50000 		/*50 seconds*/

#define FLASH_TYPEERASE_SECTORS		0x00000000U /*Sector erase only*/
#define FLASH_TYPEERASE_MASSERASE	0x00000001U /*Flash Mass erase activation*/


#define FLASH_KEY1					0x45670123U
#define FLASH_KEY2					0xCDEF89ABU

/* Invalid Sector Marker */
#define FLASH_INVALID_SECTOR            0xFFFFFFFFU

/* Bank 1 Sectors (0x0800 0000 - 0x080F FFFF) */
#define FLASH_SECTOR_0                  0U
#define FLASH_SECTOR_1                  1U
#define FLASH_SECTOR_2                  2U
#define FLASH_SECTOR_3                  3U
#define FLASH_SECTOR_4                  4U
#define FLASH_SECTOR_5                  5U
#define FLASH_SECTOR_6                  6U
#define FLASH_SECTOR_7                  7U
#define FLASH_SECTOR_8                  8U
#define FLASH_SECTOR_9                  9U
#define FLASH_SECTOR_10                 10U
#define FLASH_SECTOR_11                 11U

/* Bank 2 Sectors (0x0810 0000 - 0x081F FFFF)
 * Note: The hardware numbers these sequentially starting from 12.
 * So Bank 2 Sector 0 is hardware Sector 12, etc.
 */
#define FLASH_SECTOR_12                 12U
#define FLASH_SECTOR_13                 13U
#define FLASH_SECTOR_14                 14U
#define FLASH_SECTOR_15                 15U
#define FLASH_SECTOR_16                 16U
#define FLASH_SECTOR_17                 17U
#define FLASH_SECTOR_18                 18U
#define FLASH_SECTOR_19                 19U
#define FLASH_SECTOR_20                 20U
#define FLASH_SECTOR_21                 21U
#define FLASH_SECTOR_22                 22U
#define FLASH_SECTOR_23                 23U

void flash_program_double_word(uint32_t address,uint64_t data);
void flash_program_half_word(uint32_t address,uint16_t data);
void flash_program_word(uint32_t address,uint32_t data);
void flash_program_byte(uint32_t address,uint8_t data);
float flash_read_num(uint32_t start_sec_addr);
void flash_write_num(uint32_t start_sec_addr, float num);
void flash_read_data(uint32_t start_sect_addr,uint32_t *rx_buffer,uint16_t numberofwords);
uint32_t flash_write_data(uint32_t start_sect_addr,uint32_t *data,uint16_t numberofwords);
void get_str(uint32_t *src_data, char *dest_buff);
uint32_t flash_write_data_byte(uint32_t start_sect_addr,uint8_t *data,uint16_t numberofbytes);

typedef enum {
	DEV_OK		= 0x00U,
	DEV_ERROR 	= 0x01U,
	DEV_BUSY  	= 0x02U,
	DEV_TIMEOUT = 0x03U,
}DEV_StatusTypeDef;

DEV_StatusTypeDef flash_sector_erase(uint32_t sector, uint8_t voltage_range);

DEV_StatusTypeDef flash_unlock(void);

DEV_StatusTypeDef flash_program(uint32_t prg_type, uint32_t address, uint64_t data);

/*This defines the states of the Flash driver. The driver uses a state machine.
 * It tracks whether the driver is currently doing nothing, erasing a specific sector, erasing the whole chip (mass erase), or writing data (programming).*/
typedef enum {
	FLASH_PROC_NONE = 0U,
	FLASH_PROC_SECTERASE,
	FLASH_PROC_MASSERASE,
	FLASH_PROC_PROGRAM
}FLASH_ProcedureTypeDef;


/*This tracks whether the Flash memory is locked or unlocked.
 * For safety, STM32 Flash memory is locked by default.
 * You must write a specific key sequence to unlock it before you are allowed to erase or write.
 * This enum keeps track of that hardware state.
*/
typedef enum {
	DEV_UNLOCKED = 0x00U,
	DEV_LOCKED	 = 0x01U
}DEV_LockType;

typedef struct {
	/*Internal variable to indicate currently running procedure*/
	__IO FLASH_ProcedureTypeDef ProcedureOngoing;					// What we are doing right now
	/*Internal variable to indicate number of sectors to erase*/
	__IO uint32_t NBSectorsToErase;									// How many sectors are left to erase

	__IO uint32_t Sector;											// The current sector being worked on
	__IO uint32_t Address;											// The current memory address being written to
	DEV_LockType Lock;												// Is the hardware locked?
	__IO uint32_t ErrorCode;										// Stores hardware errors (e.g., write protection error)

}FLASH_ProcessTypeDef;

typedef struct{
	uint32_t TypeErase;
	uint32_t Sector;		// Which sector to start with (e.g., Sector 0, Sector 1...)
	uint32_t NBSectors;
	uint32_t VoltageRange;
}FLASH_EraseInitTypeDef;

#endif /* FLASH_DRIVER_H_ */
