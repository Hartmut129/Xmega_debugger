/*
 * bts7960.h
 *
 *  Created on: 11.02.2022
 *      Author: Hartmut
 */

#ifndef INC_BTS7960_HPP_
#define INC_BTS7960_HPP_

#include <stm32f4xx_hal.h>
#include <stdint.h>



typedef struct {
	GPIO_TypeDef *PORT;
	uint32_t PIN;
} IO_Pins;


typedef struct{

	IO_Pins PWM;
	IO_Pins I_Sense;
	IO_Pins Enable;
	uint16_t R_Shunt;
//	ADC_HandleTypeDef *adc;
	uint16_t *adc_result;
	uint8_t adc_result_offset;
//	DMA_HandleTypeDef *dma_adc;
	TIM_HandleTypeDef *timer;
	uint32_t tchannel;
	float v_ref;

} BTS7960_Init_Typedef;

//#######################################################################
class BTS7960{
public:
	BTS7960(BTS7960_Init_Typedef *init);
	~BTS7960();
	uint8_t Disable();
	uint8_t Enable();
	uint8_t WritePwm(uint16_t value);
	float CurrentSense();

private:
	uint32_t r_shunt;
	float v_ref;
	IO_Pins enable;
	IO_Pins sense;
	IO_Pins pwm;
	TIM_HandleTypeDef *timer;
	uint32_t tchannel;
	uint16_t *adc_result;    //  Bytes between Results if multichannel DMA conversions are used
	uint8_t adc_result_offset;
	uint8_t adc_resolution;

};
//#######################################################################

//#######################################################################
class Full_Bridge
{
public:
	Full_Bridge(BTS7960_Init_Typedef *left,BTS7960_Init_Typedef *right);
	Full_Bridge(BTS7960_Init_Typedef *left,BTS7960_Init_Typedef *right,uint8_t common_enable);
	~Full_Bridge();
	uint8_t WritePwmLeft(uint16_t value);
	uint8_t WritePwmRigth(uint16_t value);

private:
	BTS7960 *left_h;
	BTS7960 *right_h;
	uint32_t r_shunt_l;
	IO_Pins enable_l;
	IO_Pins sense_l;
	IO_Pins pwm_l;
	uint32_t r_shunt_r;
	IO_Pins enable_r;
	IO_Pins sense_r;
	IO_Pins pwm_r;

};
#endif /* INC_BTS7960_HPP_ */
