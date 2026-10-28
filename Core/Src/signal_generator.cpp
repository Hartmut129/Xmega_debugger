/*
 * signal_generator.cpp
 *
 *  Created on: Oct 22, 2026
 *      Author: Hartmut
 */

#include "signal_generator.hpp"
#include "waveform_lut.h"
#include "tim.h"

#define PHASE_DEG(deg)	((uint32_t)(((uint64_t)(deg) << 32) / 360u))	// degree -> accumulator units

static SignalGenerator* active_generator = 0;		// instance served by the update interrupt

TIM_HandleTypeDef htim8;		// Q1 ... Q4, set up here (not by CubeMX)

// switch Q1 ... Q6 -> timer channel, both timers run at 180 MHz
static TIM_HandleTypeDef* const q_timer[SIGGEN_CHANNELS] = { &htim8, &htim8, &htim8, &htim8, &htim1, &htim1 };
static const uint32_t q_channel[SIGGEN_CHANNELS] = {
	TIM_CHANNEL_1, TIM_CHANNEL_2, TIM_CHANNEL_3, TIM_CHANNEL_4,		// TIM8: Q1 ... Q4
	TIM_CHANNEL_1, TIM_CHANNEL_2 };									// TIM1: Q5, Q6

// phase angle of Q1 ... Q6 per mode
static const uint16_t six_deg[SIGGEN_CHANNELS]   = { 0, 60, 120, 180, 240, 300 };
static const uint16_t three_deg[SIGGEN_CHANNELS] = { 0, 120, 240, 0, 0, 0 };
#define SIX_AVAILABLE	0x3F		// Q1 ... Q6
#define THREE_AVAILABLE	0x07		// Q1 ... Q3, Q4 is the reference, M3 unused
#define THREE_REFERENCE	3			// Q4

//-----------------------------------------------------------------------------------------
/**
 * @brief defaults: six phase sine, 50 Hz, full amplitude, outputs disabled
 *
 */
SignalGenerator::SignalGenerator(){
	phase = 0;
	active_set = 0;
	increment = 0;
	lut = wave_quarter_sine;
	amplitude = 32767;
	mode = SIGGEN_SIX_PHASE;
	phase_mask = SIX_AVAILABLE;
	clip_mask = 0;
	outputs_on = false;
	tim1_clock = 1;
	latency_max = 0;
	cycles_max = 0;
	frequency = 50.0f;
	for (uint8_t i = 0; i < SIGGEN_CHANNELS; i++)
		shape_error[i] = 0;
	for (uint8_t i = 0; i < SIGGEN_CHANNELS; i++){
		for (uint8_t s = 0; s < 2; s++){
			set[s][i].ccr = 0;
			set[s][i].half = 0;
			set[s][i].swing = 0;
			set[s][i].min = 0;
			set[s][i].max = 0;
			set[s][i].offset = 0;
			set[s][i].reference = false;
			set[s][i].active = false;
			set[s][i].clip = false;
			set[s][i].clip_top = WAVE_FULL;
			set[s][i].clip_bottom = -WAVE_FULL;
		}
		clip_top[i] = WAVE_FULL;
		clip_bottom[i] = -WAVE_FULL;
		angle[i] = six_deg[i];
	}
}
//-----------------------------------------------------------------------------------------
/**
 * @brief reconfigures a CubeMX timer for center aligned PWM at SIGGEN_CARRIER_HZ
 * @param htim        timer handle
 * @param timer_clock counter clock in Hz
 * @param channels    timer channels to configure
 * @param count       number of channels
 */
void SignalGenerator::setupTimer(TIM_HandleTypeDef* htim, uint32_t timer_clock, const uint32_t* channels, uint8_t count){
	TIM_OC_InitTypeDef oc = {0};

	// center aligned: one carrier period = counting up and down = 2 * ARR clocks
	htim->Init.Prescaler = 0;
	htim->Init.CounterMode = TIM_COUNTERMODE_CENTERALIGNED1;
	htim->Init.Period = timer_clock / (2u * SIGGEN_CARRIER_HZ);
	htim->Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
	htim->Init.RepetitionCounter = 0;		// update event at both counter ends
	htim->Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;
	if (HAL_TIM_PWM_Init(htim) != HAL_OK)
		Error_Handler();

	oc.OCMode = TIM_OCMODE_PWM1;			// high while CNT < CCR -> duty = CCR / ARR
	oc.Pulse = htim->Init.Period / 2;
	oc.OCPolarity = TIM_OCPOLARITY_HIGH;
	oc.OCNPolarity = TIM_OCNPOLARITY_HIGH;
	oc.OCFastMode = TIM_OCFAST_DISABLE;
	oc.OCIdleState = TIM_OCIDLESTATE_RESET;
	oc.OCNIdleState = TIM_OCNIDLESTATE_RESET;
	for (uint8_t i = 0; i < count; i++){
		if (HAL_TIM_PWM_ConfigChannel(htim, &oc, channels[i]) != HAL_OK)	// also sets the CCR preload
			Error_Handler();
	}
}
//-----------------------------------------------------------------------------------------
/**
 * @brief sets up TIM1 and TIM8, starts the carrier and the update interrupt
 * 		  call after the CubeMX MX_TIMx_Init() functions; outputs stay disabled
 * 		  TIM3 (APB1, 90 MHz) is switched off if CubeMX initialised it, Q1 ... Q4 run on
 * 		  TIM8 (APB2, 180 MHz like TIM1): all six channels have the same resolution
 */
void SignalGenerator::init(){
	static const uint32_t tim8_channels[] = { TIM_CHANNEL_1, TIM_CHANNEL_2, TIM_CHANNEL_3, TIM_CHANNEL_4 };
	static const uint32_t tim1_channels[] = { TIM_CHANNEL_1, TIM_CHANNEL_2 };
	RCC_ClkInitTypeDef clk;
	uint32_t latency;
	TIM_MasterConfigTypeDef master = {0};
	TIM_SlaveConfigTypeDef slave = {0};
	GPIO_InitTypeDef gpio = {0};

	// timer clock = 2 x PCLK when the APB prescaler is > 1, TIM1 and TIM8 are on APB2
	HAL_RCC_GetClockConfig(&clk, &latency);
	tim1_clock = HAL_RCC_GetPCLK2Freq() * (clk.APB2CLKDivider == RCC_HCLK_DIV1 ? 1u : 2u);

	enableOutputs(false);
	HAL_TIM_PWM_Stop(&htim1, TIM_CHANNEL_1);
	HAL_TIM_PWM_Stop(&htim1, TIM_CHANNEL_2);

	// TIM3 no longer used: stop and switch off its clock in case CubeMX still sets it up
	if (htim3.State != HAL_TIM_STATE_RESET)
		HAL_TIM_PWM_DeInit(&htim3);

	// TIM8: clock and pins PC6 ... PC9 as TIM8_CH1 ... CH4 (AF3, instead of TIM3 AF2)
	__HAL_RCC_TIM8_CLK_ENABLE();
	__HAL_RCC_GPIOC_CLK_ENABLE();
	gpio.Pin = InQ1_M1_Pin | InQ2_M1_Pin | InQ3_M2_Pin | InQ4_M2_Pin;
	gpio.Mode = GPIO_MODE_AF_PP;
	gpio.Pull = GPIO_NOPULL;
	gpio.Speed = GPIO_SPEED_FREQ_LOW;
	gpio.Alternate = GPIO_AF3_TIM8;
	HAL_GPIO_Init(InQ1_M1_GPIO_Port, &gpio);
	htim8.Instance = TIM8;

	setupTimer(&htim1, tim1_clock, tim1_channels, 2);
	setupTimer(&htim8, tim1_clock, tim8_channels, 4);

	// TIM1 master: counter enable is the trigger output, TIM8 (ITR0 = TIM1) starts with it
	master.MasterOutputTrigger = TIM_TRGO_ENABLE;
	master.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
	if (HAL_TIMEx_MasterConfigSynchronization(&htim1, &master) != HAL_OK)
		Error_Handler();
	slave.SlaveMode = TIM_SLAVEMODE_TRIGGER;
	slave.InputTrigger = TIM_TS_ITR0;
	if (HAL_TIM_SlaveConfigSynchro(&htim8, &slave) != HAL_OK)
		Error_Handler();

	for (uint8_t i = 0; i < SIGGEN_CHANNELS; i++){
		TIM_HandleTypeDef* htim = q_timer[i];
		uint32_t arr = htim->Init.Period;
		// high time = CCR / clock * 2 (counted up and down)
		uint32_t min = (uint32_t)((uint64_t)SIGGEN_MIN_PULSE_NS * tim1_clock / 2000000000u);

		for (uint8_t s = 0; s < 2; s++){
			set[s][i].ccr = &htim->Instance->CCR1 + q_channel[i] / 4u;	// TIM_CHANNEL_x = 0, 4, 8, 12
			set[s][i].half = arr / 2;
			set[s][i].swing = arr / 2 - min;		// usable range around 50 %
			set[s][i].min = min;
			set[s][i].max = arr - min;
		}
	}
	setMode(mode);
	setFrequency(frequency);

	__HAL_TIM_SET_COUNTER(&htim1, 0);
	__HAL_TIM_SET_COUNTER(&htim8, 0);
	// cycle counter for the run time measurement of isr()
	CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
	DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
	latency_max = 0;
	cycles_max = 0;

	active_generator = this;
	__HAL_TIM_CLEAR_FLAG(&htim1, TIM_FLAG_UPDATE);
	__HAL_TIM_ENABLE_IT(&htim1, TIM_IT_UPDATE);
	HAL_NVIC_SetPriority(TIM1_UP_TIM10_IRQn, IRQ_PRIO_SIGGEN, 0);	// highest, see main.h
	HAL_NVIC_EnableIRQ(TIM1_UP_TIM10_IRQn);

	// slave channels first (counter waits for the trigger), the first TIM1 channel starts both
	for (uint8_t i = 0; i < 4; i++)
		HAL_TIM_PWM_Start(&htim8, tim8_channels[i]);
	for (uint8_t i = 0; i < 2; i++)
		HAL_TIM_PWM_Start(&htim1, tim1_channels[i]);
}
//-----------------------------------------------------------------------------------------
/**
 * @brief called from the TIM1 update interrupt at SIGGEN_UPDATE_HZ
 * 		  advances the read position and writes the next compare values
 * 		  compiled with -O2 also in the debug build: shortest run time
 */
__attribute__((optimize("O2"))) void SignalGenerator::isr(){
	// diagnostics: TIM1 clocks since the update event (counter left 0 or ARR) and run time
	uint32_t start = DWT->CYCCNT;
	uint32_t count = TIM1->CNT;
	uint32_t latency = (TIM1->CR1 & TIM_CR1_DIR) ? TIM1->ARR - count : count;
	if (latency > latency_max)
		latency_max = latency;

	uint32_t pos = phase + increment;
	const int16_t* quarter = lut;			// NULL: square wave
	int32_t amp = amplitude;
	Channel* channel = set[active_set];

	phase = pos;
	for (uint8_t i = 0; i < SIGGEN_CHANNELS; i++){
		Channel* c = &channel[i];
		int32_t value;

		if (c->reference || !c->active){
			value = c->half;
			shape_error[i] = 0;
		}
		else {
			// accumulator: 2 bit quadrant, 8 bit position in the quarter table,
			// 15 bit position between two table values
			uint32_t p = pos + c->offset;
			uint32_t quadrant = p >> 30;
			uint32_t k = (p >> (32 - WAVE_LUT_BITS)) & (WAVE_QUARTER - 1);
			bool negative = quadrant >= 2;		// second half period: subtract from half
			int32_t magnitude;

			if (quarter){
				// rising quadrants count up from 0 degree, falling ones down from 90 degree;
				// interpolated towards the next point in that direction (no staircase at 1 Hz)
				uint32_t a = (quadrant & 1) ? WAVE_QUARTER - k : k;
				uint32_t b = (quadrant & 1) ? a - 1 : a + 1;
				int32_t frac = (p >> (32 - WAVE_LUT_BITS - 15)) & 0x7FFF;
				magnitude = quarter[a];
				magnitude += ((quarter[b] - magnitude) * frac) >> 15;
			}
			else {
				magnitude = WAVE_FULL;			// square: no table, no interpolation
			}
			magnitude = (magnitude * amp) >> 15;

			if (c->clip){
				// the limits are asymmetric and may lie on one side: clip the signed value
				int32_t sample = negative ? -magnitude : magnitude;
				if (sample > c->clip_top) sample = c->clip_top;
				else if (sample < c->clip_bottom) sample = c->clip_bottom;
				negative = sample < 0;
				magnitude = negative ? -sample : sample;
			}

			// scaled to the usable swing (half - min pulse): full amplitude reaches exactly
			// min / max, the limit below never cuts the waveform
			int32_t product = magnitude * c->swing;		// compare steps with 15 bit fraction
#if SIGGEN_NOISE_SHAPING
			// 1st order noise shaping: the rounding remainder of the last update is added
			// before rounding to the nearest step, so the error is the difference of two
			// remainders (high pass): in the signal band it averages out, its energy moves
			// towards the carrier where the output filter removes it
			int32_t target = ((int32_t)c->half << 15) + (negative ? -product : product);
			int32_t shaped = target + shape_error[i];
			value = (shaped + (1 << 14)) >> 15;
			shape_error[i] = shaped - (value << 15);	// -0.5 ... +0.5 step, next update
#else
			int32_t delta = product >> 15;
			value = negative ? c->half - delta : c->half + delta;
#endif
			if (value < c->min){ value = c->min; shape_error[i] = 0; }
			if (value > c->max){ value = c->max; shape_error[i] = 0; }
		}
		*c->ccr = value;
	}

	uint32_t cycles = DWT->CYCCNT - start;
	if (cycles > cycles_max)
		cycles_max = cycles;
}
//-----------------------------------------------------------------------------------------
/**
 * @brief
 * @return longest delay from the TIM1 update event to the start of isr() in us
 */
float SignalGenerator::getLatencyMaxUs(){
	return latency_max * 1e6f / tim1_clock;
}
//-----------------------------------------------------------------------------------------
/**
 * @brief
 * @return longest run time of isr() in us
 */
float SignalGenerator::getIsrMaxUs(){
	return cycles_max * 1e6f / SystemCoreClock;
}
//-----------------------------------------------------------------------------------------
/**
 * @brief selects six phase (60 degree) or three phase (120 degree + reference on Q4)
 * @param new_mode SIGGEN_SIX_PHASE or SIGGEN_THREE_PHASE
 */
void SignalGenerator::setMode(SiggenMode new_mode){
	mode = new_mode;
	for (uint8_t i = 0; i < SIGGEN_CHANNELS; i++)
		angle[i] = (mode == SIGGEN_SIX_PHASE) ? six_deg[i] : three_deg[i];
	applyChannels();
}
//-----------------------------------------------------------------------------------------
/**
 * @brief sets the phase angles of Q1 ... Q6, phase continuous; the reference keeps 50 %
 * @param degree  6 angles in degree, values >= 360 wrap around
 */
void SignalGenerator::setPhaseAngles(const uint16_t* degree){
	for (uint8_t i = 0; i < SIGGEN_CHANNELS; i++)
		angle[i] = degree[i] % 360;
	applyChannels();
}
//-----------------------------------------------------------------------------------------
/**
 * @brief selects the phases that follow the waveform, the others output 50 % duty
 * 		  phases the mode does not use are ignored
 * @param mask bit 0 = Q1 ... bit 5 = Q6
 */
void SignalGenerator::setActivePhases(uint8_t mask){
	phase_mask = mask;
	applyChannels();
}
//-----------------------------------------------------------------------------------------
/**
 * @brief limits the amplitude scaled waveform of the selected phases, every phase has
 * 		  its own limits
 * @param mask            bit 0 = Q1 ... bit 5 = Q6, 0 = no clipping
 * @param top_percent     6 upper limits, -100 ... 100 % of the full swing
 * @param bottom_percent  6 lower limits, -100 ... 100 %, below the upper limit
 */
void SignalGenerator::setClipping(uint8_t mask, const int8_t* top_percent, const int8_t* bottom_percent){
	for (uint8_t i = 0; i < SIGGEN_CHANNELS; i++){
		int32_t top = top_percent[i];
		int32_t bottom = bottom_percent[i];
		if (top > 100) top = 100;
		if (bottom < -100) bottom = -100;
		if (bottom > top) bottom = top;
		clip_top[i] = top * WAVE_FULL / 100;
		clip_bottom[i] = bottom * WAVE_FULL / 100;
	}
	clip_mask = mask;
	applyChannels();
}
//-----------------------------------------------------------------------------------------
/**
 * @brief phase offsets, reference and active flags from mode and phase mask
 *
 */
void SignalGenerator::applyChannels(){
	uint8_t available = availablePhases();
	uint32_t offset[SIGGEN_CHANNELS];

	// fill the set isr() does not read, then switch with one byte write: all channels change
	// in the same update and the update interrupt is never blocked
	// (called from the main loop only, isr() preempts it but never runs in between itself)
	uint8_t next = active_set ^ 1;
	Channel* channel = set[next];

	for (uint8_t i = 0; i < SIGGEN_CHANNELS; i++)
		offset[i] = PHASE_DEG(phaseDegree(i));
	for (uint8_t i = 0; i < SIGGEN_CHANNELS; i++){
		channel[i] = set[active_set][i];		// ccr, half, min, max
		channel[i].offset = offset[i];
		channel[i].reference = (mode == SIGGEN_THREE_PHASE && i == THREE_REFERENCE);
		channel[i].active = (available & phase_mask & (1u << i)) != 0;
		channel[i].clip = (clip_mask & (1u << i)) != 0;
		channel[i].clip_top = clip_top[i];
		channel[i].clip_bottom = clip_bottom[i];
	}
	__DMB();
	active_set = next;
	applyEnables();
}
//-----------------------------------------------------------------------------------------
/**
 * @brief selects the wave table, takes effect with the next update
 * @param wave SIGGEN_SINE, SIGGEN_SQUARE or SIGGEN_TRIANGLE
 */
void SignalGenerator::setWaveform(SiggenWave wave){
	// quarter tables for the symmetric waveforms; the square needs no table (and no
	// interpolation, it would turn the edge into a ramp of one table step)
	switch (wave){
		case SIGGEN_SQUARE:		lut = NULL;						break;	// no table needed
		case SIGGEN_TRIANGLE:	lut = wave_quarter_triangle;	break;
		default:				lut = wave_quarter_sine;		break;
	}
}
//-----------------------------------------------------------------------------------------
/**
 * @brief sets the output frequency, phase continuous
 * @param hz SIGGEN_FREQ_MIN_HZ ... SIGGEN_FREQ_MAX_HZ, values outside are limited
 */
void SignalGenerator::setFrequency(float hz){
	if (hz < SIGGEN_FREQ_MIN_HZ) hz = SIGGEN_FREQ_MIN_HZ;
	if (hz > SIGGEN_FREQ_MAX_HZ) hz = SIGGEN_FREQ_MAX_HZ;
	frequency = hz;
	increment = (uint32_t)(hz * 4294967296.0f / SIGGEN_UPDATE_HZ);	// 32 bit write is atomic
}
//-----------------------------------------------------------------------------------------
/**
 * @brief sets the modulation depth
 * @param fraction 0.0 (all channels 50 %) ... 1.0 (full usable swing: min pulse ... 100 %
 * 		  - min pulse, e.g. 4 ... 96 % duty at 20 kHz / 2 us)
 */
void SignalGenerator::setAmplitude(float fraction){
	if (fraction < 0.0f) fraction = 0.0f;
	if (fraction > 1.0f) fraction = 1.0f;
	amplitude = (int32_t)(fraction * 32767.0f);
}
//-----------------------------------------------------------------------------------------
/**
 * @brief switches the BTS7960 enable lines of the clusters used by the current mode
 * @param on true: outputs driven, false: all half bridges high impedance
 */
void SignalGenerator::enableOutputs(bool on){
	outputs_on = on;
	applyEnables();
}
//-----------------------------------------------------------------------------------------
/**
 * @brief a cluster is enabled when one of its two switches is active or the reference,
 * 		  an inactive switch in an enabled cluster outputs 50 % duty
 *
 */
void SignalGenerator::applyEnables(){
	static GPIO_TypeDef* const port[3] = { Enable_M1_GPIO_Port, Enable_M2_GPIO_Port, Enable_M3_GPIO_Port };
	static const uint16_t pin[3] = { Enable_M1_Pin, Enable_M2_Pin, Enable_M3_Pin };

	for (uint8_t m = 0; m < 3; m++){
		const Channel* channel = set[active_set];
		bool used = channel[2 * m].active || channel[2 * m].reference
				 || channel[2 * m + 1].active || channel[2 * m + 1].reference;
		HAL_GPIO_WritePin(port[m], pin[m], (outputs_on && used) ? GPIO_PIN_SET : GPIO_PIN_RESET);
	}
}
//-----------------------------------------------------------------------------------------
float SignalGenerator::getFrequency(){
	return frequency;
}
//-----------------------------------------------------------------------------------------
SiggenMode SignalGenerator::getMode(){
	return mode;
}
//-----------------------------------------------------------------------------------------
/**
 * @brief
 * @return mask of the phases the current mode can drive with the waveform
 */
uint8_t SignalGenerator::availablePhases(){
	return mode == SIGGEN_SIX_PHASE ? SIX_AVAILABLE : THREE_AVAILABLE;
}
//-----------------------------------------------------------------------------------------
/**
 * @param q 0 ... 5 = Q1 ... Q6
 * @return true if the switch follows the waveform
 */
bool SignalGenerator::isActive(uint8_t q){
	return q < SIGGEN_CHANNELS && set[active_set][q].active;
}
//-----------------------------------------------------------------------------------------
/**
 * @param q 0 ... 5 = Q1 ... Q6
 * @return true if the switch is the fixed 50 % reference
 */
bool SignalGenerator::isReference(uint8_t q){
	return q < SIGGEN_CHANNELS && set[active_set][q].reference;
}
//-----------------------------------------------------------------------------------------
/**
 * @param q 0 ... 5 = Q1 ... Q6
 * @return phase angle of the switch in degree for the current mode
 */
uint16_t SignalGenerator::phaseDegree(uint8_t q){
	if (q >= SIGGEN_CHANNELS)
		return 0;
	return angle[q];
}
//-----------------------------------------------------------------------------------------
/**
 * @brief TIM1 update interrupt, TIM10 is not used
 *
 */
extern "C" __attribute__((optimize("O2"))) void TIM1_UP_TIM10_IRQHandler(void){
	if (TIM1->SR & TIM_SR_UIF){
		TIM1->SR = ~TIM_SR_UIF;
		if (active_generator)
			active_generator->isr();
	}
}
