/*
 * PIDControl.h
 *
 *  Created on: Dec 26, 2021
 *      Author: Hartmut
 */

#ifndef INC_PIDCONTROL_H_
#define INC_PIDCONTROL_H_

#include <stdint.h>
#include "stm32f4xx_hal.h"

struct PID_InitStruct_Typedef{
	int upperlimit;
	int lowerlimit;
	double windup;
	double Kp;
	double Ki;
	double Kd;
	uint8_t signedness;
	float cycletime;

};

class PID_Control {
public:
	PID_Control(double proportional_gain, double integral_gain, double deriviative_gain, float calculation_interval_time);
	PID_Control(PID_InitStruct_Typedef *initstruct);
	virtual ~PID_Control();
	uint16_t Update(void);
	void AutoTune(void);
private:

	void ParameterUpdate(void);
	void setPWM(TIM_HandleTypeDef timer, uint32_t channel, uint16_t period, uint16_t pulse);

	double a0, a1, a2;
	double b0, b1, b2;
	double ku1, ku2, ke0, ke1, ke2;
	double e2, e1, e0, u2, u1, u0;           // variables used in PID computation
	double r;         // command
	double y;        // plant output
	double Kp = 10; // proportional gain
	double Ki = 1;    //          integral gain
	double Kd = 1;   //          derivative gain
	uint8_t N = 20;
	float Ts = 0.01;
	uint16_t UMAX, UMIN;
	bool sign;

};

#endif /* INC_PIDCONTROL_H_ */
