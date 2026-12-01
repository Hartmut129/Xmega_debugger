/*
 * xmega_nvm.h
 *
 *  AVR XMEGA NVM controller access through the PDI, see pdi.h
 *
 *  PDI address space: NVM memories from 0x0800000 (see XMEGA_ADDRESS_*), data space
 *  (I/O, SRAM) from 0x1000000. All functions wait until the NVM controller is ready
 *  before they start.
 */

#ifndef INC_XMEGA_NVM_H_
#define INC_XMEGA_NVM_H_

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>
#include "pdi.h"

#define NVM_RESULT_TIMEOUT		(-4)	// NVM controller or NVM bus stays busy (PDI_RESULT_* < 0 too)
typedef int8_t NvmResult;

// PDI addresses
#define XMEGA_ADDRESS_FLASH			0x00800000UL	// application section, boot section behind it
#define XMEGA_ADDRESS_EEPROM		0x008C0000UL
#define XMEGA_ADDRESS_PRODSIG		0x008E0200UL	// production signature row
#define XMEGA_ADDRESS_USERSIG		0x008E0400UL	// user signature row
#define XMEGA_ADDRESS_FUSES			0x008F0020UL	// FUSEBYTE0
#define XMEGA_ADDRESS_LOCKBITS		0x008F0027UL
#define XMEGA_ADDRESS_DATA_SPACE	0x01000000UL
#define XMEGA_ADDRESS_DEVICE_ID		(XMEGA_ADDRESS_DATA_SPACE + 0x0090UL)	// MCU.DEVID0 ... 2
#define XMEGA_DEVICE_ID_LENGTH		3

// NVM controller commands (NVM.CMD)
#define NVM_COMMAND_NOOP					0x00
#define NVM_COMMAND_CHIP_ERASE				0x40	// with CMDEX
#define NVM_COMMAND_READ_NVM				0x43
#define NVM_COMMAND_LOAD_PAGE_BUFFER		0x23	// flash and user signature page buffer
#define NVM_COMMAND_ERASE_PAGE_BUFFER		0x26	// with CMDEX
#define NVM_COMMAND_ERASE_WRITE_FLASH_PAGE	0x2F	// dummy write into the page
#define NVM_COMMAND_ERASE_APPLICATION		0x20	// dummy write into the section
#define NVM_COMMAND_ERASE_BOOT				0x68	// dummy write into the section
#define NVM_COMMAND_ERASE_USERSIG			0x18	// dummy write into the row
#define NVM_COMMAND_WRITE_USERSIG			0x1A	// dummy write into the row
#define NVM_COMMAND_WRITE_FUSE				0x4C	// write the value to the fuse address
#define NVM_COMMAND_LOAD_EEPROM_BUFFER		0x33
#define NVM_COMMAND_ERASE_EEPROM_BUFFER		0x36	// with CMDEX
#define NVM_COMMAND_ERASE_WRITE_EEPROM_PAGE	0x35	// dummy write into the page
#define NVM_COMMAND_ERASE_EEPROM			0x30	// with CMDEX

/// @brief enables the PDI, keeps the target in reset and enables the NVM controller access
///
/// @param clock  PDI_CLK in Hz
/// @return NVM_RESULT_TIMEOUT / PDI_RESULT_*: no target, PDI disabled again
NvmResult nvm_open(uint32_t clock);

/// @brief releases the reset of the target and disables the PDI, the target starts
void nvm_close(void);

/// @brief reads memory with the READ_NVM command
///
/// @param address  PDI address (NVM memories and data space)
/// @param buffer   read bytes
/// @param length   1 ... 65535
NvmResult nvm_read(uint32_t address, uint8_t* buffer, uint16_t length);

/// @brief erase command that needs CMDEX (chip, EEPROM, page buffers)
NvmResult nvm_execute(uint8_t command);

/// @brief erase or write command started by a dummy write into the memory (section,
/// 		page or row erase, page write)
///
/// @param address  PDI address inside the section / page / row
NvmResult nvm_trigger(uint8_t command, uint32_t address);

/// @brief loads bytes into the page buffer
///
/// @param command  NVM_COMMAND_LOAD_PAGE_BUFFER or NVM_COMMAND_LOAD_EEPROM_BUFFER
/// @param address  PDI address of data[0]
NvmResult nvm_load_buffer(uint8_t command, uint32_t address, const uint8_t* data, uint16_t length);

/// @brief writes one fuse (NVM_COMMAND_WRITE_FUSE); lock bits are not written on purpose
NvmResult nvm_write_byte(uint8_t command, uint32_t address, uint8_t value);

#ifdef __cplusplus
}
#endif

#endif /* INC_XMEGA_NVM_H_ */
