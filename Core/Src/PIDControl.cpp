/*
 * PIDControl.cpp
 *
 *  Created on: Dec 26, 2021
 *      Author: Hartmut
 */

#include <PIDControl.hpp>

PID_Control::PID_Control(PID_InitStruct_Typedef *initstruct){

#ifdef USE_FULL_ASSERT

#endif

	Ki = initstruct->Ki;
	Kp = initstruct->Kp;
	Kd = initstruct->Kd;

	Ts = initstruct->cycletime;
	ParameterUpdate();



}

//------------------------------------------------------------------------------------------------
/* Class Constructor
 * @ Param Gain Kp, Integral Gain Ki (Kp/Tn), Derivative Gain Tv*Kp, Update call frequency
 * @return none
 */
PID_Control::PID_Control(double proportional_gain =1, double integral_gain = 1, double deriviative_gain = 1, float calculation_interval_time = 0.001)
{
	// TODO Auto-generated constructor stub
#ifdef USE_FULL_ASSERT

#endif

	Ki = integral_gain;
	Kp = proportional_gain;
	Kd = deriviative_gain;

	Ts = calculation_interval_time;
	ParameterUpdate();
}
//------------------------------------------------------------------------------------------------
//------------------------------------------------------------------------------------------------
PID_Control::~PID_Control() {
	// TODO Auto-generated destructor stub
}
//------------------------------------------------------------------------------------------------
//------------------------------------------------------------------------------------------------
uint16_t PID_Control::Update(void){

	e2 = e1;
	e1 = e0;
	u2 = u1;
	u1 = u0; // update variables
	//y = read();
	// read    plant output
	e0 = r - y; // compute error

	u0 = -ku1 * u1 - ku2 * u2 + ke0 * e0 + ke1 * e1 +  ke2 * e2; // filtered PID equation
	if (u0 > UMAX) u0 = UMAX;  // limit to DAC or PWM range
	if (u0 < UMIN) u0 = UMIN;
	return((int16_t)u0);
}
//------------------------------------------------------------------------------------------------
//------------------------------------------------------------------------------------------------
void PID_Control::ParameterUpdate(void){
//                    -- the following coefficients must be recomputed if
//                    --- any parameter is changed by user

	a0 = (1+N*Ts);
	a1 = -(2 + N*Ts);
	a2 = 1;
	b0 = Kp*(1+N*Ts) + Ki*Ts*(1+N*Ts) + Kd*N;
	b1 = -(Kp*(2+N*Ts) + Ki*Ts + 2*Kd*N);
	b2 = Kp + Kd*N;
	ku1 = a1/a0;
	ku2 = a2/a0;
	ke0 = b0/a0;
	ke1 = b1/a0;
	ke2 = b2/a0;
}
//------------------------------------------------------------------------------------------------
//------------------------------------------------------------------------------------------------
/// @brief
///
void PID_Control::AutoTune(void){
	// Ziegler Nichols PID parameter table
	/*
	 *
	 */

	// T Sum PID parameter table
	/*
	 *
	 */

}
//------------------------------------------------------------------------------------------------
//------------------------------------------------------------------------------------------------
void PID_Control::setPWM(TIM_HandleTypeDef timer, uint32_t channel, uint16_t period, uint16_t pulse)
{
HAL_TIM_PWM_Stop(&timer, channel); // stop generation of pwm
TIM_OC_InitTypeDef sConfigOC;
timer.Init.Period = period; // set the period duration
HAL_TIM_PWM_Init(&timer); // reinititialise with new period value
sConfigOC.OCMode = TIM_OCMODE_PWM1;
sConfigOC.Pulse = pulse; // set the pulse duration
sConfigOC.OCPolarity = TIM_OCPOLARITY_HIGH;
sConfigOC.OCFastMode = TIM_OCFAST_DISABLE;
HAL_TIM_PWM_ConfigChannel(&timer, &sConfigOC, channel);
HAL_TIM_PWM_Start(&timer, channel); // start pwm generation
}
//------------------------------------------------------------------------------------------------
//------------------------------------------------------------------------------------------------
