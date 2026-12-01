/*
 * pdi.c
 *
 *  AVR XMEGA PDI link layer on USART1, see pdi.h
 */

#include "pdi.h"
#include "usart.h"
#include "main.h"

#define BITS_PER_BYTE			8U
#define BYTE_MASK				0xFFU
#define IDLE_BYTE				0xFFU
#define ALL_ONES				0xFFFFFFFFUL
#define BITS_PER_WORD			32U

// PDI frame layout in the bit stream, bit 0 is sent first
#define FRAME_DATA_SHIFT		1U		// bit 0 is the start bit (0)
#define FRAME_PARITY_SHIFT		9U
#define FRAME_STOP_SHIFT		10U
#define FRAME_STOP_BITS			3U		// two stop bits, both 1
#define FRAME_BITS				12U
#define BREAK_COUNT				2U		// BREAK characters sent to resynchronise
#define DIRECTION_CHANGE_IDLE_BITS	2U	// idle bits after receiving, at least 1 required

// instruction opcodes, bits 7 ... 5
#define OPCODE_LDS				0x00U
#define OPCODE_LD				0x20U
#define OPCODE_STS				0x40U
#define OPCODE_ST				0x60U
#define OPCODE_LDCS				0x80U
#define OPCODE_REPEAT			0xA0U
#define OPCODE_STCS				0xC0U
#define OPCODE_KEY				0xE0U

#define OPCODE_FIELD_SHIFT		2U		// address size (LDS / STS) or pointer mode (LD / ST)
#define SIZE_1_BYTE				0U		// address / data size field values
#define SIZE_4_BYTES			3U
#define POINTER_INDIRECT		0U		// *(ptr)
#define POINTER_INCREMENT		1U		// *(ptr++)
#define POINTER_DIRECT			2U		// ptr
#define ADDRESS_BYTES			4U

#define ENABLE_DATA_HIGH_US		10U		// > external reset pulse width, < 100 us before the first clock
#define ENABLE_IDLE_BITS		24U		// at least 16 idle bits enable the PDI
#define MICROSECONDS_PER_SECOND	1000000UL

//---------------------Private Variable Declarations--------------------------------

static uint32_t transmit_bits = 0;			// bits not sent yet, LSB is sent first
static uint8_t transmit_bit_count = 0;
static bool transmit_collision = false;		// RX read a level different from the one sent

static uint8_t receive_bits = 0;			// bits shifted in but not used yet, LSB first
static uint8_t receive_bit_count = 0;

static bool enabled = false;
static bool background_idle = false;		// USART1 interrupt sends the idle bytes

//---------------------Private Function Declarations--------------------------------

static void stop_background_idle(void);
static void queue_bits(uint32_t bits, uint8_t count);
static void queue_idle(uint8_t count);
static uint8_t next_bit(void);
static PdiResult receive_frame(uint8_t* value);
static void delay_microseconds(uint32_t microseconds);

//----------------------------------------------------------------------------------
/// @brief enables the DWT cycle counter for the microsecond delay of pdi_enable()
void pdi_init(void)
{
	CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
	DWT->CYCCNT = 0;
	DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}
//----------------------------------------------------------------------------------
/// @brief attaches the pins and enables the PDI of the target
///
/// PDI_DATA high for ENABLE_DATA_HIGH_US (10 us) disables the RESET function of the target,
/// then at least 16 idle bits within 100 us enable the PDI
/// @param clock  PDI_CLK in Hz
void pdi_enable(uint32_t clock)
{
	transmit_bits = 0;
	transmit_bit_count = 0;
	transmit_collision = false;

	usart1_set_baudrate(clock);
	usart1_attach();					// PDI_CLK and PDI_DATA high
	delay_microseconds(ENABLE_DATA_HIGH_US);
	queue_idle(ENABLE_IDLE_BITS);
	(void)pdi_flush();
	enabled = true;
}
//----------------------------------------------------------------------------------
/// @brief sends the pending bits and releases the pins, the target disables its PDI
/// 		after about 100 us without clock
void pdi_disable(void)
{
	stop_background_idle();
	(void)pdi_flush();
	usart1_release();
	enabled = false;
}
//----------------------------------------------------------------------------------
/// @brief true between pdi_enable() and pdi_disable()
bool pdi_is_enabled(void)
{
	return enabled;
}
//----------------------------------------------------------------------------------
/// @brief hands PDI_CLK over to the USART1 interrupt (idle bits) until the next transfer
///
/// call after every PDI operation: the CPU may then be busy for a long time (USB, HEX
/// parsing) without stopping the clock; below about 10 kHz the target disables its PDI
void pdi_idle_in_background(void)
{
	if (!enabled || background_idle)
		return;
	(void)pdi_flush();
	usart1_idle_start();
	background_idle = true;
}
//----------------------------------------------------------------------------------
/// @brief appends one frame to the bit stream, full bytes are sent at once
void pdi_send_byte(uint8_t value)
{
	uint32_t parity = 0;
	uint32_t frame;

	// even parity: the parity bit makes the number of ones in data + parity even
	for (uint8_t bit = 0; bit < BITS_PER_BYTE; bit++)
		parity ^= (value >> bit) & 1U;

	// start bit 0 at bit 0, then data, parity and the two stop bits
	frame = ((uint32_t)value << FRAME_DATA_SHIFT)
			| (parity << FRAME_PARITY_SHIFT)
			| (FRAME_STOP_BITS << FRAME_STOP_SHIFT);
	queue_bits(frame, FRAME_BITS);
}
//----------------------------------------------------------------------------------
/// @brief appends a value of 1 ... 4 bytes, LSB first (addresses, REPEAT counts)
void pdi_send_value(uint32_t value, uint8_t byte_count)
{
	for (uint8_t index = 0; index < byte_count; index++){
		pdi_send_byte((uint8_t)(value & BYTE_MASK));
		value >>= BITS_PER_BYTE;		// next byte to the bottom
	}
}
//----------------------------------------------------------------------------------
/// @brief appends two BREAK characters, the target aborts the current instruction
void pdi_send_break(void)
{
	for (uint8_t index = 0; index < BREAK_COUNT; index++)
		queue_bits(0, FRAME_BITS);		// BREAK: a whole frame of zeros
}
//----------------------------------------------------------------------------------
/// @brief pads the bit stream with idle bits to a full byte and sends it
/// @return PDI_RESULT_COLLISION if PDI_DATA differed from a sent level since the last call
PdiResult pdi_flush(void)
{
	PdiResult result = PDI_RESULT_OK;

	stop_background_idle();
	if (transmit_bit_count > 0)
		queue_idle(BITS_PER_BYTE - transmit_bit_count);	// fill up the last byte
	if (transmit_collision)
		result = PDI_RESULT_COLLISION;
	transmit_collision = false;
	return result;
}
//----------------------------------------------------------------------------------
/// @brief sends the pending bits, releases PDI_DATA and receives frames from the target
///
/// on an error two BREAK characters bring the target back to the instruction state
/// @param buffer  received bytes
/// @param length  number of frames expected
/// @return PDI_RESULT_OK or the first error
PdiResult pdi_receive_bytes(uint8_t* buffer, uint16_t length)
{
	PdiResult result = pdi_flush();

	usart1_drive(false);
	receive_bit_count = 0;
	for (uint16_t index = 0; index < length; index++){
		PdiResult frame_result = receive_frame(&buffer[index]);
		if (frame_result != PDI_RESULT_OK){
			result = frame_result;
			break;
		}
	}
	usart1_drive(true);
	// RX to TX: at least one idle bit before the next start bit (XMEGA A manual 29.3.7)
	queue_idle(DIRECTION_CHANGE_IDLE_BITS);

	if (result != PDI_RESULT_OK){
		pdi_send_break();
		(void)pdi_flush();
	}
	return result;
}
//----------------------------------------------------------------------------------
/// @brief STCS: writes a PDI control register
void pdi_store_control(uint8_t control_register, uint8_t value)
{
	pdi_send_byte(OPCODE_STCS | control_register);
	pdi_send_byte(value);
}
//----------------------------------------------------------------------------------
/// @brief LDCS: reads a PDI control register
PdiResult pdi_load_control(uint8_t control_register, uint8_t* value)
{
	pdi_send_byte(OPCODE_LDCS | control_register);
	return pdi_receive_bytes(value, 1);
}
//----------------------------------------------------------------------------------
/// @brief KEY: sends the instruction and PDI_KEY_LENGTH key bytes in the given order
void pdi_send_key(const uint8_t* key)
{
	pdi_send_byte(OPCODE_KEY);
	for (uint8_t index = 0; index < PDI_KEY_LENGTH; index++)
		pdi_send_byte(key[index]);
}
//----------------------------------------------------------------------------------
/// @brief STS: writes one byte, 32 bit address
void pdi_store_direct(uint32_t address, uint8_t value)
{
	pdi_send_byte(OPCODE_STS | (SIZE_4_BYTES << OPCODE_FIELD_SHIFT) | SIZE_1_BYTE);
	pdi_send_value(address, ADDRESS_BYTES);
	pdi_send_byte(value);
}
//----------------------------------------------------------------------------------
/// @brief ST ptr: loads the pointer register with a 32 bit address
void pdi_set_pointer(uint32_t address)
{
	pdi_send_byte(OPCODE_ST | (POINTER_DIRECT << OPCODE_FIELD_SHIFT) | SIZE_4_BYTES);
	pdi_send_value(address, ADDRESS_BYTES);
}
//----------------------------------------------------------------------------------
/// @brief REPEAT (if length > 1) and ST *(ptr++): writes length bytes from the pointer on
void pdi_store_indirect(const uint8_t* data, uint16_t length)
{
	if (length == 0)
		return;
	if (length > 1){
		// REPEAT n: the next instruction runs n + 1 times, its opcode is sent once
		pdi_send_byte(OPCODE_REPEAT | SIZE_4_BYTES);
		pdi_send_value(length - 1U, ADDRESS_BYTES);
	}
	pdi_send_byte(OPCODE_ST | (POINTER_INCREMENT << OPCODE_FIELD_SHIFT) | SIZE_1_BYTE);
	for (uint16_t index = 0; index < length; index++)
		pdi_send_byte(data[index]);
}
//----------------------------------------------------------------------------------
/// @brief REPEAT (if length > 1) and LD *(ptr) / LD *(ptr++): reads length bytes
///
/// @param increment  true: post increment, false: the same address every time
PdiResult pdi_load_indirect(uint8_t* buffer, uint16_t length, bool increment)
{
	uint8_t pointer_mode = POINTER_INDIRECT;

	if (length == 0)
		return PDI_RESULT_OK;
	if (increment)
		pointer_mode = POINTER_INCREMENT;
	if (length > 1){
		// REPEAT n: the next instruction runs n + 1 times
		pdi_send_byte(OPCODE_REPEAT | SIZE_4_BYTES);
		pdi_send_value(length - 1U, ADDRESS_BYTES);
	}
	pdi_send_byte(OPCODE_LD | (pointer_mode << OPCODE_FIELD_SHIFT) | SIZE_1_BYTE);
	return pdi_receive_bytes(buffer, length);
}
//----------------------------------------------------------------------------------
/// @brief takes PDI_CLK back from the USART1 interrupt before a transfer
static void stop_background_idle(void)
{
	if (!background_idle)
		return;
	usart1_idle_stop();
	background_idle = false;
}
//----------------------------------------------------------------------------------
/// @brief appends up to 24 bits to the stream, every full byte is sent immediately
///
/// @param bits   bits to send, bit 0 first
/// @param count  number of valid bits in bits
static void queue_bits(uint32_t bits, uint8_t count)
{
	stop_background_idle();
	// the new bits go above the pending ones (fewer than 8 are pending)
	transmit_bits |= bits << transmit_bit_count;
	transmit_bit_count += count;

	while (transmit_bit_count >= BITS_PER_BYTE){
		uint8_t sent = (uint8_t)(transmit_bits & BYTE_MASK);
		// RX sits on PDI_DATA, TX drives it through the 330R: another level means the
		// target drove the line at the same time
		if (usart1_transfer(sent) != sent)
			transmit_collision = true;
		transmit_bits >>= BITS_PER_BYTE;
		transmit_bit_count -= BITS_PER_BYTE;
	}
}
//----------------------------------------------------------------------------------
/// @brief appends count idle bits (1)
static void queue_idle(uint8_t count)
{
	// mask with the lowest count bits set, a shift by 32 would be undefined
	uint32_t ones = ALL_ONES;
	if (count < BITS_PER_WORD)
		ones = (1UL << count) - 1U;
	queue_bits(ones, count);
}
//----------------------------------------------------------------------------------
/// @brief next received bit, shifts in a new byte (sends 0xFF) when all bits are used
static uint8_t next_bit(void)
{
	uint8_t bit;

	if (receive_bit_count == 0){
		receive_bits = usart1_transfer(IDLE_BYTE);
		receive_bit_count = BITS_PER_BYTE;
	}
	bit = receive_bits & 1U;		// LSB was received first
	receive_bits >>= 1;
	receive_bit_count--;
	return bit;
}
//----------------------------------------------------------------------------------
/// @brief searches the start bit, reads data, parity and stop bits of one frame
///
/// @param value  received data byte
/// @return PDI_RESULT_OK, PDI_RESULT_NO_RESPONSE or PDI_RESULT_FRAME_ERROR
static PdiResult receive_frame(uint8_t* value)
{
	uint16_t idle_bits = 0;
	uint8_t data = 0;
	uint8_t parity = 0;
	uint8_t stop_bits;

	// idle bits (guard time, gaps between frames) until the start bit 0
	while (next_bit() != 0){
		idle_bits++;
		if (idle_bits > PDI_RESPONSE_TIMEOUT_BITS)
			return PDI_RESULT_NO_RESPONSE;
	}

	for (uint8_t bit = 0; bit < BITS_PER_BYTE; bit++){
		uint8_t level = next_bit();
		data |= (uint8_t)(level << bit);	// LSB first
		parity ^= level;					// running XOR = parity of the data bits
	}
	parity ^= next_bit();					// even parity: XOR over data and parity bit is 0
	// two separate statements: the order of the two reads must be fixed
	stop_bits = next_bit();
	stop_bits |= (uint8_t)(next_bit() << 1);

	*value = data;
	if (parity != 0 || stop_bits != FRAME_STOP_BITS)
		return PDI_RESULT_FRAME_ERROR;
	return PDI_RESULT_OK;
}
//----------------------------------------------------------------------------------
/// @brief busy wait with the DWT cycle counter
static void delay_microseconds(uint32_t microseconds)
{
	uint32_t cycles = microseconds * (SystemCoreClock / MICROSECONDS_PER_SECOND);
	uint32_t start = DWT->CYCCNT;

	// unsigned subtraction stays correct when the counter wraps around
	while (DWT->CYCCNT - start < cycles)
		;
}
