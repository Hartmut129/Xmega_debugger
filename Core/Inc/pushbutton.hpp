/*
 * pushbutton.hpp
 *
 *  Created on: Oct 22, 2026
 *      Author: Hartmut
 */

#ifndef INC_PUSHBUTTON_HPP_
#define INC_PUSHBUTTON_HPP_

#include "main.h"

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/// Push button on a GPIO input, debounced in hardware
/// service() must be called regularly from the main loop
class PushButton{
private:
	GPIO_TypeDef* port;
	uint16_t pin;
	GPIO_PinState active;		// input level while pressed
	bool down;					// state at the last service() call
	uint32_t down_since;		// HAL_GetTick() when the press started
	bool long_reported;			// long press already reported for this press
	bool click_event;			// short press, cleared by pressed()
	bool long_event;			// long press, cleared by longPressed()
	bool repeat_event;			// press and auto repeat, cleared by repeat()
	uint32_t next_repeat;		// HAL_GetTick() of the next auto repeat
	uint16_t repeats;			// auto repeats of the current press
protected:
public:
	PushButton(GPIO_TypeDef* port, uint16_t pin, GPIO_PinState active = GPIO_PIN_RESET);
	void service();
	bool isDown();
	bool pressed();
	bool longPressed();
	bool repeat();
	uint16_t repeatCount();
};



#ifdef __cplusplus
}
#endif

#endif /* INC_PUSHBUTTON_HPP_ */
