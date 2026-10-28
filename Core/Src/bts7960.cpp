/*
 * bts7960.cpp
 *
 *  Created on: 11.02.2022
 *      Author: Hartmut
 */

#include <bts7960.hpp>
#include "stm32f4xx_hal.h"
#include <assert.h>




//################################################################################################
/*Class Constructor
 * @param
 * @r
 */
  BTS7960::BTS7960(BTS7960_Init_Typedef *init){
//	  assert_param(IS_GPIO_ALL_INSTANCE(GPIOx));
//	  assert_param(IS_GPIO_PIN(GPIO_Init->Pin));



	  this->pwm = init->PWM;
	  this->enable = init->Enable;
	  this->sense = init->I_Sense;
	  this->r_shunt = init->R_Shunt;
//	  this->adc = init->adc;
//	  this->dma_adc = init->dma_adc;
	  this->adc_result_offset = init->adc_result_offset;
	  this->timer = init->timer;
	  this->tchannel = init->tchannel;


  }
//----------------------------------------------------------------------------------------------
//----------------------------------------------------------------------------------------------

  BTS7960::~BTS7960(){

  }
//----------------------------------------------------------------------------------------------
//----------------------------------------------------------------------------------------------
/*Enables the Output. if no or low IN Signal is present the Outputstate is set to low
 * @param none
 * @return HAL_OK or HAL_ERROR
 */
uint8_t BTS7960::Enable(){

	HAL_GPIO_WritePin(this->enable.PORT, this->enable.PIN, GPIO_PIN_SET);
	HAL_Delay(1);  // 1ms delay
	return(HAL_OK);
}
//----------------------------------------------------------------------------------------------
//----------------------------------------------------------------------------------------------
/*Disables the Output.  Outputstate is floating
 * @param none
 * @return HAL_OK or HAL_ERROR
 */
uint8_t BTS7960::Disable(){
	HAL_GPIO_WritePin(this->enable.PORT, this->enable.PIN, GPIO_PIN_RESET);
	HAL_Delay(1);  // 1ms delay
	return(HAL_OK);
}
//----------------------------------------------------------------------------------------------
//----------------------------------------------------------------------------------------------
/*PWM  for Output high Signal causes change to High state, low signal causes change to low state
 * @param uint_t16  0 - 65536 for 0-100% duty cycle
 * @return HAL_OK or HAL_ERROR
 */
uint8_t BTS7960::WritePwm(uint16_t value){

    __HAL_TIM_SET_COMPARE(this->timer, this->tchannel,value);

    return(HAL_OK);
}

//----------------------------------------------------------------------------------------------
//----------------------------------------------------------------------------------------------
/*Current Sense input 0-4mA -> 0-35A  6-7mA fault condition
 * @param none
 * @return float sense current in milliAmpere
 */
float BTS7960::CurrentSense(){
	float result = 0;

	//result = this->v_ref/ this->adc_resolution * this->*adc_result; //ADC input voltage

	result = result / this->r_shunt;				//i = u/r   0-4mA -> 0-35A 6-7mA fault condition

	return(result);
}
//----------------------------------------------------------------------------------------------
//----------------------------------------------------------------------------------------------


//################################################################################################
/*
 *  this Class combines twoHalfbridge ICs to a single H Bridge
 *  since the enable input can be shared the Class offers a flag for a combined enable
 */
//################################################################################################
Full_Bridge::Full_Bridge(BTS7960_Init_Typedef *left, BTS7960_Init_Typedef *right){
	left_h = new BTS7960(left);
	left_h = new BTS7960(right);
}
//----------------------------------------------------------------------------------------------
//----------------------------------------------------------------------------------------------

Full_Bridge::Full_Bridge(BTS7960_Init_Typedef *left, BTS7960_Init_Typedef *right, uint8_t common_enable){
	left_h = new BTS7960(left);
	left_h = new BTS7960(right);
}

//----------------------------------------------------------------------------------------------
//----------------------------------------------------------------------------------------------
Full_Bridge::~Full_Bridge(){

	if(left_h)delete(left_h);
	if(right_h)delete(right_h);
}
//----------------------------------------------------------------------------------------------
//----------------------------------------------------------------------------------------------

uint8_t Full_Bridge::WritePwmLeft(uint16_t value){
    uint8_t error;

    error = right_h->WritePwm(0);
    if(error == HAL_OK){
    	error = left_h->WritePwm(value);
    	return(HAL_OK);
    }else{
    	return(HAL_ERROR);
    }
}
//----------------------------------------------------------------------------------------------
//----------------------------------------------------------------------------------------------
uint8_t Full_Bridge::WritePwmRigth(uint16_t value){
	uint8_t error;
    error = left_h->WritePwm(0);
    if(error == HAL_OK){
    	error = right_h->WritePwm(value);
    	return(HAL_ERROR);
    }else{
    	return(HAL_ERROR);
    }
}
//----------------------------------------------------------------------------------------------
//----------------------------------------------------------------------------------------------
