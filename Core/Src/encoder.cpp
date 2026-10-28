/*
 * encoder.cpp
 *
 *  Created on: Oct 22, 2026
 *      Author: Hartmut
 */

#include "encoder.hpp"
#include "main.h"

#define ENC_DEBOUNCE_SAMPLES	3		// 1 ms samples a new level must be stable
#define ENC_STEPS_PER_DETENT	4		// Gray code steps per detent (one full quadrature cycle)

// count direction for (previous state << 2 | new state), state = ChanA << 1 | ChanB
// up:   00 -> 10 -> 11 -> 01 -> 00  (ChanA rises while ChanB is low)
// down: 00 -> 01 -> 11 -> 10 -> 00
// no change and invalid jumps (both channels changed) count 0
static const int8_t quadrature_table[16] = {
	 0, -1, +1,  0,		// from 00
	+1,  0,  0, -1,		// from 01
	-1,  0,  0, +1,		// from 10
	 0, +1, -1,  0		// from 11
};

//-----------------------------------------------------------------------------------------
/**
 * @brief initialises position to 0, SW6 is active low (external pull-up)
 *
 */
Roatry_Encoder::Roatry_Encoder() : button(SW6_GPIO_Port, SW6_Pin, GPIO_PIN_RESET){
	count = 0;
	last_count = 0;
	for (uint8_t i = 0; i < 2; i++){
		raw_level[i] = 0;
		stable_level[i] = 0;
		stable_samples[i] = 0;
	}
	state = 0;
	steps = 0;
	running = false;
	count_str[0] = '\0';
}
//-----------------------------------------------------------------------------------------
/**
 * @brief takes the current levels as rest position and masks the ChanA EXTI line,
 * 		  the channels are polled by tick(); call after MX_GPIO_Init()
 *
 */
void Roatry_Encoder::begin(){
	EXTI->IMR &= ~ChanA_Pin;
	__HAL_GPIO_EXTI_CLEAR_IT(ChanA_Pin);

	raw_level[0] = stable_level[0] = HAL_GPIO_ReadPin(ChanA_GPIO_Port, ChanA_Pin) == GPIO_PIN_SET;
	raw_level[1] = stable_level[1] = HAL_GPIO_ReadPin(ChanB_GPIO_Port, ChanB_Pin) == GPIO_PIN_SET;
	state = (stable_level[0] << 1) | stable_level[1];
	steps = 0;
	running = true;
}
//-----------------------------------------------------------------------------------------
/**
 * @brief call every 1 ms (SysTick): debounces both channels and decodes the quadrature
 * 		  a channel takes a new level after it was read ENC_DEBOUNCE_SAMPLES times in a row
 *
 */
void Roatry_Encoder::tick(){
	if (!running)
		return;

	uint8_t level[2];
	level[0] = (ChanA_GPIO_Port->IDR & ChanA_Pin) ? 1 : 0;
	level[1] = (ChanB_GPIO_Port->IDR & ChanB_Pin) ? 1 : 0;

	for (uint8_t i = 0; i < 2; i++){
		if (level[i] != raw_level[i]){
			raw_level[i] = level[i];		// bounce: start counting again
			stable_samples[i] = 0;
		}
		else if (level[i] != stable_level[i] && ++stable_samples[i] >= ENC_DEBOUNCE_SAMPLES - 1){
			stable_level[i] = level[i];
			stable_samples[i] = 0;
		}
	}

	uint8_t new_state = (stable_level[0] << 1) | stable_level[1];
	if (new_state == state)
		return;
	steps += quadrature_table[(state << 2) | new_state];
	state = new_state;

	if (steps >= ENC_STEPS_PER_DETENT){
		steps -= ENC_STEPS_PER_DETENT;
		count = count + 1;
	}
	else if (steps <= -ENC_STEPS_PER_DETENT){
		steps += ENC_STEPS_PER_DETENT;
		count = count - 1;
	}
}
//-----------------------------------------------------------------------------------------
/**
 * @brief generates the click and long press events of SW6
 * 		  call regularly from the main loop
 *
 */
void Roatry_Encoder::service(){
	button.service();
}
//-----------------------------------------------------------------------------------------
/**
 * @brief
 * @return current position in detent steps
 */
int32_t Roatry_Encoder::getCount(){
	return count;	// 32 bit read is atomic on Cortex-M
}
//-----------------------------------------------------------------------------------------
/**
 * @brief current position as null terminated decimal string, e.g. "-42"
 * 		  the buffer belongs to the object and is overwritten by the next call
 * @return pointer to the string
 */
uint8_t* Roatry_Encoder::getCountString(){
	int32_t value = count;
	uint32_t magnitude = value < 0 ? 0u - (uint32_t)value : (uint32_t)value;	// also works for INT32_MIN
	uint8_t digits[10];
	uint8_t n = 0;
	uint8_t i = 0;

	do {
		digits[n++] = '0' + magnitude % 10;
		magnitude /= 10;
	} while (magnitude);

	if (value < 0)
		count_str[i++] = '-';
	while (n)
		count_str[i++] = digits[--n];
	count_str[i] = '\0';

	return count_str;
}
//-----------------------------------------------------------------------------------------
/**
 * @brief sets the position, e.g. 0 when entering a menu
 * @param value new position
 */
void Roatry_Encoder::setCount(int32_t value){
	// tick() changes count in the SysTick interrupt: mask SysTick and lower priorities
	// only, the signal generation keeps running
	uint32_t basepri = __get_BASEPRI();
	__set_BASEPRI(IRQ_PRIO_TICK << (8 - __NVIC_PRIO_BITS));
	count = value;
	last_count = value;
	__set_BASEPRI(basepri);
}
//-----------------------------------------------------------------------------------------
/**
 * @brief detent steps since the last call, e.g. to move a menu cursor
 * @return position change since last call
 */
int32_t Roatry_Encoder::getDelta(){
	int32_t now = count;
	int32_t delta = now - last_count;
	last_count = now;
	return delta;
}
//-----------------------------------------------------------------------------------------
/**
 * @brief
 * @return true while SW6 is held down
 */
bool Roatry_Encoder::isButtonDown(){
	return button.isDown();
}
//-----------------------------------------------------------------------------------------
/**
 * @brief short press event of SW6, reported on release; the event is cleared by this call
 * @return true once per short press
 */
bool Roatry_Encoder::buttonPressed(){
	return button.pressed();
}
//-----------------------------------------------------------------------------------------
/**
 * @brief long press event of SW6, reported while still held; the event is cleared by this call
 * @return true once per long press
 */
bool Roatry_Encoder::buttonLongPressed(){
	return button.longPressed();
}
