/*
 * xmega_nvm.c
 *
 *  AVR XMEGA NVM controller access through the PDI, see xmega_nvm.h
 */

#include "xmega_nvm.h"
#include "main.h"

// NVM controller registers in the data space
#define NVM_REGISTER_BASE		(XMEGA_ADDRESS_DATA_SPACE + 0x01C0UL)
#define NVM_REGISTER_COMMAND	(NVM_REGISTER_BASE + 0x0AUL)	// NVM.CMD
#define NVM_REGISTER_CONTROL_A	(NVM_REGISTER_BASE + 0x0BUL)	// NVM.CTRLA
#define NVM_REGISTER_STATUS		(NVM_REGISTER_BASE + 0x0FUL)	// NVM.STATUS
#define NVM_CONTROL_A_EXECUTE	0x01	// CMDEX
#define NVM_STATUS_BUSY			0x80	// NVMBUSY

// PDI control registers
#define PDI_STATUS_NVM_ENABLED	0x02	// NVMEN: NVM controller reachable through the PDI
#define PDI_RESET_KEY			0x59	// keeps the target in reset
#define PDI_RESET_RELEASE		0x00
#define PDI_GUARD_TIME_32_BITS	0x02	// CTRL.GUARDTIME: 32 idle bits before a response
#define RESET_RELEASE_REPEATS	2		// errata of some XMEGA: write the release twice

#define NVM_BUS_TIMEOUT_MS		100		// NVM key accepted
#define NVM_BUSY_TIMEOUT_MS		1000	// longest operation: chip erase

// NVM key 0x1289AB45CDD888FF, sent LSB first
static const uint8_t NVM_KEY[PDI_KEY_LENGTH] = { 0xFF, 0x88, 0xD8, 0xCD, 0x45, 0xAB, 0x89, 0x12 };

//---------------------Private Function Declarations--------------------------------

static NvmResult wait_bus_ready(uint32_t timeout_ms);
static NvmResult wait_controller_ready(void);
static NvmResult finish(void);
static NvmResult hand_over(NvmResult result);

//----------------------------------------------------------------------------------
/// @brief enables the PDI, keeps the target in reset and enables the NVM controller access
///
/// @param clock  PDI_CLK in Hz
/// @return NVM_RESULT_TIMEOUT / PDI_RESULT_*: no target, PDI disabled again
NvmResult nvm_open(uint32_t clock)
{
	NvmResult result;

	pdi_enable(clock);
	pdi_store_control(PDI_REGISTER_RESET, PDI_RESET_KEY);
	pdi_store_control(PDI_REGISTER_CONTROL, PDI_GUARD_TIME_32_BITS);
	pdi_send_key(NVM_KEY);

	result = wait_bus_ready(NVM_BUS_TIMEOUT_MS);
	if (result != PDI_RESULT_OK){
		pdi_disable();
		return result;
	}
	return hand_over(result);
}
//----------------------------------------------------------------------------------
/// @brief releases the reset of the target and disables the PDI, the target starts
void nvm_close(void)
{
	if (!pdi_is_enabled())
		return;
	(void)wait_controller_ready();		// do not interrupt a running write
	for (uint8_t index = 0; index < RESET_RELEASE_REPEATS; index++)
		pdi_store_control(PDI_REGISTER_RESET, PDI_RESET_RELEASE);
	pdi_disable();
}
//----------------------------------------------------------------------------------
/// @brief reads memory with the READ_NVM command
///
/// @param address  PDI address (NVM memories and data space)
/// @param buffer   read bytes
/// @param length   1 ... 65535
NvmResult nvm_read(uint32_t address, uint8_t* buffer, uint16_t length)
{
	NvmResult result = wait_controller_ready();
	if (result != PDI_RESULT_OK)
		return hand_over(result);

	pdi_store_direct(NVM_REGISTER_COMMAND, NVM_COMMAND_READ_NVM);
	pdi_set_pointer(address);
	return hand_over(pdi_load_indirect(buffer, length, true));
}
//----------------------------------------------------------------------------------
/// @brief erase command that needs CMDEX (chip, EEPROM, page buffers)
NvmResult nvm_execute(uint8_t command)
{
	NvmResult result = wait_controller_ready();
	if (result != PDI_RESULT_OK)
		return hand_over(result);

	pdi_store_direct(NVM_REGISTER_COMMAND, command);
	pdi_store_direct(NVM_REGISTER_CONTROL_A, NVM_CONTROL_A_EXECUTE);
	return hand_over(finish());
}
//----------------------------------------------------------------------------------
/// @brief erase or write command started by a dummy write into the memory (section,
/// 		page or row erase, page write)
///
/// @param address  PDI address inside the section / page / row
NvmResult nvm_trigger(uint8_t command, uint32_t address)
{
	NvmResult result = wait_controller_ready();
	if (result != PDI_RESULT_OK)
		return hand_over(result);

	pdi_store_direct(NVM_REGISTER_COMMAND, command);
	pdi_store_direct(address, 0);		// the value is ignored, the address selects the page
	return hand_over(finish());
}
//----------------------------------------------------------------------------------
/// @brief loads bytes into the page buffer
///
/// @param command  NVM_COMMAND_LOAD_PAGE_BUFFER or NVM_COMMAND_LOAD_EEPROM_BUFFER
/// @param address  PDI address of data[0]
NvmResult nvm_load_buffer(uint8_t command, uint32_t address, const uint8_t* data, uint16_t length)
{
	NvmResult result = wait_controller_ready();
	if (result != PDI_RESULT_OK)
		return hand_over(result);

	pdi_store_direct(NVM_REGISTER_COMMAND, command);
	pdi_set_pointer(address);
	pdi_store_indirect(data, length);
	return hand_over(pdi_flush());
}
//----------------------------------------------------------------------------------
/// @brief writes one fuse (NVM_COMMAND_WRITE_FUSE); lock bits are not written on purpose
NvmResult nvm_write_byte(uint8_t command, uint32_t address, uint8_t value)
{
	NvmResult result = wait_controller_ready();
	if (result != PDI_RESULT_OK)
		return hand_over(result);

	pdi_store_direct(NVM_REGISTER_COMMAND, command);
	pdi_store_direct(address, value);
	return hand_over(finish());
}
//----------------------------------------------------------------------------------
/// @brief polls the PDI status register until the NVM controller is reachable
///
/// @param timeout_ms  NVM_BUS_TIMEOUT_MS after the key, NVM_BUSY_TIMEOUT_MS after an erase
static NvmResult wait_bus_ready(uint32_t timeout_ms)
{
	uint32_t start = HAL_GetTick();
	uint8_t status;

	// unsigned subtraction stays correct when the tick counter wraps around
	while (HAL_GetTick() - start < timeout_ms){
		PdiResult result = pdi_load_control(PDI_REGISTER_STATUS, &status);
		if (result != PDI_RESULT_OK)
			return result;
		if (status & PDI_STATUS_NVM_ENABLED)
			return PDI_RESULT_OK;
	}
	return NVM_RESULT_TIMEOUT;
}
//----------------------------------------------------------------------------------
/// @brief polls NVM.STATUS until the NVM controller is not busy any more
static NvmResult wait_controller_ready(void)
{
	uint32_t start = HAL_GetTick();
	uint8_t status;

	pdi_set_pointer(NVM_REGISTER_STATUS);
	// unsigned subtraction stays correct when the tick counter wraps around
	while (HAL_GetTick() - start < NVM_BUSY_TIMEOUT_MS){
		PdiResult result = pdi_load_indirect(&status, 1, false);
		if (result != PDI_RESULT_OK)
			return result;
		if (!(status & NVM_STATUS_BUSY))
			return PDI_RESULT_OK;
	}
	return NVM_RESULT_TIMEOUT;
}
//----------------------------------------------------------------------------------
/// @brief sends the command bytes, waits for the NVM bus and the NVM controller
/// 		(a chip erase disables the NVM bus for its duration)
static NvmResult finish(void)
{
	NvmResult result = pdi_flush();
	if (result != PDI_RESULT_OK)
		return result;
	result = wait_bus_ready(NVM_BUSY_TIMEOUT_MS);
	if (result != PDI_RESULT_OK)
		return result;
	return wait_controller_ready();
}
//----------------------------------------------------------------------------------
/// @brief end of every operation: the USART1 interrupt keeps PDI_CLK running until the
/// 		next one (the CPU may be busy with USB or HEX parsing for a long time)
static NvmResult hand_over(NvmResult result)
{
	pdi_idle_in_background();
	return result;
}
