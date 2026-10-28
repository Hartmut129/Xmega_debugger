/*
 * pushbutton.cpp
 *
 *  Created on: Oct 22, 2026
 *      Author: Hartmut
 */

#include "pushbutton.hpp"

#define BTN_LONG_MS			800			// press time for a long press
#define BTN_REPEAT_DELAY_MS	500			// first auto repeat after this press time
#define BTN_REPEAT_MS		100			// auto repeat interval

//-----------------------------------------------------------------------------------------
/**
 * @brief
 * @param port   GPIO port of the button
 * @param pin    GPIO pin of the button
 * @param active input level while pressed, default low (external pull-up)
 */
PushButton::PushButton(GPIO_TypeDef* port, uint16_t pin, GPIO_PinState active){
	this->port = port;
	this->pin = pin;
	this->active = active;
	down = false;
	down_since = 0;
	long_reported = false;
	click_event = false;
	long_event = false;
	repeat_event = false;
	next_repeat = 0;
	repeats = 0;
}
//-----------------------------------------------------------------------------------------
/**
 * @brief generates the click and long press events
 * 		  call regularly from the main loop
 *
 */
void PushButton::service(){
	uint32_t now = HAL_GetTick();
	bool level = HAL_GPIO_ReadPin(port, pin) == active;

	if (level != down){
		down = level;
		if (down){
			down_since = now;
			long_reported = false;
			repeat_event = true;		// first step on press
			next_repeat = now + BTN_REPEAT_DELAY_MS;
			repeats = 0;
		}
		else if (!long_reported){
			click_event = true;		// released before the long press time
		}
	}

	if (down && !long_reported && now - down_since >= BTN_LONG_MS){
		long_reported = true;
		long_event = true;
	}

	if (down && (int32_t)(now - next_repeat) >= 0){
		repeat_event = true;
		next_repeat += BTN_REPEAT_MS;
		if (repeats < 0xFFFF)
			repeats++;
	}
}
//-----------------------------------------------------------------------------------------
/**
 * @brief
 * @return true while the button is held down
 */
bool PushButton::isDown(){
	return down;
}
//-----------------------------------------------------------------------------------------
/**
 * @brief short press event, reported on release; the event is cleared by this call
 * @return true once per short press
 */
bool PushButton::pressed(){
	bool event = click_event;
	click_event = false;
	return event;
}
//-----------------------------------------------------------------------------------------
/**
 * @brief long press event, reported while still held; the event is cleared by this call
 * @return true once per long press
 */
bool PushButton::longPressed(){
	bool event = long_event;
	long_event = false;
	return event;
}
//-----------------------------------------------------------------------------------------
/**
 * @brief step event for value editing: on press, then every BTN_REPEAT_MS while held
 * 		  (after BTN_REPEAT_DELAY_MS); the event is cleared by this call
 * @return true once per step
 */
bool PushButton::repeat(){
	bool event = repeat_event;
	repeat_event = false;
	return event;
}
//-----------------------------------------------------------------------------------------
/**
 * @brief
 * @return number of auto repeats of the current press, e.g. to accelerate the step size
 */
uint16_t PushButton::repeatCount(){
	return repeats;
}
