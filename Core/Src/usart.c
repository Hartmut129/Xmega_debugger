/*
 * usart.c
 *
 *  USART1 in synchronous master mode (PDI emulation), register level, see usart.h
 */

#include "usart.h"

#define PIN_MODE_INPUT			0U		// GPIO MODER field values
#define PIN_MODE_ALTERNATE		2U
#define PIN_MODE_BITS			2U		// MODER bits per pin
#define PIN_MODE_FIELD_MASK		3U
#define UART1_TX_PIN_NUMBER		9U		// PA9, position of UART1_TX_Pin

#define DIVIDER_MIN				16U		// BRR mantissa >= 1 (OVER8 = 0: 4 fraction bits)
#define DIVIDER_MAX				0xFFFFU	// BRR is 16 bit
#define BAUDRATE_MIN			1U
#define ROUNDING_DIVISOR		2U		// add half the divisor to round to the nearest value
#define READ_DUMMY				0xFF	// sent while reading: PDI idle bits
#define USART1_IRQ_PRIORITY		0		// idle bytes must not wait behind other interrupts

//---------------------Private Function Declarations--------------------------------

static void pin_mode(uint32_t pin_number, uint32_t mode);

//----------------------------------------------------------------------------------
/// @brief USART1 synchronous master: CK PA8, TX PA9, RX PA10, 8N1, CPOL = 1, CPHA = 1,
/// 		clock for the last data bit, USART1_DEFAULT_BAUDRATE
/// 		the pins stay released (inputs) until usart1_attach()
void MX_USART1_Init(void)
{
	__HAL_RCC_USART1_CLK_ENABLE();
	__HAL_RCC_GPIOA_CLK_ENABLE();

	USART1->CR1 = 0;			// disabled while configuring
	usart1_release();

	// synchronous mode: LINEN, SCEN, HDSEL and IREN must be 0
	USART1->CR3 = 0;
	USART1->CR2 = USART_CR2_CLKEN | USART_CR2_CPOL | USART_CR2_CPHA | USART_CR2_LBCL;	// STOP = 00: 1 stop bit
	usart1_set_baudrate(USART1_DEFAULT_BAUDRATE);
	USART1->CR1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE;	// M = 0, PCE = 0, OVER8 = 0

	// idle bytes from the interrupt (usart1_idle_start), same priority as the USB
	HAL_NVIC_SetPriority(USART1_IRQn, USART1_IRQ_PRIORITY, 0);
	HAL_NVIC_EnableIRQ(USART1_IRQn);
}
//----------------------------------------------------------------------------------
/// @brief connects CK, TX and RX to the USART
/// 		PDI_CLK and PDI_DATA are driven high (clock idle, data idle) from now on
void usart1_attach(void)
{
	GPIO_InitTypeDef GPIO_InitStruct = {0};

	// CK and TX push pull; RX WITHOUT pull resistor: the XMEGA drives a bit only when it
	// changes and then holds it with a weak bus keeper, a pull resistor would override
	// the keeper and the XMEGA reports a collision (XMEGA A manual 29.3.8)
	GPIO_InitStruct.Pin = UART1_CK_Pin | UART1_TX_Pin | UART1_RX_Pin;
	GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
	GPIO_InitStruct.Pull = GPIO_NOPULL;
	GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
	GPIO_InitStruct.Alternate = GPIO_AF7_USART1;
	HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);
}
//----------------------------------------------------------------------------------
/// @brief waits for the last bit, then switches CK, TX and RX to inputs without pull
/// 		the target's own pull resistors define RESET and PDI_DATA again
void usart1_release(void)
{
	GPIO_InitTypeDef GPIO_InitStruct = {0};

	usart1_wait_idle();
	GPIO_InitStruct.Pin = UART1_CK_Pin | UART1_TX_Pin | UART1_RX_Pin;
	GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
	GPIO_InitStruct.Pull = GPIO_NOPULL;
	HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);
}
//----------------------------------------------------------------------------------
/// @brief sets the PDI_CLK frequency, limited to f_PCLK2 / 16
///
/// @param baudrate  clock in Hz
void usart1_set_baudrate(uint32_t baudrate)
{
	uint32_t bus_clock = HAL_RCC_GetPCLK2Freq();
	uint32_t divider;

	if (baudrate < BAUDRATE_MIN)
		baudrate = BAUDRATE_MIN;
	// OVER8 = 0: BRR = f_PCLK / baudrate, adding half the baudrate rounds to the nearest value
	divider = (bus_clock + baudrate / ROUNDING_DIVISOR) / baudrate;
	if (divider < DIVIDER_MIN)
		divider = DIVIDER_MIN;
	if (divider > DIVIDER_MAX)
		divider = DIVIDER_MAX;

	usart1_wait_idle();
	USART1->BRR = divider;
}
//----------------------------------------------------------------------------------
/// @brief PDI_CLK frequency actually set
/// @return clock in Hz (f_PCLK2 / BRR)
uint32_t usart1_get_baudrate(void)
{
	return HAL_RCC_GetPCLK2Freq() / USART1->BRR;
}
//----------------------------------------------------------------------------------
/// @brief connects or releases PDI_DATA
///
/// waits until the last bit has left the shift register, then switches PA9 between the
/// USART (drive the line) and input (the target drives the line, RX reads it)
/// @param on  true: the programmer drives PDI_DATA
void usart1_drive(bool on)
{
	usart1_wait_idle();
	if (on)
		pin_mode(UART1_TX_PIN_NUMBER, PIN_MODE_ALTERNATE);
	else
		pin_mode(UART1_TX_PIN_NUMBER, PIN_MODE_INPUT);
}
//----------------------------------------------------------------------------------
/// @brief sends one byte and returns the byte shifted in at the same time
///
/// @param data  byte to send, LSB first
/// @return      level of PDI_DATA at the 8 rising edges, LSB first
uint8_t usart1_transfer(uint8_t data)
{
	while (!(USART1->SR & USART_SR_TXE))
		;
	USART1->DR = data;
	while (!(USART1->SR & USART_SR_RXNE))
		;
	return (uint8_t)USART1->DR;
}
//----------------------------------------------------------------------------------
/// @brief sends bytes, the echo is discarded
void usart1_write(const uint8_t* data, uint16_t length)
{
	while (length--)
		(void)usart1_transfer(*data++);
}
//----------------------------------------------------------------------------------
/// @brief reads bytes: sends 0xFF and stores what is shifted in
/// 		call usart1_drive(false) first, otherwise the own TX level is read
void usart1_read(uint8_t* data, uint16_t length)
{
	while (length--)
		*data++ = usart1_transfer(READ_DUMMY);
}
//----------------------------------------------------------------------------------
/// @brief starts sending idle bytes (0xFF) from the USART1 interrupt, so PDI_CLK keeps
/// 		running while the CPU does other work; stop with usart1_idle_stop()
void usart1_idle_start(void)
{
	USART1->CR1 |= USART_CR1_TXEIE;
}
//----------------------------------------------------------------------------------
/// @brief stops the idle bytes, waits for the last one and discards the received bytes
void usart1_idle_stop(void)
{
	USART1->CR1 &= ~USART_CR1_TXEIE;
	usart1_wait_idle();
	// reading SR, then DR clears RXNE and an overrun
	while (USART1->SR & (USART_SR_RXNE | USART_SR_ORE))
		(void)USART1->DR;
}
//----------------------------------------------------------------------------------
/// @brief USART1 interrupt: TXE while idle bytes are enabled, sends the next one
void USART1_IRQHandler(void)
{
	uint32_t status = USART1->SR;

	if (status & USART_SR_RXNE)
		(void)USART1->DR;					// echo of an idle byte, not needed
	if ((USART1->CR1 & USART_CR1_TXEIE) && (status & USART_SR_TXE))
		USART1->DR = READ_DUMMY;
}
//----------------------------------------------------------------------------------
/// @brief waits until the transmission is complete (TC)
void usart1_wait_idle(void)
{
	if (!(USART1->CR1 & USART_CR1_UE))
		return;
	while (!(USART1->SR & USART_SR_TC))
		;
}
//----------------------------------------------------------------------------------
/// @brief sets the MODER field of one GPIOA pin
static void pin_mode(uint32_t pin_number, uint32_t mode)
{
	uint32_t shift = pin_number * PIN_MODE_BITS;	// each pin has a 2 bit field
	uint32_t mode_register = GPIOA->MODER;

	// clear the field of this pin, then set the new mode
	mode_register &= ~(PIN_MODE_FIELD_MASK << shift);
	mode_register |= mode << shift;
	GPIOA->MODER = mode_register;
}
