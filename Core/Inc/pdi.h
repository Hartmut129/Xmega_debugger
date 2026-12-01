/*
 * pdi.h
 *
 *  AVR XMEGA PDI (Program and Debug Interface) link layer on USART1, see usart.h
 *
 *  PDI frame:  start bit (0), 8 data bits LSB first, even parity, 2 stop bits (1) = 12 bits
 *              idle = 1, BREAK = 12 bits 0
 *  The USART only clocks its 8 data bits, so the 12 bit PDI frames are packed into a
 *  continuous bit stream that the USART sends 8 bits at a time. Receiving shifts in
 *  8 bits per 0xFF sent and searches the start bit of every frame.
 *
 *  Direction change: after an instruction that expects data (LDS, LD, LDCS) the programmer
 *  releases PDI_DATA, the target answers after the guard time (128 idle bits after enable,
 *  set to 32 by xmega_nvm). The programmer keeps clocking all the time while enabled:
 *  below about 10 kHz on PDI_CLK the target disables the PDI: between transfers the
 *  USART1 interrupt sends the idle bits (pdi_idle_in_background()).
 */

#ifndef INC_PDI_H_
#define INC_PDI_H_

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>

#define PDI_RESULT_OK			0
#define PDI_RESULT_NO_RESPONSE	(-1)	// no start bit within PDI_RESPONSE_TIMEOUT_BITS
#define PDI_RESULT_FRAME_ERROR	(-2)	// wrong parity or stop bit in a received frame
#define PDI_RESULT_COLLISION	(-3)	// PDI_DATA differed from the level sent

typedef int8_t PdiResult;

#define PDI_RESPONSE_TIMEOUT_BITS	512		// idle bits accepted before the start bit (guard time <= 128)

// PDI control / status registers (LDCS / STCS)
#define PDI_REGISTER_STATUS		0
#define PDI_REGISTER_RESET		1
#define PDI_REGISTER_CONTROL	2

#define PDI_KEY_LENGTH			8		// bytes of a KEY instruction

/// @brief enables the DWT cycle counter for the microsecond delay of pdi_enable()
void pdi_init(void);

/// @brief attaches the pins and enables the PDI of the target
///
/// PDI_DATA high for ENABLE_DATA_HIGH_US (10 us) disables the RESET function of the target,
/// then at least 16 idle bits within 100 us enable the PDI
/// @param clock  PDI_CLK in Hz
void pdi_enable(uint32_t clock);

/// @brief sends the pending bits and releases the pins, the target disables its PDI
/// 		after about 100 us without clock
void pdi_disable(void);

/// @brief true between pdi_enable() and pdi_disable()
bool pdi_is_enabled(void);

/// @brief hands PDI_CLK over to the USART1 interrupt (idle bits) until the next transfer
///
/// call after every PDI operation: the CPU may then be busy for a long time (USB, HEX
/// parsing) without stopping the clock; below about 10 kHz the target disables its PDI
void pdi_idle_in_background(void);

/// @brief appends one frame to the bit stream, full bytes are sent at once
void pdi_send_byte(uint8_t value);

/// @brief appends a value of 1 ... 4 bytes, LSB first (addresses, REPEAT counts)
void pdi_send_value(uint32_t value, uint8_t byte_count);

/// @brief appends two BREAK characters, the target aborts the current instruction
void pdi_send_break(void);

/// @brief pads the bit stream with idle bits to a full byte and sends it
/// @return PDI_RESULT_COLLISION if PDI_DATA differed from a sent level since the last call
PdiResult pdi_flush(void);

/// @brief sends the pending bits, releases PDI_DATA and receives frames from the target
///
/// on an error two BREAK characters bring the target back to the instruction state
/// @param buffer  received bytes
/// @param length  number of frames expected
/// @return PDI_RESULT_OK or the first error
PdiResult pdi_receive_bytes(uint8_t* buffer, uint16_t length);

/// @brief STCS: writes a PDI control register
void pdi_store_control(uint8_t control_register, uint8_t value);

/// @brief LDCS: reads a PDI control register
PdiResult pdi_load_control(uint8_t control_register, uint8_t* value);

/// @brief KEY: sends the instruction and PDI_KEY_LENGTH key bytes in the given order
void pdi_send_key(const uint8_t* key);

/// @brief STS: writes one byte, 32 bit address
void pdi_store_direct(uint32_t address, uint8_t value);

/// @brief ST ptr: loads the pointer register with a 32 bit address
void pdi_set_pointer(uint32_t address);

/// @brief REPEAT (if length > 1) and ST *(ptr++): writes length bytes from the pointer on
void pdi_store_indirect(const uint8_t* data, uint16_t length);

/// @brief REPEAT (if length > 1) and LD *(ptr) / LD *(ptr++): reads length bytes
///
/// @param increment  true: post increment, false: the same address every time
PdiResult pdi_load_indirect(uint8_t* buffer, uint16_t length, bool increment);

#ifdef __cplusplus
}
#endif

#endif /* INC_PDI_H_ */
