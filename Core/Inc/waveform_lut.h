/*
 * waveform_lut.h
 *
 *  Created on: Oct 22, 2026
 *      Author: Hartmut
 *
 *  Quarter wave tables: sine and triangle are symmetric, only 0 ... 90 degree is stored.
 *  A period has WAVE_LUT_SIZE steps, the index splits into quadrant and position k:
 *
 *  quadrant  angle          table index        sign
 *  0         0 ...  90      k        (up)      +
 *  1         90 ... 180     QUARTER - k (down) +
 *  2         180 ... 270    k        (up)      -
 *  3         270 ... 360    QUARTER - k (down) -
 *
 *  The square wave needs no table (NULL): full value, + in the first half period.
 */

#ifndef INC_WAVEFORM_LUT_H_
#define INC_WAVEFORM_LUT_H_

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stddef.h>

#define WAVE_LUT_BITS		10						// steps per period: index width
#define WAVE_LUT_SIZE		(1u << WAVE_LUT_BITS)	// 1024 steps per period
#define WAVE_QUARTER_BITS	(WAVE_LUT_BITS - 2)
#define WAVE_QUARTER		(1u << WAVE_QUARTER_BITS)	// 256 steps per quadrant
#define WAVE_FULL			32767					// Q15 peak value

// 0 ... 90 degree including the 90 degree point, Q15: 0 ... 32767, in waveform_lut.c
extern const int16_t wave_quarter_sine[WAVE_QUARTER + 1];
extern const int16_t wave_quarter_triangle[WAVE_QUARTER + 1];

//----------------------------------------------------------------------------------
/// @brief value of a waveform from its quarter table (without interpolation)
///
/// @param quarter  quarter table, NULL for the square wave
/// @param index    0 ... WAVE_LUT_SIZE - 1, position in the period
/// @return Q15: -32767 ... 32767
static inline int32_t wave_value(const int16_t* quarter, uint32_t index)
{
	uint32_t quadrant = (index >> WAVE_QUARTER_BITS) & 3;
	uint32_t k = index & (WAVE_QUARTER - 1);
	int32_t magnitude;

	if (quarter == NULL)
		magnitude = WAVE_FULL;
	else
		magnitude = quarter[(quadrant & 1) ? WAVE_QUARTER - k : k];	// falling half: count down
	return (quadrant & 2) ? -magnitude : magnitude;					// second half: negative
}

#ifdef __cplusplus
}
#endif

#endif /* INC_WAVEFORM_LUT_H_ */
