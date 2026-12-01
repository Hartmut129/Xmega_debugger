/*
 * target_lines.h
 *
 *  additional DUT lines on the Arduino connector, see Wiring.txt
 *
 *  D3  PB3   AUX1        spare, input with pull up or output (PB3 is SWO: no SWO trace)
 *  D4  PB5   TARGET_PWR  output, 1 = DUT supply on (external high side switch)
 *  D5  PB4   TARGET_VCC  input with pull down, 1 = DUT supply present
 *  D6  PB10  AUX2        spare, input with pull up or output
 */

#ifndef INC_TARGET_LINES_H_
#define INC_TARGET_LINES_H_

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>

#define TARGET_AUX1		1
#define TARGET_AUX2		2

typedef enum {
	AUX_MODE_LOW,			// output low
	AUX_MODE_HIGH,			// output high
	AUX_MODE_INPUT			// input with pull up
} AuxMode;

/// @brief TARGET_PWR output low (DUT off), TARGET_VCC input, AUX1 / AUX2 inputs with pull up
void target_lines_init(void);

/// @brief switches TARGET_PWR
void target_power_set(bool on);

/// @brief level of the TARGET_PWR output
bool target_power_is_on(void);

/// @brief level of TARGET_VCC: true = DUT supply present
bool target_vcc_is_present(void);

/// @brief sets AUX1 or AUX2 to output low / high or input
///
/// @param aux_number  TARGET_AUX1 or TARGET_AUX2
/// @return false: unknown aux_number
bool target_aux_set(uint8_t aux_number, AuxMode mode);

/// @brief reads the level of AUX1 or AUX2
///
/// @param aux_number  TARGET_AUX1 or TARGET_AUX2
/// @param level       true = high
/// @return false: unknown aux_number
bool target_aux_read(uint8_t aux_number, bool* level);

#ifdef __cplusplus
}
#endif

#endif /* INC_TARGET_LINES_H_ */
