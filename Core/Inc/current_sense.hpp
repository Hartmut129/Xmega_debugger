/*
 * current_sense.hpp
 *
 *  Created on: Oct 23, 2026
 *      Author: Hartmut
 *
 *  Current sensing of the BTS7960 half bridges Q1 ... Q6 via their IS outputs
 *
 *  switch  IS pin  ADC channel  converted by
 *  Q1      PC0     IN10         ADC1 rank 1
 *  Q2      PC1     IN11         ADC2 rank 1
 *  Q3      PC2     IN12         ADC3 rank 1
 *  Q4      PC3     IN13         ADC1 rank 2
 *  Q5      PC4     IN14         ADC2 rank 2
 *  Q6      PC5     IN15         ADC3 rank 2
 *
 *  The BTS7960 delivers a sense current only while its high side switch is on. With the
 *  center aligned PWM the on time of every high side is centered at counter 0, so all
 *  six senses are sampled there at once: TIM1 channel 3 (internal, no pin) runs in PWM1
 *  mode, its OC3REF rises SENSE_LEAD_NS before counter 0 and triggers ADC1. ADC1, ADC2
 *  and ADC3 work in triple regular simultaneous mode, each converts two channels, so the
 *  samples lie within +-1 us around the center of the on time. The generator's minimum
 *  pulse (SIGGEN_MIN_PULSE_NS, 2 us) keeps every high side on for at least +-1 us there.
 *
 *  DMA2 stream 0 moves the results (ADC common data register, DMA mode 1: Q1 ... Q6 per
 *  trigger) into a circular double buffer; the half / complete interrupts accumulate
 *  the squares, every SENSE_WINDOW_MS the RMS and peak values are updated.
 *  Call init() after SignalGenerator::init() (it reprograms TIM1).
 */

#ifndef INC_CURRENT_SENSE_HPP_
#define INC_CURRENT_SENSE_HPP_

#include "main.h"
#include "signal_generator.hpp"

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

#define SENSE_SETS			64			// trigger sets per DMA buffer half (3.2 ms at 20 kHz): the
										// lowest priority interrupt may be delayed this long
#define SENSE_WINDOW_MS		100			// RMS / peak update interval
#define SENSE_SAMPLE_CYCLES	15			// ADC sample time, 1 kOhm source needs >= 15 cycles
#define SENSE_FAULT_RAW		4000		// IS above ~3.2 V: BTS7960 fault current (4.5 mA nominal)
#define SENSE_VREF			3.3f

class CurrentSense{
private:
	volatile uint16_t buffer[2 * SENSE_SETS * SIGGEN_CHANNELS];	// DMA double buffer, Q1 ... Q6 per set
	uint64_t square_sum[SIGGEN_CHANNELS];	// sum of raw^2 in the current window
	uint16_t peak_raw[SIGGEN_CHANNELS];		// highest raw value in the current window
	uint16_t fault_count[SIGGEN_CHANNELS];	// samples at the fault level in the current window
	uint32_t samples;						// sets in the current window
	volatile uint32_t total_sets;			// all sets since init (one per carrier period)
	volatile float rms[SIGGEN_CHANNELS];	// load current in A, updated every SENSE_WINDOW_MS
	volatile float peak[SIGGEN_CHANNELS];
	volatile bool fault[SIGGEN_CHANNELS];

	void accumulate(const volatile uint16_t* data);
protected:
public:
	CurrentSense();
	void init();
	void dmaHalf(bool second_half);
	float getRms(uint8_t q);
	float getPeak(uint8_t q);
	bool isFault(uint8_t q);
	uint32_t getSets();
};



#ifdef __cplusplus
}
#endif

#endif /* INC_CURRENT_SENSE_HPP_ */
