/*
 * current_sense.cpp
 *
 *  Created on: Oct 23, 2026
 *      Author: Hartmut
 */

#include "current_sense.hpp"
#include "adc.h"
#include "tim.h"
#include <math.h>

extern DMA_HandleTypeDef hdma_adc1;

ADC_HandleTypeDef hadc2;		// slaves of the triple mode, not configured by CubeMX
ADC_HandleTypeDef hadc3;

static CurrentSense* active_sense = 0;			// instance served by the DMA interrupts

#define ADC_CONVERSION_CYCLES	12				// 12 bit
#define ADC_TRIGGER_LATENCY		3				// ADC clocks from trigger to start of sampling
#define SETS_PER_WINDOW			(SENSE_WINDOW_MS * SIGGEN_CARRIER_HZ / 1000)

// channels of ADC1, ADC2, ADC3 in rank 1 and rank 2
static const uint32_t adc_channel[3][2] = {
	{ ADC_CHANNEL_10, ADC_CHANNEL_13 },		// ADC1: Q1, Q4
	{ ADC_CHANNEL_11, ADC_CHANNEL_14 },		// ADC2: Q2, Q5
	{ ADC_CHANNEL_12, ADC_CHANNEL_15 }		// ADC3: Q3, Q6
};

//-----------------------------------------------------------------------------------------
/**
 * @brief configures one ADC for two regular conversions
 * @param hadc     handle
 * @param adc      ADC1, ADC2 or ADC3
 * @param index    0 ... 2 for adc_channel
 * @param master   true: ADC1, started by TIM1 CC3; false: started by the master
 */
static void setup_adc(ADC_HandleTypeDef* hadc, ADC_TypeDef* adc, uint8_t index, bool master)
{
	ADC_ChannelConfTypeDef channel = {0};

	hadc->Instance = adc;
	hadc->Init.ClockPrescaler = ADC_CLOCK_SYNC_PCLK_DIV4;		// 90 MHz / 4 = 22.5 MHz (max 36)
	hadc->Init.Resolution = ADC_RESOLUTION_12B;
	hadc->Init.ScanConvMode = ENABLE;
	hadc->Init.ContinuousConvMode = DISABLE;
	hadc->Init.DiscontinuousConvMode = DISABLE;
	hadc->Init.ExternalTrigConvEdge = master ? ADC_EXTERNALTRIGCONVEDGE_RISING : ADC_EXTERNALTRIGCONVEDGE_NONE;
	hadc->Init.ExternalTrigConv = master ? ADC_EXTERNALTRIGCONV_T1_CC3 : ADC_SOFTWARE_START;
	hadc->Init.DataAlign = ADC_DATAALIGN_RIGHT;
	hadc->Init.NbrOfConversion = 2;
	hadc->Init.DMAContinuousRequests = master ? ENABLE : DISABLE;
	hadc->Init.EOCSelection = ADC_EOC_SEQ_CONV;
	if (HAL_ADC_Init(hadc) != HAL_OK)
		Error_Handler();

	channel.SamplingTime = (SENSE_SAMPLE_CYCLES <= 15) ? ADC_SAMPLETIME_15CYCLES : ADC_SAMPLETIME_28CYCLES;
	for (uint8_t rank = 0; rank < 2; rank++){
		channel.Channel = adc_channel[index][rank];
		channel.Rank = rank + 1;
		if (HAL_ADC_ConfigChannel(hadc, &channel) != HAL_OK)
			Error_Handler();
	}
}

//-----------------------------------------------------------------------------------------
/**
 * @brief all currents 0, not started
 *
 */
CurrentSense::CurrentSense(){
	for (uint8_t q = 0; q < SIGGEN_CHANNELS; q++){
		square_sum[q] = 0;
		peak_raw[q] = 0;
		fault_count[q] = 0;
		rms[q] = 0.0f;
		peak[q] = 0.0f;
		fault[q] = false;
	}
	samples = 0;
	total_sets = 0;
	for (uint16_t i = 0; i < 2 * SENSE_SETS * SIGGEN_CHANNELS; i++)
		buffer[i] = 0;
}
//-----------------------------------------------------------------------------------------
/**
 * @brief sets up ADC1 ... ADC3 in triple simultaneous mode, the TIM1 CC3 trigger and the
 * 		  circular DMA; call after SignalGenerator::init()
 */
void CurrentSense::init(){
	ADC_MultiModeTypeDef multimode = {0};
	TIM_OC_InitTypeDef oc = {0};
	RCC_ClkInitTypeDef clk;
	uint32_t latency;

	// ADC1 was set up by CubeMX (clock, pins PC0 ... PC5, DMA2 stream 0): reconfigure it,
	// ADC2 / ADC3 only need their clocks, the pins are already analog
	HAL_ADC_Stop_DMA(&hadc1);

	// CubeMX calls MX_ADC1_Init() before MX_DMA_Init(): the DMA stream was initialised
	// while the DMA2 clock was still off and lost its settings, initialise it again
	HAL_DMA_DeInit(&hdma_adc1);
	if (HAL_DMA_Init(&hdma_adc1) != HAL_OK)
		Error_Handler();
	__HAL_LINKDMA(&hadc1, DMA_Handle, hdma_adc1);

	__HAL_RCC_ADC2_CLK_ENABLE();
	__HAL_RCC_ADC3_CLK_ENABLE();
	setup_adc(&hadc1, ADC1, 0, true);
	setup_adc(&hadc2, ADC2, 1, false);
	setup_adc(&hadc3, ADC3, 2, false);

	multimode.Mode = ADC_TRIPLEMODE_REGSIMULT;
	multimode.DMAAccessMode = ADC_DMAACCESSMODE_1;		// half words ADC1, ADC2, ADC3 one by one
	multimode.TwoSamplingDelay = ADC_TWOSAMPLINGDELAY_5CYCLES;
	if (HAL_ADCEx_MultiModeConfigChannel(&hadc1, &multimode) != HAL_OK)
		Error_Handler();

	// trigger: TIM1 CC3 in PWM1 mode, OC3REF is high while CNT < CCR3, so it rises once per
	// period while counting down, CCR3 counts before counter 0; the two samples of each ADC
	// lie symmetrically around counter 0 (middle of all high side on times)
	HAL_RCC_GetClockConfig(&clk, &latency);
	uint32_t pclk2 = HAL_RCC_GetPCLK2Freq();
	uint32_t tim1_clock = pclk2 * (clk.APB2CLKDivider == RCC_HCLK_DIV1 ? 1u : 2u);
	uint32_t adc_clock = pclk2 / 4;
	uint32_t lead_cycles = ADC_TRIGGER_LATENCY + SENSE_SAMPLE_CYCLES + ADC_CONVERSION_CYCLES / 2;
	uint32_t lead_counts = (uint32_t)((uint64_t)lead_cycles * tim1_clock / adc_clock);

	oc.OCMode = TIM_OCMODE_PWM1;
	oc.Pulse = lead_counts;
	oc.OCPolarity = TIM_OCPOLARITY_HIGH;
	oc.OCNPolarity = TIM_OCNPOLARITY_HIGH;
	oc.OCFastMode = TIM_OCFAST_DISABLE;
	oc.OCIdleState = TIM_OCIDLESTATE_RESET;
	oc.OCNIdleState = TIM_OCNIDLESTATE_RESET;
	if (HAL_TIM_PWM_ConfigChannel(&htim1, &oc, TIM_CHANNEL_3) != HAL_OK)
		Error_Handler();

	active_sense = this;
	HAL_ADC_Start(&hadc3);			// slaves: only enabled, the master triggers them
	HAL_ADC_Start(&hadc2);
	if (HAL_ADCEx_MultiModeStart_DMA(&hadc1, (uint32_t*)buffer, 2 * SENSE_SETS * SIGGEN_CHANNELS) != HAL_OK)
		Error_Handler();

	// the CC3 trigger reaches the ADC only with the channel enabled (CC3E); PA10 is a GPIO
	// input (encoder), not TIM1_CH3, so nothing is driven on a pin
	HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_3);
}
//-----------------------------------------------------------------------------------------
/**
 * @brief adds one buffer half to the window, finishes the window after SENSE_WINDOW_MS
 * @param second_half  false: half transfer, true: transfer complete
 */
void CurrentSense::dmaHalf(bool second_half){
	accumulate(&buffer[second_half ? SENSE_SETS * SIGGEN_CHANNELS : 0]);

	if (samples < SETS_PER_WINDOW)
		return;

	// I_L = U_IS / R_IS * k_ILIS
	const float amps_per_raw = SENSE_VREF / 4095.0f / SIGGEN_R_IS_OHM * SIGGEN_K_ILIS;
	for (uint8_t q = 0; q < SIGGEN_CHANNELS; q++){
		rms[q] = sqrtf((float)square_sum[q] / samples) * amps_per_raw;
		peak[q] = peak_raw[q] * amps_per_raw;
		fault[q] = fault_count[q] > samples / 100;		// more than 1 % of the samples
		square_sum[q] = 0;
		peak_raw[q] = 0;
		fault_count[q] = 0;
	}
	samples = 0;
}
//-----------------------------------------------------------------------------------------
/**
 * @brief squares, peaks and fault samples of SENSE_SETS sets
 * @param data  SENSE_SETS x Q1 ... Q6
 */
void CurrentSense::accumulate(const volatile uint16_t* data){
	for (uint16_t set = 0; set < SENSE_SETS; set++){
		for (uint8_t q = 0; q < SIGGEN_CHANNELS; q++){
			uint32_t raw = data[set * SIGGEN_CHANNELS + q];
			square_sum[q] += raw * raw;
			if (raw > peak_raw[q])
				peak_raw[q] = raw;
			if (raw >= SENSE_FAULT_RAW)
				fault_count[q]++;
		}
	}
	samples += SENSE_SETS;
	total_sets = total_sets + SENSE_SETS;
}
//-----------------------------------------------------------------------------------------
/**
 * @param q 0 ... 5 = Q1 ... Q6
 * @return RMS load current of the last SENSE_WINDOW_MS in A (while the high side is on)
 */
float CurrentSense::getRms(uint8_t q){
	return q < SIGGEN_CHANNELS ? rms[q] : 0.0f;
}
//-----------------------------------------------------------------------------------------
/**
 * @param q 0 ... 5 = Q1 ... Q6
 * @return highest load current of the last SENSE_WINDOW_MS in A
 */
float CurrentSense::getPeak(uint8_t q){
	return q < SIGGEN_CHANNELS ? peak[q] : 0.0f;
}
//-----------------------------------------------------------------------------------------
/**
 * @param q 0 ... 5 = Q1 ... Q6
 * @return true if the IS output showed the fault current (overtemperature, short, ...)
 */
bool CurrentSense::isFault(uint8_t q){
	return q < SIGGEN_CHANNELS && fault[q];
}
//-----------------------------------------------------------------------------------------
/**
 * @brief
 * @return trigger sets since init, grows by SIGGEN_CARRIER_HZ per second (diagnostics)
 */
uint32_t CurrentSense::getSets(){
	return total_sets;
}
//-----------------------------------------------------------------------------------------
/**
 * @brief DMA half transfer of ADC1 (multimode), called from DMA2_Stream0_IRQHandler
 *
 */
extern "C" void HAL_ADC_ConvHalfCpltCallback(ADC_HandleTypeDef* hadc){
	if (hadc->Instance == ADC1 && active_sense)
		active_sense->dmaHalf(false);
}
//-----------------------------------------------------------------------------------------
/**
 * @brief DMA transfer complete of ADC1 (multimode), called from DMA2_Stream0_IRQHandler
 *
 */
extern "C" void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef* hadc){
	if (hadc->Instance == ADC1 && active_sense)
		active_sense->dmaHalf(true);
}
