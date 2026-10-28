/*
 * signal_generator.hpp
 *
 *  Created on: Oct 22, 2026
 *      Author: Hartmut
 *
 *  Multiphase signal generator on 6 BTS7960 half bridges Q1 ... Q6
 *
 *  cluster  switch  pin   timer       enable
 *  M1       Q1      PC6   TIM8 CH1    Enable_M1
 *           Q2      PC7   TIM8 CH2
 *  M2       Q3      PC8   TIM8 CH3    Enable_M2
 *           Q4      PC9   TIM8 CH4
 *  M3       Q5      PA8   TIM1 CH1    Enable_M3
 *           Q6      PA9   TIM1 CH2
 *
 *  six phase:   Q1 ... Q6 at 0, 60, 120, 180, 240, 300 degree
 *  three phase: Q1, Q2, Q3 at 0, 120, 240 degree, Q4 reference 50 % duty, M3 disabled
 *
 *  Carrier: center aligned PWM, TIM1 is master, TIM8 is started by TIM1 TRGO so both
 *  run in phase; both are clocked with 180 MHz (APB2), all six channels have the same
 *  resolution (ARR 4500 at 20 kHz, ~12 bit). TIM3 is not used. The TIM1 update interrupt (twice per carrier period) advances a 32 bit
 *  phase accumulator; every channel reads at accumulator + its phase offset, overflow
 *  wraps around (circular buffer). The upper 2 bits are the quadrant: only 0 ... 90
 *  degree is stored (quarter table, see waveform_lut.h), falling quadrants read the
 *  table backwards, in the second half period the value is subtracted from 50 % duty
 *  instead of added. New compare values are preloaded and latched by both timers at
 *  the next update event.
 */

#ifndef INC_SIGNAL_GENERATOR_HPP_
#define INC_SIGNAL_GENERATOR_HPP_

#include "main.h"

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

// BTS7960 with R_SR = 0 Ohm (fastest slew rate): each output edge takes roughly 1 us
// (estimate, verify on the scope). Edges should stay below ~5 % of the carrier period
// and the carrier should be >= 100 x the highest output frequency (100 Hz):
// 20 kHz -> period 50 us (inaudible), both edges ~2 us = 4 % of the period;
// 200 carrier periods per output period at 100 Hz
// (with R_SR = 10 kOhm the edges take ~2 ... 3 us: SIGGEN_MIN_PULSE_NS 5000)
#define SIGGEN_CARRIER_HZ		20000u
#define SIGGEN_UPDATE_HZ		(2u * SIGGEN_CARRIER_HZ)	// update at both counter ends
#define SIGGEN_MIN_PULSE_NS		2000u		// shortest high / low time: about 2 edge times
											// (at 20 kHz: duty 4 ... 96 %); the waveform is
											// scaled into this range, 100 % amplitude reaches
											// exactly 4 / 96 %, nothing is cut off
#define SIGGEN_NOISE_SHAPING	1			// 1: 1st order noise shaping of the PWM rounding
											// (error moved out of the signal band, no bias),
											// 0: plain truncation
#define SIGGEN_FREQ_MIN_HZ		1.0f
#define SIGGEN_FREQ_MAX_HZ		100.0f
#define SIGGEN_CHANNELS			6

// BTS7960 current sense: I_IS = I_L / k_ILIS (k_ILIS ~ 8500), R_IS = 1 kOhm
// -> 8.5 A per volt at the ADC input
#define SIGGEN_R_IS_OHM			1000.0f
#define SIGGEN_K_ILIS			8500.0f

enum SiggenMode { SIGGEN_SIX_PHASE, SIGGEN_THREE_PHASE };
enum SiggenWave { SIGGEN_SINE, SIGGEN_SQUARE, SIGGEN_TRIANGLE };

class SignalGenerator{
private:
	typedef struct {
		volatile uint32_t* ccr;		// compare register of the timer channel
		uint16_t half;				// ARR / 2 = 50 % duty
		uint16_t swing;				// half - min: full amplitude reaches exactly min / max
		uint16_t min;				// lowest allowed compare value (min pulse)
		uint16_t max;				// highest allowed compare value
		uint32_t offset;			// phase offset in accumulator units (2^32 = 360 degree)
		bool reference;				// fixed 50 % duty
		bool active;				// follows the waveform
		bool clip;					// sample limited to clip_bottom ... clip_top
		int32_t clip_top;			// Q15 limits of the scaled sample, per channel
		int32_t clip_bottom;
	} Channel;

	// double buffered channel settings: isr() reads set[active_set], applyChannels() fills
	// the other set and switches active_set, so the update interrupt is never blocked
	Channel set[2][SIGGEN_CHANNELS];
	volatile uint8_t active_set;
	volatile uint32_t phase;		// read position, 2^32 = one period
	volatile uint32_t increment;	// phase step per update = f * 2^32 / SIGGEN_UPDATE_HZ
	const int16_t* volatile lut;	// quarter table of the active waveform, NULL: square
	volatile int32_t amplitude;		// Q15, 32767 = full modulation
	int32_t clip_top[SIGGEN_CHANNELS];		// Q15 clip limits of Q1 ... Q6, copied into the
	int32_t clip_bottom[SIGGEN_CHANNELS];	// channel sets by applyChannels()
	SiggenMode mode;
	uint8_t phase_mask;				// bit n = Qn+1 follows the waveform (if the mode allows it)
	uint8_t clip_mask;				// bit n = Qn+1 is clipped, 0 = clipping off
	uint16_t angle[SIGGEN_CHANNELS];	// phase angle in degree, set to the mode defaults by setMode()
	bool outputs_on;
	float frequency;
	uint32_t tim1_clock;				// Hz
	volatile uint32_t latency_max;		// TIM1 clocks from the update event to isr()
	volatile uint32_t cycles_max;		// CPU cycles of isr()
	int32_t shape_error[SIGGEN_CHANNELS];	// noise shaping: rounding remainder of the last
											// update, compare steps with 15 bit fraction

	void setupTimer(TIM_HandleTypeDef* htim, uint32_t timer_clock, const uint32_t* channels, uint8_t count);
	void applyChannels();
	void applyEnables();
protected:
public:
	SignalGenerator();
	void init();
	void isr();
	void setMode(SiggenMode new_mode);
	void setWaveform(SiggenWave wave);
	void setFrequency(float hz);
	void setAmplitude(float fraction);
	void setActivePhases(uint8_t mask);
	void setClipping(uint8_t mask, const int8_t* top_percent, const int8_t* bottom_percent);
	void setPhaseAngles(const uint16_t* degree);
	void enableOutputs(bool on);
	float getFrequency();
	SiggenMode getMode();
	uint8_t availablePhases();
	bool isActive(uint8_t q);
	bool isReference(uint8_t q);
	uint16_t phaseDegree(uint8_t q);
	float getLatencyMaxUs();
	float getIsrMaxUs();
};



#ifdef __cplusplus
}
#endif

#endif /* INC_SIGNAL_GENERATOR_HPP_ */
