/*
 * usart.h
 *
 *  USART1 in synchronous master mode, used to emulate the AVR XMEGA PDI interface
 *
 *  PA8  USART1_CK  ---------------------> PDI_CLK  (XMEGA RESET pin)
 *  PA9  USART1_TX  --[ 330R ]--+
 *  PA10 USART1_RX  ------------+--------> PDI_DATA
 *
 *  RX sits directly on PDI_DATA and reads the real line level; the 330R limits the
 *  current when TX and the target drive against each other (AVR1612 / LUFA XPROG)
 *
 *  frame:  8 data bits, no parity, 1 stop bit, LSB first, clock for the last data bit
 *          (LBCL); the USART sends no CK pulses for start and stop bit, so the target
 *          sees a continuous bit stream of 8 clocked bits per byte; the PDI frame
 *          (start, 8 data, even parity, 2 stop) has to be packed in software
 *  clock:  CPOL = 1 (CK idles high, RESET released), CPHA = 1: TX changes on the
 *          falling edge, RX is sampled on the rising edge
 *  speed:  f_PCLK2 / 16 at most (90 MHz / 16 = 5.625 MHz)
 *
 *  the receiver is clocked by the transmitter: every byte sent shifts one byte in;
 *  to read the target, release PDI_DATA (usart1_drive(false)) and send 0xFF
 */

#ifndef __USART_H__
#define __USART_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"
#include <stdbool.h>

#define USART1_DEFAULT_BAUDRATE		1000000UL	// PDI_CLK in Hz after MX_USART1_Init()

/// @brief USART1 synchronous master: CK PA8, TX PA9, RX PA10, 8N1, CPOL = 1, CPHA = 1,
/// 		clock for the last data bit, USART1_DEFAULT_BAUDRATE
/// 		the pins stay released (inputs) until usart1_attach()
void MX_USART1_Init(void);

/// @brief connects CK, TX and RX to the USART
/// 		PDI_CLK and PDI_DATA are driven high (clock idle, data idle) from now on
void usart1_attach(void);

/// @brief waits for the last bit, then switches CK, TX and RX to inputs without pull
/// 		the target's own pull resistors define RESET and PDI_DATA again
void usart1_release(void);

/// @brief sets the PDI_CLK frequency, limited to f_PCLK2 / 16
///
/// @param baudrate  clock in Hz
void usart1_set_baudrate(uint32_t baudrate);

/// @brief PDI_CLK frequency actually set
/// @return clock in Hz (f_PCLK2 / BRR)
uint32_t usart1_get_baudrate(void);

/// @brief connects or releases PDI_DATA
///
/// waits until the last bit has left the shift register, then switches PA9 between the
/// USART (drive the line) and input (the target drives the line, RX reads it)
/// @param on  true: the programmer drives PDI_DATA
void usart1_drive(bool on);

/// @brief sends one byte and returns the byte shifted in at the same time
///
/// @param data  byte to send, LSB first
/// @return      level of PDI_DATA at the 8 rising edges, LSB first
uint8_t usart1_transfer(uint8_t data);

/// @brief sends bytes, the echo is discarded
void usart1_write(const uint8_t* data, uint16_t length);

/// @brief reads bytes: sends 0xFF and stores what is shifted in
/// 		call usart1_drive(false) first, otherwise the own TX level is read
void usart1_read(uint8_t* data, uint16_t length);

/// @brief starts sending idle bytes (0xFF) from the USART1 interrupt, so PDI_CLK keeps
/// 		running while the CPU does other work; stop with usart1_idle_stop()
void usart1_idle_start(void);

/// @brief stops the idle bytes, waits for the last one and discards the received bytes
void usart1_idle_stop(void);

/// @brief USART1 interrupt: TXE while idle bytes are enabled, sends the next one
void USART1_IRQHandler(void);

/// @brief waits until the transmission is complete (TC)
void usart1_wait_idle(void);

#ifdef __cplusplus
}
#endif

#endif /* __USART_H__ */
