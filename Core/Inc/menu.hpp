/*
 * menu.hpp
 *
 *  Created on: Oct 22, 2026
 *      Author: Hartmut
 *
 *  Menu on the ILI9341 (landscape 320 x 240) for the signal generator
 *
 *  one screen per waveform: sine, square, triangle
 *  each screen shows the active phases in their colors with their phase shift
 *  and the fields amplitude, frequency, phases; sine and triangle also clip on / off
 *  and clip settings; every waveform keeps its own settings, the shown screen is
 *  the active waveform
 *
 *  SW1 output on: run screen with the plot, the active settings, the active phases and
 *      their RMS currents (updated every 250 ms); the encoder changes the frequency
 *      immediately (accelerated), all other inputs are ignored there,
 *      SW1 again: output off, back to the setup screen (not on the clip screen)
 *  browse:  SW3 previous screen, SW4 next screen, SW5 start editing
 *  select:  encoder moves the field selection, SW6 edits the field (settings: opens
 *           the clip screen), SW5 ends editing
 *  edit:    amplitude / frequency: encoder changes the value (accelerated: faster turning, bigger steps)
 *           phases: SW3 / SW4 select Q1 ... Q6, encoder right on, left off
 *           angles: SW3 / SW4 select Q1 ... Q6, encoder changes the angle, each phase
 *                   stays between the angles of its neighbours (order around the circle)
 *           clip: encoder right on, left off
 *           SW6 saves and goes back to select, SW5 discards and ends editing
 *  clip screen (sine, triangle): every phase has its own limits
 *           waveform with clipping and the two limit lines of the selected phase,
 *           table of the top / bottom limits of all phases
 *           SW3 / SW4 select the phase (column), SW1 top, SW2 bottom limit (row),
 *           encoder changes the selected limit, SW6 clipping of that phase on / off
 *           SW5 back to the waveform screen; changes apply immediately
 */

#ifndef INC_MENU_HPP_
#define INC_MENU_HPP_

#include "pushbutton.hpp"
#include "encoder.hpp"
#include "signal_generator.hpp"
#include "current_sense.hpp"

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

#define MENU_SCREENS		3		// sine, square, triangle

class Menu{
private:
	enum State { BROWSE, SELECT, EDIT, CLIP_SCREEN, RUN };
	enum Field { F_AMPLITUDE, F_FREQUENCY, F_PHASES, F_ANGLES, F_CLIP, F_SETTINGS };
	enum ClipLimit { CLIP_TOP, CLIP_BOTTOM };

	typedef struct {
		uint8_t amplitude;		// percent, 0 ... 100
		uint16_t frequency;		// 0.1 Hz, 100 ... 1000
		uint8_t phases;			// bit 0 = Q1 ... bit 5 = Q6
		uint16_t angle[SIGGEN_CHANNELS];	// phase angle of Q1 ... Q6 in degree
		bool clip_on;			// clipping enabled (sine and triangle)
		int8_t clip_top[SIGGEN_CHANNELS];		// per phase, percent of the full swing, -100 ... 100
		int8_t clip_bottom[SIGGEN_CHANNELS];
		uint8_t clip_phases;	// phases that are clipped, bit 0 = Q1 ... bit 5 = Q6
	} Settings;

	PushButton& sw1;			// output on / off, clip screen: top limit
	PushButton& sw2;			// clip screen: bottom limit
	PushButton& sw3;			// previous
	PushButton& sw4;			// next
	PushButton& sw5;			// edit / toggle / back
	Roatry_Encoder& knob;		// values, SW6: confirm / toggle
	SignalGenerator& gen;
	CurrentSense& sense;

	Settings settings[MENU_SCREENS];
	uint8_t screen;
	State state;
	State run_return;			// setup state to return to when the output is switched off
	Field field;				// selected field in SELECT and EDIT
	uint16_t edit_value;		// value of the field being edited, applied with SW6
	uint8_t edit_cursor;		// selected phase while editing phases or angles
	uint16_t edit_angle[SIGGEN_CHANNELS];	// angles being edited, applied with SW6
	uint32_t last_turn;			// HAL_GetTick() of the last encoder detent
	uint32_t turn_interval;		// smoothed ms per detent, selects the acceleration level
	ClipLimit clip_limit;		// limit changed by the encoder on the clip screen
	uint8_t clip_cursor;		// selected phase on the clip screen
	uint32_t last_current;		// HAL_GetTick() of the last current display update
	bool plot_pending;			// run screen: frequency changed, plot not redrawn yet
	bool output_on;
	bool remote_changed;		// a remote setter changed something, redraw in update()

	void remoteChanged();
	uint8_t fieldCount();
	bool isSelected(Field f);
	bool isEditing(Field f);
	void startEdit();
	void saveEdit();
	uint8_t nextPhase(uint8_t from, bool right);
	void apply();
	void drawScreen();
	void drawHeader();
	void drawOutput();
	void drawPlot(bool clip_view);
	void drawFields();
	void drawPhases();
	void drawClipRow();
	void drawRunScreen();
	void drawRunSettings();
	void drawCurrents();
	void drawFooter();
	void drawClipScreen();
	void drawClipValues();
	void drawClipPhases();
	void step(int32_t detents, uint8_t accel);
	void stepClip(int32_t detents, uint8_t accel);
	void stepAngle(int32_t detents, uint8_t accel);
protected:
public:
	Menu(PushButton& sw1, PushButton& sw2, PushButton& sw3, PushButton& sw4, PushButton& sw5,
		 Roatry_Encoder& knob, SignalGenerator& gen, CurrentSense& sense);
	void splash();
	void init();
	void update();

	// remote control (USB): the setters check the same limits as the menu, apply valid
	// values to the generator at once and return false without a change otherwise;
	// the parameters belong to the shown waveform screen; a local edit in progress is
	// discarded, the display is redrawn once in the next update()
	bool hasClipping();
	uint8_t getWave();
	bool setWave(uint8_t wave);					// 0 sine, 1 square, 2 triangle
	bool getOutput();
	void setOutput(bool on);					// like SW1: run screen / setup screen
	uint8_t getAmplitude();
	bool setAmplitude(int32_t percent);			// 0 ... 100
	uint16_t getFrequency();
	bool setFrequency(int32_t decihertz);		// 0.1 Hz units, 10 ... 1000
	uint8_t getPhases();
	bool setPhases(uint8_t mask);				// bit 0 = Q1, only phases of the mode
	uint16_t getAngle(uint8_t q);
	bool setAngles(const uint16_t* angle);		// 6 angles, order around the circle kept
	bool getClip();
	bool setClip(bool on);						// sine and triangle only
	int8_t getClipTop(uint8_t q);				// limits of phase q (0 = Q1)
	int8_t getClipBottom(uint8_t q);
	bool setClipLimits(const int8_t* top, const int8_t* bottom);	// 6 phases, -100 ... 100,
																	// top > bottom per phase
	uint8_t getClipPhases();
	bool setClipPhases(uint8_t mask);
};



#ifdef __cplusplus
}
#endif

#endif /* INC_MENU_HPP_ */
