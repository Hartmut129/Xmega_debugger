/*
 * programmer.c
 *
 *  xMega_Programmer: USB commands, write sessions and PDI programming, see USB_Commands.txt
 */

#include "programmer.h"
#include "usb_parser.h"
#include "xmega_nvm.h"
#include "target_lines.h"
#include "pdi.h"
#include "usart.h"
#include "main.h"
#include <string.h>
#include <stdbool.h>

#define FIRMWARE_NAME			"xMega_Programmer"
#define FIRMWARE_VERSION		"0.1"

#define TOKENS_MAX				4		// command and up to 3 arguments
#define READ_LENGTH_MAX			256		// bytes per READ command
#define PAGE_SIZE_MAX			1024	// largest page size accepted by WRITE
#define POWER_SETTLE_MS			50		// DUT supply rise time after POWER ON
#define FUSE_NUMBER_MAX			5
#define FUSE_NUMBER_MISSING		3		// FUSEBYTE3 does not exist
#define BYTE_VALUE_MAX			0xFFU
#define BITS_PER_BYTE			8U
#define BIT_INDEX_MASK			7U		// position of a byte inside its page_loaded byte
#define DIGITS_PER_BYTE			2
#define CLOCK_DIGITS			8		// 32 bit value in hex
#define DECIMAL_BASE			10U
#define HEXADECIMAL_BASE		16U
#define DECIMAL_DIGIT_COUNT		10		// hex digit value of 'A'
#define HEX_PREFIX_LENGTH		2		// "0x"
#define DIGIT_MASK				0x0FU
#define BITS_PER_DIGIT			4U

// "OK:" + 2 digits per byte read + "\n" + '\0'
#define REPLY_MAX				(3 + DIGITS_PER_BYTE * READ_LENGTH_MAX + 2)

static const char REPLY_OK[]			= "OK";
static const char REPLY_DATA[]			= "OK:";
static const char ERROR_UNKNOWN[]		= "ERR:UNKNOWN";
static const char ERROR_ARGUMENT[]		= "ERR:ARG";
static const char ERROR_STATE[]			= "ERR:STATE";
static const char ERROR_NO_POWER[]		= "ERR:NOPOWER";
static const char ERROR_NO_TARGET[]		= "ERR:NOTARGET";
static const char ERROR_PDI[]			= "ERR:PDI";
static const char ERROR_TIMEOUT[]		= "ERR:TIMEOUT";
static const char QUERY[]				= "?";

typedef enum {
	STATE_IDLE,				// not connected
	STATE_CONNECTED,		// PDI active, NVM controller enabled
	STATE_WRITE				// write session open
} ProgrammerState;

static const char* const STATE_NAMES[] = { "IDLE", "CONNECTED", "WRITE" };

typedef struct {
	const char* name;
	uint32_t base;					// PDI address of address 0
	uint8_t load_command;			// page buffer load, NVM_COMMAND_NOOP: no WRITE session
	uint8_t erase_buffer_command;
	uint8_t write_command;			// page write, started by a dummy write into the page
	bool full_page;					// true: bytes not in the file are written as 0xFF,
									// false: only the bytes of the file are loaded (EEPROM)
} MemorySpace;

static const MemorySpace SPACES[] = {
	{ "FLASH",   XMEGA_ADDRESS_FLASH,   NVM_COMMAND_LOAD_PAGE_BUFFER,   NVM_COMMAND_ERASE_PAGE_BUFFER,
	             NVM_COMMAND_ERASE_WRITE_FLASH_PAGE,  true },
	{ "EEPROM",  XMEGA_ADDRESS_EEPROM,  NVM_COMMAND_LOAD_EEPROM_BUFFER, NVM_COMMAND_ERASE_EEPROM_BUFFER,
	             NVM_COMMAND_ERASE_WRITE_EEPROM_PAGE, false },
	{ "USERSIG", XMEGA_ADDRESS_USERSIG, NVM_COMMAND_LOAD_PAGE_BUFFER,   NVM_COMMAND_ERASE_PAGE_BUFFER,
	             NVM_COMMAND_WRITE_USERSIG,           true },
	{ "PRODSIG", XMEGA_ADDRESS_PRODSIG, NVM_COMMAND_NOOP, NVM_COMMAND_NOOP, NVM_COMMAND_NOOP, false },
	{ "FUSES",   XMEGA_ADDRESS_FUSES,   NVM_COMMAND_NOOP, NVM_COMMAND_NOOP, NVM_COMMAND_NOOP, false },
};
#define SPACE_COUNT				(sizeof(SPACES) / sizeof(SPACES[0]))

typedef void (*CommandHandler)(uint8_t argument_count, char** arguments);

typedef struct {
	const char* name;
	CommandHandler handler;
	bool needs_connection;			// ERR:STATE while not connected
	bool allowed_in_write;			// allowed while a write session is open
} Command;

//---------------------Private Function Declarations--------------------------------

static const char* command_line(char* line);
static int8_t hex_data(uint32_t address, const uint8_t* data, uint8_t length);
static int8_t hex_end(void);

static void command_version(uint8_t argument_count, char** arguments);
static void command_status(uint8_t argument_count, char** arguments);
static void command_abort(uint8_t argument_count, char** arguments);
static void command_config(uint8_t argument_count, char** arguments);
static void command_power(uint8_t argument_count, char** arguments);
static void command_gpio(uint8_t argument_count, char** arguments);
static void command_connect(uint8_t argument_count, char** arguments);
static void command_disconnect(uint8_t argument_count, char** arguments);
static void command_clock(uint8_t argument_count, char** arguments);
static void command_erase(uint8_t argument_count, char** arguments);
static void command_read(uint8_t argument_count, char** arguments);
static void command_fuse(uint8_t argument_count, char** arguments);
static void command_lock(uint8_t argument_count, char** arguments);
static void command_write(uint8_t argument_count, char** arguments);

static int8_t store_byte(uint32_t address, uint8_t value);
static void open_page(uint32_t start);
static NvmResult write_page(void);
static void disconnect(void);
static void reply_nvm_error(NvmResult result);

static const MemorySpace* find_space(const char* name);
static bool parse_number(const char* text, uint32_t* value);
static bool same_text(const char* first, const char* second);
static int hex_digit(char character);

static void reply_text(const char* text);
static void reply_start_data(void);
static void reply_append(const char* text);
static void reply_append_hex(uint32_t value, uint8_t digits);
static void reply_finish(void);

//---------------------Private Variable Declarations--------------------------------

static const Command COMMANDS[] = {
	//  name          handler              connected  in write
	{ "VER",        command_version,     false,     true  },
	{ "STATUS",     command_status,      false,     true  },
	{ "ABORT",      command_abort,       false,     true  },
	{ "CONFIG",     command_config,      false,     false },
	{ "POWER",      command_power,       false,     false },
	{ "GPIO",       command_gpio,        false,     false },
	{ "CONNECT",    command_connect,     false,     false },
	{ "DISCONNECT", command_disconnect,  false,     false },
	{ "CLOCK",      command_clock,       true,      false },
	{ "ERASE",      command_erase,       true,      false },
	{ "READ",       command_read,        true,      false },
	{ "FUSE",       command_fuse,        true,      false },
	{ "LOCK",       command_lock,        true,      false },
	{ "WRITE",      command_write,       true,      false },
};
#define COMMAND_COUNT			(sizeof(COMMANDS) / sizeof(COMMANDS[0]))

static const UsbHexSink usb_handlers = { hex_data, hex_end, command_line };

static ProgrammerState state = STATE_IDLE;
static bool vcc_sense = false;				// CONFIG VCCSENSE

static char reply[REPLY_MAX];
static uint16_t reply_length = 0;

// write session
static const MemorySpace* write_space = 0;
static uint32_t write_page_size = 0;
static uint8_t page_buffer[PAGE_SIZE_MAX];
static uint8_t page_loaded[PAGE_SIZE_MAX / BITS_PER_BYTE];	// one bit per byte taken from the file
static bool page_open = false;
static uint32_t page_start = 0;				// address of page_buffer[0], relative to the space
static uint32_t next_page_minimum = 0;		// lowest page start that was not written yet

//----------------------------------------------------------------------------------
/// @brief initialises the target lines and the PDI and registers the USB handlers
void programmer_init(void)
{
	target_lines_init();
	pdi_init();
	usb_parser_init(&usb_handlers);
}
//----------------------------------------------------------------------------------
/// @brief makes sure PDI_CLK keeps running while connected, call from the main loop
void programmer_poll(void)
{
	pdi_idle_in_background();		// fallback, xmega_nvm hands over after every operation
}
//----------------------------------------------------------------------------------
/// @brief splits a command line into tokens and calls the command handler
/// @return reply line
static const char* command_line(char* line)
{
	char* tokens[TOKENS_MAX];
	uint8_t token_count = 0;
	char* position = line;

	// split at blanks and tabs, the separators are replaced by '\0'
	while (*position){
		while (*position == ' ' || *position == '\t')
			*position++ = '\0';
		if (*position == '\0')
			break;
		if (token_count == TOKENS_MAX){
			reply_text(ERROR_ARGUMENT);
			return reply;
		}
		tokens[token_count++] = position;
		while (*position && *position != ' ' && *position != '\t')
			position++;
	}

	if (token_count == 0){
		reply_text(ERROR_UNKNOWN);
		return reply;
	}
	for (uint8_t index = 0; index < COMMAND_COUNT; index++){
		const Command* command = &COMMANDS[index];
		if (!same_text(tokens[0], command->name))
			continue;
		if (state == STATE_WRITE && !command->allowed_in_write)
			reply_text(ERROR_STATE);
		else if (state == STATE_IDLE && command->needs_connection)
			reply_text(ERROR_STATE);
		else
			command->handler(token_count - 1, &tokens[1]);
		return reply;
	}
	reply_text(ERROR_UNKNOWN);
	return reply;
}
//----------------------------------------------------------------------------------
/// @brief data record of the HEX file: collects the bytes into pages
static int8_t hex_data(uint32_t address, const uint8_t* data, uint8_t length)
{
	if (state != STATE_WRITE)
		return USB_HEX_ERROR_STATE;
	for (uint16_t index = 0; index < length; index++){
		int8_t status = store_byte(address + index, data[index]);
		if (status != USB_HEX_OK)
			return status;
	}
	return USB_HEX_OK;
}
//----------------------------------------------------------------------------------
/// @brief end of file record: writes the last page and closes the write session
static int8_t hex_end(void)
{
	if (state != STATE_WRITE)
		return USB_HEX_ERROR_STATE;
	if (page_open && write_page() != PDI_RESULT_OK)
		return USB_HEX_ERROR_WRITE;
	state = STATE_CONNECTED;
	return USB_HEX_OK;
}
//----------------------------------------------------------------------------------
/// @brief VER: firmware name and version
static void command_version(uint8_t argument_count, char** arguments)
{
	(void)arguments;
	if (argument_count != 0){
		reply_text(ERROR_ARGUMENT);
		return;
	}
	reply_start_data();
	reply_append(FIRMWARE_NAME ":" FIRMWARE_VERSION);
	reply_finish();
}
//----------------------------------------------------------------------------------
/// @brief STATUS: OK:<state>:<pwr>:<vcc>:<clock>
static void command_status(uint8_t argument_count, char** arguments)
{
	(void)arguments;
	if (argument_count != 0){
		reply_text(ERROR_ARGUMENT);
		return;
	}
	reply_start_data();
	reply_append(STATE_NAMES[state]);
	reply_append(":");
	reply_append_hex(target_power_is_on(), 1);
	reply_append(":");
	reply_append_hex(target_vcc_is_present(), 1);
	reply_append(":");
	reply_append_hex(usart1_get_baudrate(), CLOCK_DIGITS);
	reply_finish();
}
//----------------------------------------------------------------------------------
/// @brief ABORT: ends a write session without writing, resets the HEX parser
static void command_abort(uint8_t argument_count, char** arguments)
{
	(void)arguments;
	if (argument_count != 0){
		reply_text(ERROR_ARGUMENT);
		return;
	}
	if (state == STATE_WRITE)
		state = STATE_CONNECTED;
	page_open = false;
	usb_parser_reset();
	reply_text(REPLY_OK);
}
//----------------------------------------------------------------------------------
/// @brief CONFIG VCCSENSE <0|1>
static void command_config(uint8_t argument_count, char** arguments)
{
	uint32_t value;

	if (argument_count != 2 || !same_text(arguments[0], "VCCSENSE")
			|| !parse_number(arguments[1], &value) || value > 1){
		reply_text(ERROR_ARGUMENT);
		return;
	}
	vcc_sense = value != 0;
	reply_text(REPLY_OK);
}
//----------------------------------------------------------------------------------
/// @brief POWER <ON|OFF>: switches TARGET_PWR, ON checks TARGET_VCC with VCCSENSE 1
static void command_power(uint8_t argument_count, char** arguments)
{
	if (argument_count != 1){
		reply_text(ERROR_ARGUMENT);
		return;
	}
	if (same_text(arguments[0], "ON")){
		target_power_set(true);
		HAL_Delay(POWER_SETTLE_MS);
		if (vcc_sense && !target_vcc_is_present()){
			target_power_set(false);
			reply_text(ERROR_NO_POWER);
			return;
		}
	}
	else if (same_text(arguments[0], "OFF")){
		disconnect();
		target_power_set(false);
	}
	else {
		reply_text(ERROR_ARGUMENT);
		return;
	}
	reply_text(REPLY_OK);
}
//----------------------------------------------------------------------------------
/// @brief GPIO <AUX1|AUX2> <0|1|IN|?>
static void command_gpio(uint8_t argument_count, char** arguments)
{
	uint8_t aux_number;
	bool level;

	if (argument_count != 2){
		reply_text(ERROR_ARGUMENT);
		return;
	}
	if (same_text(arguments[0], "AUX1"))
		aux_number = TARGET_AUX1;
	else if (same_text(arguments[0], "AUX2"))
		aux_number = TARGET_AUX2;
	else {
		reply_text(ERROR_ARGUMENT);
		return;
	}

	if (same_text(arguments[1], QUERY)){
		(void)target_aux_read(aux_number, &level);
		reply_start_data();
		reply_append_hex(level, 1);
		reply_finish();
		return;
	}
	if (same_text(arguments[1], "0"))
		(void)target_aux_set(aux_number, AUX_MODE_LOW);
	else if (same_text(arguments[1], "1"))
		(void)target_aux_set(aux_number, AUX_MODE_HIGH);
	else if (same_text(arguments[1], "IN"))
		(void)target_aux_set(aux_number, AUX_MODE_INPUT);
	else {
		reply_text(ERROR_ARGUMENT);
		return;
	}
	reply_text(REPLY_OK);
}
//----------------------------------------------------------------------------------
/// @brief CONNECT [<clock_hz>]: enables PDI and NVM access, reads the device signature
static void command_connect(uint8_t argument_count, char** arguments)
{
	uint32_t clock = USART1_DEFAULT_BAUDRATE;
	uint8_t signature[XMEGA_DEVICE_ID_LENGTH];
	NvmResult result;

	if (argument_count > 1 || (argument_count == 1 && (!parse_number(arguments[0], &clock) || clock == 0))){
		reply_text(ERROR_ARGUMENT);
		return;
	}
	disconnect();				// a new CONNECT starts over
	if (vcc_sense && !target_vcc_is_present()){
		reply_text(ERROR_NO_POWER);
		return;
	}

	result = nvm_open(clock);
	if (result != PDI_RESULT_OK){
		reply_text(ERROR_NO_TARGET);
		return;
	}
	state = STATE_CONNECTED;

	result = nvm_read(XMEGA_ADDRESS_DEVICE_ID, signature, sizeof(signature));
	if (result != PDI_RESULT_OK){
		disconnect();
		reply_nvm_error(result);
		return;
	}
	reply_start_data();
	for (uint8_t index = 0; index < sizeof(signature); index++)
		reply_append_hex(signature[index], DIGITS_PER_BYTE);
	reply_finish();
}
//----------------------------------------------------------------------------------
/// @brief DISCONNECT: releases the target, it starts its application
static void command_disconnect(uint8_t argument_count, char** arguments)
{
	(void)arguments;
	if (argument_count != 0){
		reply_text(ERROR_ARGUMENT);
		return;
	}
	disconnect();
	reply_text(REPLY_OK);
}
//----------------------------------------------------------------------------------
/// @brief CLOCK <clock_hz>: changes PDI_CLK, replies the clock actually set
static void command_clock(uint8_t argument_count, char** arguments)
{
	uint32_t clock;

	if (argument_count != 1 || !parse_number(arguments[0], &clock) || clock == 0){
		reply_text(ERROR_ARGUMENT);
		return;
	}
	(void)pdi_flush();
	usart1_set_baudrate(clock);
	reply_start_data();
	reply_append_hex(usart1_get_baudrate(), CLOCK_DIGITS);
	reply_finish();
}
//----------------------------------------------------------------------------------
/// @brief ERASE <CHIP|APP|BOOT <address>|EEPROM|USERSIG>
static void command_erase(uint8_t argument_count, char** arguments)
{
	uint32_t boot_address;
	NvmResult result;

	if (argument_count == 1 && same_text(arguments[0], "CHIP"))
		result = nvm_execute(NVM_COMMAND_CHIP_ERASE);
	else if (argument_count == 1 && same_text(arguments[0], "APP"))
		result = nvm_trigger(NVM_COMMAND_ERASE_APPLICATION, XMEGA_ADDRESS_FLASH);
	else if (argument_count == 2 && same_text(arguments[0], "BOOT") && parse_number(arguments[1], &boot_address))
		result = nvm_trigger(NVM_COMMAND_ERASE_BOOT, XMEGA_ADDRESS_FLASH + boot_address);
	else if (argument_count == 1 && same_text(arguments[0], "EEPROM"))
		result = nvm_execute(NVM_COMMAND_ERASE_EEPROM);
	else if (argument_count == 1 && same_text(arguments[0], "USERSIG"))
		result = nvm_trigger(NVM_COMMAND_ERASE_USERSIG, XMEGA_ADDRESS_USERSIG);
	else {
		reply_text(ERROR_ARGUMENT);
		return;
	}

	if (result != PDI_RESULT_OK){
		reply_nvm_error(result);
		return;
	}
	reply_text(REPLY_OK);
}
//----------------------------------------------------------------------------------
/// @brief READ <space> <address> <length>: OK:<hex bytes>
static void command_read(uint8_t argument_count, char** arguments)
{
	static uint8_t buffer[READ_LENGTH_MAX];
	const MemorySpace* space;
	uint32_t address;
	uint32_t length;
	NvmResult result;

	if (argument_count != 3 || (space = find_space(arguments[0])) == 0
			|| !parse_number(arguments[1], &address)
			|| !parse_number(arguments[2], &length) || length == 0 || length > READ_LENGTH_MAX){
		reply_text(ERROR_ARGUMENT);
		return;
	}

	result = nvm_read(space->base + address, buffer, (uint16_t)length);
	if (result != PDI_RESULT_OK){
		reply_nvm_error(result);
		return;
	}
	reply_start_data();
	for (uint16_t index = 0; index < length; index++)
		reply_append_hex(buffer[index], DIGITS_PER_BYTE);
	reply_finish();
}
//----------------------------------------------------------------------------------
/// @brief FUSE <n> <value|?>: writes or reads fuse byte n (0, 1, 2, 4, 5)
static void command_fuse(uint8_t argument_count, char** arguments)
{
	uint32_t fuse_number;
	uint32_t value;
	uint8_t fuse_value;
	NvmResult result;

	if (argument_count != 2 || !parse_number(arguments[0], &fuse_number)
			|| fuse_number > FUSE_NUMBER_MAX || fuse_number == FUSE_NUMBER_MISSING){
		reply_text(ERROR_ARGUMENT);
		return;
	}

	if (same_text(arguments[1], QUERY)){
		result = nvm_read(XMEGA_ADDRESS_FUSES + fuse_number, &fuse_value, 1);
		if (result != PDI_RESULT_OK){
			reply_nvm_error(result);
			return;
		}
		reply_start_data();
		reply_append_hex(fuse_value, DIGITS_PER_BYTE);
		reply_finish();
		return;
	}

	if (!parse_number(arguments[1], &value) || value > BYTE_VALUE_MAX){
		reply_text(ERROR_ARGUMENT);
		return;
	}
	result = nvm_write_byte(NVM_COMMAND_WRITE_FUSE, XMEGA_ADDRESS_FUSES + fuse_number, (uint8_t)value);
	if (result != PDI_RESULT_OK){
		reply_nvm_error(result);
		return;
	}
	reply_text(REPLY_OK);
}
//----------------------------------------------------------------------------------
/// @brief LOCK ?: reads the lock bits
/// 		read only on purpose: the lock bits stay unlocked (0xFF, a chip erase resets them)
static void command_lock(uint8_t argument_count, char** arguments)
{
	uint8_t lock_bits;
	NvmResult result;

	if (argument_count != 1 || !same_text(arguments[0], QUERY)){
		reply_text(ERROR_ARGUMENT);
		return;
	}

	result = nvm_read(XMEGA_ADDRESS_LOCKBITS, &lock_bits, 1);
	if (result != PDI_RESULT_OK){
		reply_nvm_error(result);
		return;
	}
	reply_start_data();
	reply_append_hex(lock_bits, DIGITS_PER_BYTE);
	reply_finish();
}
//----------------------------------------------------------------------------------
/// @brief WRITE <FLASH|EEPROM|USERSIG> <page_size>: opens a write session
static void command_write(uint8_t argument_count, char** arguments)
{
	const MemorySpace* space;
	uint32_t page_size;

	// a power of two has exactly one bit set: clearing the lowest set bit gives 0
	if (argument_count != 2 || (space = find_space(arguments[0])) == 0
			|| space->load_command == NVM_COMMAND_NOOP
			|| !parse_number(arguments[1], &page_size) || page_size == 0
			|| page_size > PAGE_SIZE_MAX || (page_size & (page_size - 1U)) != 0){
		reply_text(ERROR_ARGUMENT);
		return;
	}

	write_space = space;
	write_page_size = page_size;
	page_open = false;
	next_page_minimum = 0;
	usb_parser_reset();
	state = STATE_WRITE;
	reply_text(REPLY_OK);
}
//----------------------------------------------------------------------------------
/// @brief puts one byte of the HEX file into the page buffer, writes the previous page
/// 		when the byte belongs to a new page
static int8_t store_byte(uint32_t address, uint8_t value)
{
	// the page size is a power of two: clearing the low bits gives the page start
	uint32_t start = address & ~(write_page_size - 1U);
	uint32_t offset;

	if (!page_open || start != page_start){
		if (page_open){
			if (start < page_start)
				return USB_HEX_ERROR_ORDER;
			if (write_page() != PDI_RESULT_OK)
				return USB_HEX_ERROR_WRITE;
		}
		if (start < next_page_minimum)
			return USB_HEX_ERROR_ORDER;		// this page was written already
		open_page(start);
	}

	offset = address - start;
	page_buffer[offset] = value;
	// mark the byte as loaded: byte offset / 8 in the bit field, bit offset % 8
	page_loaded[offset / BITS_PER_BYTE] |= (uint8_t)(1U << (offset & BIT_INDEX_MASK));
	return USB_HEX_OK;
}
//----------------------------------------------------------------------------------
/// @brief starts a new page: buffer erased (0xFF), no byte loaded
static void open_page(uint32_t start)
{
	memset(page_buffer, BYTE_VALUE_MAX, write_page_size);
	memset(page_loaded, 0, sizeof(page_loaded));
	page_start = start;
	page_open = true;
}
//----------------------------------------------------------------------------------
/// @brief erases the target's page buffer, loads the page and writes it
static NvmResult write_page(void)
{
	uint32_t page_address = write_space->base + page_start;
	NvmResult result;

	page_open = false;
	next_page_minimum = page_start + write_page_size;

	result = nvm_execute(write_space->erase_buffer_command);
	if (result != PDI_RESULT_OK)
		return result;

	if (write_space->full_page){
		result = nvm_load_buffer(write_space->load_command, page_address, page_buffer, (uint16_t)write_page_size);
	}
	else {
		// load only the runs of bytes that came from the file, the others keep their value
		uint32_t offset = 0;
		while (offset < write_page_size && result == PDI_RESULT_OK){
			uint32_t run_start;
			// a byte is loaded if its bit in page_loaded is set
			while (offset < write_page_size
					&& !(page_loaded[offset / BITS_PER_BYTE] & (1U << (offset & BIT_INDEX_MASK))))
				offset++;
			run_start = offset;
			while (offset < write_page_size
					&& (page_loaded[offset / BITS_PER_BYTE] & (1U << (offset & BIT_INDEX_MASK))))
				offset++;
			if (offset > run_start)
				result = nvm_load_buffer(write_space->load_command, page_address + run_start,
						&page_buffer[run_start], (uint16_t)(offset - run_start));
		}
	}
	if (result != PDI_RESULT_OK)
		return result;

	return nvm_trigger(write_space->write_command, page_address);
}
//----------------------------------------------------------------------------------
/// @brief ends a write session and the PDI connection
static void disconnect(void)
{
	nvm_close();
	page_open = false;
	state = STATE_IDLE;
}
//----------------------------------------------------------------------------------
/// @brief ERR:TIMEOUT for a busy NVM controller, ERR:PDI for a PDI error
static void reply_nvm_error(NvmResult result)
{
	if (result == NVM_RESULT_TIMEOUT)
		reply_text(ERROR_TIMEOUT);
	else
		reply_text(ERROR_PDI);
}
//----------------------------------------------------------------------------------
/// @brief memory space by name, 0 if unknown
static const MemorySpace* find_space(const char* name)
{
	for (uint8_t index = 0; index < SPACE_COUNT; index++){
		if (same_text(name, SPACES[index].name))
			return &SPACES[index];
	}
	return 0;
}
//----------------------------------------------------------------------------------
/// @brief decimal number, or hexadecimal with the prefix 0x
/// @return false: empty, no valid digit or more than 32 bit
static bool parse_number(const char* text, uint32_t* value)
{
	uint32_t base = DECIMAL_BASE;
	uint32_t result = 0;

	if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X')){
		base = HEXADECIMAL_BASE;
		text += HEX_PREFIX_LENGTH;
	}
	if (*text == '\0')
		return false;

	while (*text){
		int digit = hex_digit(*text++);
		if (digit < 0 || (uint32_t)digit >= base)
			return false;
		// result * base + digit must stay below 2^32
		if (result > (UINT32_MAX - (uint32_t)digit) / base)
			return false;
		result = result * base + (uint32_t)digit;
	}
	*value = result;
	return true;
}
//----------------------------------------------------------------------------------
/// @brief compares two strings without case
static bool same_text(const char* first, const char* second)
{
	while (*first && *second){
		char first_lower = *first;
		char second_lower = *second;
		// 'A' ... 'Z' to 'a' ... 'z'
		if (first_lower >= 'A' && first_lower <= 'Z')
			first_lower += 'a' - 'A';
		if (second_lower >= 'A' && second_lower <= 'Z')
			second_lower += 'a' - 'A';
		if (first_lower != second_lower)
			return false;
		first++;
		second++;
	}
	return *first == *second;
}
//----------------------------------------------------------------------------------
/// @brief value of one hex digit
/// @return 0 ... 15, -1 if character is no hex digit
static int hex_digit(char character)
{
	if (character >= '0' && character <= '9')
		return character - '0';
	if (character >= 'A' && character <= 'F')
		return character - 'A' + DECIMAL_DIGIT_COUNT;
	if (character >= 'a' && character <= 'f')
		return character - 'a' + DECIMAL_DIGIT_COUNT;
	return -1;
}
//----------------------------------------------------------------------------------
/// @brief sets the reply to text plus "\n"
static void reply_text(const char* text)
{
	reply_length = 0;
	reply_append(text);
	reply_finish();
}
//----------------------------------------------------------------------------------
/// @brief starts a reply with data: "OK:", finished by reply_finish()
static void reply_start_data(void)
{
	reply_length = 0;
	reply_append(REPLY_DATA);
}
//----------------------------------------------------------------------------------
/// @brief appends text to the reply, cut at REPLY_MAX
static void reply_append(const char* text)
{
	// keep room for "\n" and '\0'
	while (*text && reply_length < REPLY_MAX - 2)
		reply[reply_length++] = *text++;
	reply[reply_length] = '\0';
}
//----------------------------------------------------------------------------------
/// @brief appends value as upper case hex digits
static void reply_append_hex(uint32_t value, uint8_t digits)
{
	static const char HEX_CHARACTERS[] = "0123456789ABCDEF";
	char text[CLOCK_DIGITS + 1];

	// lowest nibble to the last position, then shift the next one down
	for (int index = digits - 1; index >= 0; index--){
		text[index] = HEX_CHARACTERS[value & DIGIT_MASK];
		value >>= BITS_PER_DIGIT;
	}
	text[digits] = '\0';
	reply_append(text);
}
//----------------------------------------------------------------------------------
/// @brief ends the reply line with "\n"
static void reply_finish(void)
{
	reply[reply_length++] = '\n';
	reply[reply_length] = '\0';
}
