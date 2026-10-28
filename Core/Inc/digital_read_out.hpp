/*
 * digital_read_out.hpp
 *
 *  Created on: Jul 30, 2022
 *      Author: Hartmut
 */

#ifndef INC_DIGITAL_READ_OUT_HPP_
#define INC_DIGITAL_READ_OUT_HPP_

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

class DigitalReadOut{
private:
	uint16_t offset;
	uint16_t timeout;
protected:
public:
	DigitalReadOut();
	void resetTimeout();
	void isrHandler();
	void timerTick();
};




#ifdef __cplusplus
}
#endif

#endif /* INC_DIGITAL_READ_OUT_HPP_ */
