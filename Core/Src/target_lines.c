/*
 * target_lines.c
 *
 *  additional DUT lines on the Arduino connector, see target_lines.h
 */

#include "target_lines.h"
#include "main.h"

//---------------------Private Function Declarations--------------------------------

static bool aux_pin(uint8_t aux_number, GPIO_TypeDef** port, uint16_t* pin);

//----------------------------------------------------------------------------------
/// @brief TARGET_PWR output low (DUT off), TARGET_VCC input, AUX1 / AUX2 inputs with pull up
void target_lines_init(void)
{
	GPIO_InitTypeDef GPIO_InitStruct = {0};

	__HAL_RCC_GPIOB_CLK_ENABLE();

	HAL_GPIO_WritePin(TARGET_PWR_GPIO_Port, TARGET_PWR_Pin, GPIO_PIN_RESET);
	GPIO_InitStruct.Pin = TARGET_PWR_Pin;
	GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
	GPIO_InitStruct.Pull = GPIO_NOPULL;
	GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
	HAL_GPIO_Init(TARGET_PWR_GPIO_Port, &GPIO_InitStruct);

	// pull down: an open sense input reads "no supply"
	GPIO_InitStruct.Pin = TARGET_VCC_Pin;
	GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
	GPIO_InitStruct.Pull = GPIO_PULLDOWN;
	HAL_GPIO_Init(TARGET_VCC_GPIO_Port, &GPIO_InitStruct);

	(void)target_aux_set(TARGET_AUX1, AUX_MODE_INPUT);
	(void)target_aux_set(TARGET_AUX2, AUX_MODE_INPUT);
}
//----------------------------------------------------------------------------------
/// @brief switches TARGET_PWR
void target_power_set(bool on)
{
	if (on)
		HAL_GPIO_WritePin(TARGET_PWR_GPIO_Port, TARGET_PWR_Pin, GPIO_PIN_SET);
	else
		HAL_GPIO_WritePin(TARGET_PWR_GPIO_Port, TARGET_PWR_Pin, GPIO_PIN_RESET);
}
//----------------------------------------------------------------------------------
/// @brief level of the TARGET_PWR output
bool target_power_is_on(void)
{
	return HAL_GPIO_ReadPin(TARGET_PWR_GPIO_Port, TARGET_PWR_Pin) == GPIO_PIN_SET;
}
//----------------------------------------------------------------------------------
/// @brief level of TARGET_VCC: true = DUT supply present
bool target_vcc_is_present(void)
{
	return HAL_GPIO_ReadPin(TARGET_VCC_GPIO_Port, TARGET_VCC_Pin) == GPIO_PIN_SET;
}
//----------------------------------------------------------------------------------
/// @brief sets AUX1 or AUX2 to output low / high or input
///
/// @param aux_number  TARGET_AUX1 or TARGET_AUX2
/// @return false: unknown aux_number
bool target_aux_set(uint8_t aux_number, AuxMode mode)
{
	GPIO_InitTypeDef GPIO_InitStruct = {0};
	GPIO_TypeDef* port;
	uint16_t pin;

	if (!aux_pin(aux_number, &port, &pin))
		return false;

	GPIO_InitStruct.Pin = pin;
	GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
	if (mode == AUX_MODE_INPUT){
		GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
		GPIO_InitStruct.Pull = GPIO_PULLUP;
	}
	else {
		// level first, so the output does not glitch when it is switched on
		if (mode == AUX_MODE_HIGH)
			HAL_GPIO_WritePin(port, pin, GPIO_PIN_SET);
		else
			HAL_GPIO_WritePin(port, pin, GPIO_PIN_RESET);
		GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
		GPIO_InitStruct.Pull = GPIO_NOPULL;
	}
	HAL_GPIO_Init(port, &GPIO_InitStruct);
	return true;
}
//----------------------------------------------------------------------------------
/// @brief reads the level of AUX1 or AUX2
///
/// @param aux_number  TARGET_AUX1 or TARGET_AUX2
/// @param level       true = high
/// @return false: unknown aux_number
bool target_aux_read(uint8_t aux_number, bool* level)
{
	GPIO_TypeDef* port;
	uint16_t pin;

	if (!aux_pin(aux_number, &port, &pin))
		return false;
	*level = HAL_GPIO_ReadPin(port, pin) == GPIO_PIN_SET;
	return true;
}
//----------------------------------------------------------------------------------
/// @brief port and pin of AUX1 / AUX2
/// @return false: unknown aux_number
static bool aux_pin(uint8_t aux_number, GPIO_TypeDef** port, uint16_t* pin)
{
	if (aux_number == TARGET_AUX1){
		*port = AUX1_GPIO_Port;
		*pin = AUX1_Pin;
		return true;
	}
	if (aux_number == TARGET_AUX2){
		*port = AUX2_GPIO_Port;
		*pin = AUX2_Pin;
		return true;
	}
	return false;
}
