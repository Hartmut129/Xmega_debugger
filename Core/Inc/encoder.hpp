/*
 * encoder.hpp
 *
 *  Created on: Jul 30, 2022
 *      Author: Hartmut
 */

#ifndef INC_ENCODER_HPP_
#define INC_ENCODER_HPP_

#include "pushbutton.hpp"

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/// Rotary encoder knob (human input device) with push button SW6
/// ChanA, ChanB: sampled every 1 ms by tick() (SysTick), each channel is debounced
///               (level must be stable for ENC_DEBOUNCE_SAMPLES samples), a quadrature
///               state machine counts the debounced Gray code steps in both directions
/// SW6:          polled in service(), must be called regularly from the main loop
class Roatry_Encoder{
private:
	volatile int32_t count;			// position in detent steps, changed by tick()
	int32_t last_count;				// position at the last call of getDelta()

	uint8_t raw_level[2];			// last sample of ChanA, ChanB
	uint8_t stable_level[2];		// debounced level of ChanA, ChanB
	uint8_t stable_samples[2];		// samples the raw level differs from the debounced one
	uint8_t state;					// debounced Gray code: ChanA << 1 | ChanB
	int8_t steps;					// quadrature steps not yet counted as detent
	volatile bool running;			// set by begin(), tick() does nothing before

	PushButton button;				// SW6
	uint8_t count_str[12];			// "-2147483648" + '\0', filled by getCountString()
protected:
public:
	Roatry_Encoder();
	void begin();
	void tick();
	void service();
	int32_t getCount();
	uint8_t* getCountString();
	void setCount(int32_t value);
	int32_t getDelta();
	bool isButtonDown();
	bool buttonPressed();
	bool buttonLongPressed();
};



#ifdef __cplusplus
}
#endif

#endif /* INC_ENCODER_HPP_ */
