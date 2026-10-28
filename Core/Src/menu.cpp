/*
 * menu.cpp
 *
 *  Created on: Oct 22, 2026
 *      Author: Hartmut
 */

#include "menu.hpp"
#include "waveform_lut.h"
#include "iwdg.h"
#include <string.h>

extern "C"{
#include "ILI9341_Driver.h"
}

#define LCD_WIDTH		320			// landscape
#define LCD_HEIGHT		240
#define LCD_MAX_CHARS	(LCD_WIDTH / 8)	// font is 8 x 16
#define SPLASH_MS		2000		// time the splash screen is shown

#define HEADER_H		28			// title bar
#define PLOT_X0			8			// waveform frame
#define PLOT_X1			311
#define PLOT_Y0			34
#define PLOT_Y1			144
// time window of the plot, switched in decades so 1 ... 10 periods are visible:
// 1 ... 9.9 Hz: 1000 ms, 10 ... 100 Hz: 100 ms; time marks at 1/10 of the window
#define PLOT_WINDOW_SLOW_MS	1000
#define PLOT_WINDOW_FAST_MS	100
#define PLOT_WINDOW_SWITCH	100		// 0.1 Hz units: from 10 Hz on the short window
#define PLOT_TICKS			10
#define COL_LABEL		16
#define COL_VALUE		96
#define COL_SETTINGS	160			// "Settings" field in the clip row
#define VALUE_CHARS		9
#define PHASE_DX		36			// spacing of Q1 ... Q6 in the phase fields

// waveform screen
#define ROW_AMP_FREQ	150			// amplitude and frequency in one row
#define COL_AMP_VALUE	56
#define COL_FREQ_LABEL	152
#define COL_FREQ_VALUE	192
#define ROW_PHASES		168
#define ROW_ANGLES		186			// phase angle under each phase
#define ROW_CLIP		204			// clip on / off and settings (sine, triangle)
#define ROW_FOOTER		222

// clip screen
#define ROW_CLIP_TOP	150
#define ROW_CLIP_BOTTOM	168
#define ROW_CLIP_PHASES	186

// run screen (output on)
#define ROW_RUN_SETTINGS	150		// active settings in one row
#define ROW_RUN_PHASES		168		// active phases
#define ROW_RUN_ANGLES		186
#define ROW_RUN_CURRENT		204		// RMS current under each active phase
#define CURRENT_UPDATE_MS	250
#define RUN_PLOT_DELAY_MS	200		// plot redraw after the knob rests this long
#define ROW_FOOTER_1	204
#define ROW_FOOTER_2	222

#define AMPLITUDE_MAX	100			// percent
#define FREQ_MIN		((uint16_t)(SIGGEN_FREQ_MIN_HZ * 10))	// 0.1 Hz units
#define FREQ_MAX		((uint16_t)(SIGGEN_FREQ_MAX_HZ * 10))
#define CLIP_LIMIT		100			// clip limits -100 ... 100 % of the full swing
// encoder acceleration: the step per detent grows with the turning speed
// one grip turns the knob about 3/4 revolution (~15 detents at 20 detents per revolution),
// a fast grip covers the whole range of a value; changing the grip keeps the speed
#define ACCEL_LEVELS	5
#define ACCEL_HOLD_MS	250			// longer pauses (changing the grip) keep the current level
#define ACCEL_RESET_MS	700			// pause after which the next detent starts at level 0
static const uint16_t accel_interval_ms[ACCEL_LEVELS - 1] = { 120, 60, 35, 20 };	// ms per detent for level 1 ... 4
static const uint8_t accel_amplitude[ACCEL_LEVELS] = { 1, 2, 5, 8, 10 };		// percent
static const uint8_t accel_frequency[ACCEL_LEVELS] = { 1, 5, 20, 50, 100 };	// 0.1 Hz: 0.1, 0.5, 2, 5, 10 Hz
static const uint8_t accel_angle[ACCEL_LEVELS]     = { 1, 2, 5, 10, 20 };		// degree
static const uint8_t accel_clip[ACCEL_LEVELS]      = { 1, 2, 5, 10, 15 };		// percent
#define ENCODER_DIR		1			// -1 if turning clockwise decreases the values

static const char* const screen_name[MENU_SCREENS] = { "SINE", "SQUARE", "TRIANGLE" };
static const SiggenWave screen_wave[MENU_SCREENS] = { SIGGEN_SINE, SIGGEN_SQUARE, SIGGEN_TRIANGLE };
static const int16_t* const screen_lut[MENU_SCREENS] = { wave_quarter_sine, NULL, wave_quarter_triangle };	// square: no table
static const bool screen_clipping[MENU_SCREENS] = { true, false, true };		// square has no clipping
static const uint16_t phase_color[SIGGEN_CHANNELS] = { YELLOW, GREEN, CYAN, MAGENTA, ORANGE, WHITE };	// Q1 ... Q6
#define START_PHASES	0x15		// Q1, Q3, Q5: 0, 120, 240 degree in six phase mode
#define START_CLIP		80			// start values of the clip limits: +80 % / -80 %
#define LINE_SELECTED	RED			// clip limit changed by the encoder
#define LINE_OTHER		LIGHTGREY

//----------------------------------------------------------------------------------
/// @brief draws text in a fixed width field, the rest of the field is cleared
///
/// @param x, y        top left corner
/// @param color       text color
/// @param background  background color
/// @param text        string to draw
/// @param width       field width in characters
static void lcd_text(unsigned int x, unsigned int y, unsigned int color, unsigned int background, const char* text, uint8_t width)
{
	char field[LCD_MAX_CHARS + 1];
	uint8_t i = 0;

	if (width > LCD_MAX_CHARS)
		width = LCD_MAX_CHARS;
	for (; i < width && text[i]; i++)
		field[i] = text[i];
	for (; i < width; i++)
		field[i] = ' ';
	field[i] = '\0';

	ILI9341_Draw_String(x, y, color, background, field, 2);
}
//----------------------------------------------------------------------------------
/// @brief draws text horizontally centered
static void lcd_text_centered(unsigned int y, unsigned int color, unsigned int background, const char* text)
{
	uint8_t len = strlen(text);
	if (len > LCD_MAX_CHARS)
		len = LCD_MAX_CHARS;
	lcd_text((LCD_WIDTH - len * 8) / 2, y, color, background, text, len);
}
//----------------------------------------------------------------------------------
/// @brief writes an unsigned number as decimal text
/// @return pointer behind the last digit
static char* put_number(char* dst, uint16_t value)
{
	char digits[5];
	uint8_t n = 0;

	do {
		digits[n++] = '0' + value % 10;
		value /= 10;
	} while (value);
	while (n)
		*dst++ = digits[--n];
	*dst = '\0';
	return dst;
}
//----------------------------------------------------------------------------------
/// @brief "100 %"
static void format_amplitude(char* dst, uint16_t percent)
{
	strcpy(put_number(dst, percent), " %");
}
//----------------------------------------------------------------------------------
/// @brief "+80 %", "-80 %", "0 %"
static void format_signed(char* dst, int16_t percent)
{
	if (percent > 0)
		*dst++ = '+';
	else if (percent < 0){
		*dst++ = '-';
		percent = -percent;
	}
	strcpy(put_number(dst, percent), " %");
}
//----------------------------------------------------------------------------------
/// @brief "50.0 Hz" from 0.1 Hz units
static void format_frequency(char* dst, uint16_t decihertz)
{
	dst = put_number(dst, decihertz / 10);
	*dst++ = '.';
	*dst++ = '0' + decihertz % 10;
	strcpy(dst, " Hz");
}

//-----------------------------------------------------------------------------------------
/**
 * @brief every waveform starts with 100 % amplitude, 50 Hz and three phases at 120 degree,
 * 		  clipping off (limits +-80 %, all phases selected), outputs off
 *
 */
Menu::Menu(PushButton& sw1, PushButton& sw2, PushButton& sw3, PushButton& sw4, PushButton& sw5,
		   Roatry_Encoder& knob, SignalGenerator& gen, CurrentSense& sense)
	: sw1(sw1), sw2(sw2), sw3(sw3), sw4(sw4), sw5(sw5), knob(knob), gen(gen), sense(sense){
	for (uint8_t i = 0; i < MENU_SCREENS; i++){
		settings[i].amplitude = AMPLITUDE_MAX;
		settings[i].frequency = 500;
		settings[i].phases = START_PHASES;
		settings[i].clip_on = false;
		for (uint8_t q = 0; q < SIGGEN_CHANNELS; q++){
			settings[i].clip_top[q] = START_CLIP;
			settings[i].clip_bottom[q] = -START_CLIP;
		}
		settings[i].clip_phases = 0x3F;
	}
	screen = 0;
	state = BROWSE;
	run_return = BROWSE;
	field = F_AMPLITUDE;
	edit_value = 0;
	edit_cursor = 0;
	last_turn = 0;
	turn_interval = ACCEL_RESET_MS;
	clip_limit = CLIP_TOP;
	clip_cursor = 0;
	last_current = 0;
	plot_pending = false;
	output_on = false;
	remote_changed = false;
}
//-----------------------------------------------------------------------------------------
/**
 * @brief shows the splash screen for SPLASH_MS, keeps the watchdog alive meanwhile
 *
 */
void Menu::splash(){
	ILI9341_Fill_Screen(BLACK);
	ILI9341_Draw_Empty_Rectangle(YELLOW, 4, 4, LCD_WIDTH - 5, LCD_HEIGHT - 5);

	ILI9341_Draw_Filled_Rectangle(NAVY, 12, 24, LCD_WIDTH - 13, 84);
	lcd_text_centered(34, WHITE, NAVY, "SERVO CNC");
	lcd_text_centered(58, WHITE, NAVY, "3 Achsen");

	lcd_text_centered(98, LIGHTGREY, BLACK, "NUCLEO-F446RE");
	lcd_text_centered(120, LIGHTGREY, BLACK, __DATE__);

	// encoder knob symbol
	ILI9341_Draw_Circle(LCD_WIDTH / 2, 172, 28, DARKGREY, 1);
	ILI9341_Draw_Circle(LCD_WIDTH / 2, 172, 28, YELLOW, 0);
	ILI9341_Draw_Filled_Rectangle(YELLOW, LCD_WIDTH / 2 - 2, 148, LCD_WIDTH / 2 + 2, 164);

	lcd_text_centered(210, DARKGREY, BLACK, "starting ...");

	uint32_t start = HAL_GetTick();
	while (HAL_GetTick() - start < SPLASH_MS)
		HAL_IWDG_Refresh(&hiwdg);
}
//-----------------------------------------------------------------------------------------
/**
 * @brief switches the outputs off, applies the first screen and draws it
 * 		  call after SignalGenerator::init()
 */
void Menu::init(){
	output_on = false;
	gen.enableOutputs(false);
	for (uint8_t i = 0; i < MENU_SCREENS; i++)		// start angles from the generator mode
		for (uint8_t q = 0; q < SIGGEN_CHANNELS; q++)
			settings[i].angle[q] = gen.phaseDegree(q);
	apply();
	drawScreen();
}
//-----------------------------------------------------------------------------------------
/**
 * @brief polls the buttons and runs the menu, call regularly from the main loop
 *
 */
void Menu::update(){
	// remote changes (USB): one redraw for all commands of a line
	if (remote_changed){
		remote_changed = false;
		if (state == RUN)
			drawRunScreen();
		else
			drawScreen();
	}

	sw1.service();
	sw2.service();
	sw3.service();
	sw4.service();
	sw5.service();
	knob.service();

	// read every event each pass so none is left over for a later state
	bool sw1_click = sw1.pressed();
	bool sw2_click = sw2.pressed();
	bool sw3_click = sw3.pressed();
	bool sw4_click = sw4.pressed();
	bool sw5_click = sw5.pressed();
	bool sw6_click = knob.buttonPressed();
	sw1.longPressed(); sw1.repeat();
	sw2.longPressed(); sw2.repeat();
	sw3.longPressed(); sw3.repeat();
	sw4.longPressed(); sw4.repeat();
	sw5.longPressed(); sw5.repeat();
	knob.buttonLongPressed();

	// encoder detents since the last pass; the smoothed time per detent selects the
	// acceleration level: a short pause (new grip) keeps it, a long pause resets it so
	// fine adjustment starts with the small step
	int32_t turn = knob.getDelta() * ENCODER_DIR;
	uint8_t accel = 0;
	if (turn != 0){
		uint32_t now = HAL_GetTick();
		uint32_t elapsed = now - last_turn;
		uint32_t detents = (turn > 0) ? turn : -turn;
		last_turn = now;

		if (elapsed > ACCEL_RESET_MS)
			turn_interval = ACCEL_RESET_MS;
		else if (elapsed <= ACCEL_HOLD_MS)
			turn_interval = (turn_interval + elapsed / detents) / 2;	// fast ramp up and down
		// between hold and reset: changing the grip, keep the speed
		while (accel < ACCEL_LEVELS - 1 && turn_interval < accel_interval_ms[accel])
			accel++;
	}

	// SW1 switches the output on and shows the run screen (from every state except the
	// clip screen, where SW1 selects the top limit); SW1 again switches it off and
	// returns to the setup screen in the state it was left
	if (sw1_click && state != CLIP_SCREEN){
		output_on = (state != RUN);
		gen.enableOutputs(output_on);
		if (output_on){
			run_return = state;
			state = RUN;
			drawRunScreen();
		}
		else {
			state = run_return;
			drawScreen();
		}
		return;
	}

	switch (state){
	case RUN:
		// output on: the encoder changes the frequency immediately (accelerated), all other
		// inputs are ignored; the plot follows when the knob rests for RUN_PLOT_DELAY_MS
		if (turn != 0){
			Settings* s = &settings[screen];
			int32_t value = (int32_t)s->frequency + turn * accel_frequency[accel];
			if (value < FREQ_MIN) value = FREQ_MIN;
			if (value > FREQ_MAX) value = FREQ_MAX;
			if (value != s->frequency){
				s->frequency = value;
				gen.setFrequency(value / 10.0f);
				drawRunSettings();
				plot_pending = true;
			}
		}
		if (plot_pending && HAL_GetTick() - last_turn >= RUN_PLOT_DELAY_MS){
			plot_pending = false;
			drawPlot(false);
		}
		if (HAL_GetTick() - last_current >= CURRENT_UPDATE_MS){
			last_current = HAL_GetTick();
			drawCurrents();
		}
		break;

	case BROWSE:
		if (sw3_click || sw4_click){
			screen = sw4_click ? (screen + 1) % MENU_SCREENS : (screen + MENU_SCREENS - 1) % MENU_SCREENS;
			apply();
			drawScreen();
		}
		else if (sw5_click){
			state = SELECT;
			field = F_AMPLITUDE;
			drawFields();
			drawFooter();
		}
		break;

	case SELECT:
		if (sw5_click){
			state = BROWSE;						// end editing
			drawFields();
			drawFooter();
		}
		else if (sw6_click){
			startEdit();
		}
		else if (turn != 0){
			// encoder right: next field down, wraps around
			int32_t f = ((int32_t)field + turn) % fieldCount();
			if (f < 0)
				f += fieldCount();
			field = (Field)f;
			drawFields();
			drawFooter();
		}
		break;

	case EDIT:
		if (sw5_click){
			state = BROWSE;						// end editing, the edited value is discarded
			drawFields();
			drawFooter();
			break;
		}
		if (sw6_click){
			saveEdit();
			break;
		}

		switch (field){
		case F_AMPLITUDE:
		case F_FREQUENCY:
			if (turn != 0){
				step(turn, accel);
				drawFields();
			}
			break;
		case F_PHASES:
			if (sw3_click || sw4_click)
				edit_cursor = nextPhase(edit_cursor, sw4_click);
			if (turn > 0)
				edit_value |= 1u << edit_cursor;		// encoder right: phase on
			else if (turn < 0)
				edit_value &= ~(1u << edit_cursor);		// encoder left: phase off
			if (sw3_click || sw4_click || turn != 0)
				drawPhases();
			break;
		case F_ANGLES:
			if (sw3_click || sw4_click)
				edit_cursor = nextPhase(edit_cursor, sw4_click);
			if (turn != 0)
				stepAngle(turn, accel);
			if (sw3_click || sw4_click || turn != 0)
				drawPhases();
			break;
		case F_CLIP:
			if (turn != 0){
				edit_value = (turn > 0);				// encoder right: on, left: off
				drawClipRow();
			}
			break;
		default:
			break;
		}
		break;

	case CLIP_SCREEN:
		if (sw1_click || sw2_click){
			clip_limit = sw1_click ? CLIP_TOP : CLIP_BOTTOM;
			drawClipValues();
			drawPlot(true);						// selected limit line in red
		}
		if (turn != 0){
			stepClip(turn, accel);
			apply();
			drawClipValues();
			drawPlot(true);
		}
		if (sw3_click || sw4_click){
			clip_cursor = nextPhase(clip_cursor, sw4_click);		// column of the limit table
			drawClipValues();
			drawClipPhases();
			drawPlot(true);						// limit lines of the selected phase
		}
		if (sw6_click){
			settings[screen].clip_phases ^= 1u << clip_cursor;		// clipping of this phase on / off
			apply();
			drawClipValues();
			drawClipPhases();
			drawPlot(true);
		}
		if (sw5_click){
			state = SELECT;						// back to the settings field
			field = F_SETTINGS;
			drawScreen();
		}
		break;
	}
}
//-----------------------------------------------------------------------------------------
/**
 * @brief SW6 in SELECT: copies the value of the selected field into the edit buffer,
 * 		  the settings field opens the clip screen instead
 */
void Menu::startEdit(){
	Settings* s = &settings[screen];

	if (field == F_SETTINGS){
		state = CLIP_SCREEN;
		clip_limit = CLIP_TOP;
		clip_cursor = nextPhase(SIGGEN_CHANNELS - 1, true);	// first phase the mode can use
		drawClipScreen();
		return;
	}

	switch (field){
	case F_AMPLITUDE:	edit_value = s->amplitude;		break;
	case F_FREQUENCY:	edit_value = s->frequency;		break;
	case F_PHASES:		edit_value = s->phases;			break;
	case F_CLIP:		edit_value = s->clip_on;		break;
	case F_ANGLES:
		for (uint8_t q = 0; q < SIGGEN_CHANNELS; q++)
			edit_angle[q] = s->angle[q];
		break;
	default:
		break;
	}
	edit_cursor = nextPhase(SIGGEN_CHANNELS - 1, true);		// first phase the mode can use
	state = EDIT;
	drawFields();
	drawFooter();
}
//-----------------------------------------------------------------------------------------
/**
 * @brief SW6 in EDIT: stores the edited value, sends it to the generator and goes back
 * 		  to the field selection
 */
void Menu::saveEdit(){
	Settings* s = &settings[screen];

	switch (field){
	case F_AMPLITUDE:	s->amplitude = edit_value;			break;
	case F_FREQUENCY:	s->frequency = edit_value;			break;
	case F_PHASES:		s->phases = edit_value;				break;
	case F_CLIP:		s->clip_on = (edit_value != 0);		break;
	case F_ANGLES:
		for (uint8_t q = 0; q < SIGGEN_CHANNELS; q++)
			s->angle[q] = edit_angle[q];
		break;
	default:
		break;
	}
	apply();
	drawPlot(false);
	state = SELECT;
	drawFields();
	drawFooter();
}
//-----------------------------------------------------------------------------------------
/**
 * @brief
 * @return number of fields of the current waveform (clip fields only for sine, triangle)
 */
uint8_t Menu::fieldCount(){
	return hasClipping() ? F_SETTINGS + 1 : F_ANGLES + 1;
}
//-----------------------------------------------------------------------------------------
/**
 * @param f field
 * @return true if the field is selected (in SELECT or EDIT)
 */
bool Menu::isSelected(Field f){
	return (state == SELECT || state == EDIT) && field == f;
}
//-----------------------------------------------------------------------------------------
/**
 * @param f field
 * @return true if the field is being edited
 */
bool Menu::isEditing(Field f){
	return state == EDIT && field == f;
}
//-----------------------------------------------------------------------------------------
/**
 * @brief
 * @return true if the current waveform has clipping (sine, triangle)
 */
bool Menu::hasClipping(){
	return screen_clipping[screen];
}
//-----------------------------------------------------------------------------------------
/**
 * @brief next phase the mode can use, wraps around
 * @param from   current phase 0 ... 5
 * @param right  true: towards Q6, false: towards Q1
 * @return phase 0 ... 5
 */
uint8_t Menu::nextPhase(uint8_t from, bool right){
	uint8_t available = gen.availablePhases();
	uint8_t q = from;

	for (uint8_t i = 0; i < SIGGEN_CHANNELS; i++){
		q = right ? (q + 1) % SIGGEN_CHANNELS : (q + SIGGEN_CHANNELS - 1) % SIGGEN_CHANNELS;
		if (available & (1u << q))
			return q;
	}
	return from;
}
//-----------------------------------------------------------------------------------------
/**
 * @brief changes the edited value by encoder detents
 * @param detents  positive: increase, negative: decrease
 * @param accel    acceleration level 0 ... ACCEL_LEVELS - 1
 */
void Menu::step(int32_t detents, uint8_t accel){
	int32_t min, max, size;

	if (field == F_AMPLITUDE){
		min = 0;
		max = AMPLITUDE_MAX;
		size = accel_amplitude[accel];
	}
	else {
		min = FREQ_MIN;
		max = FREQ_MAX;
		size = accel_frequency[accel];
	}

	int32_t value = (int32_t)edit_value + detents * size;
	if (value < min) value = min;
	if (value > max) value = max;
	edit_value = value;
}
//-----------------------------------------------------------------------------------------
/**
 * @brief changes the selected clip limit of the selected phase, top stays above bottom
 * @param detents  positive: up, negative: down
 * @param accel    acceleration level 0 ... ACCEL_LEVELS - 1
 */
void Menu::stepClip(int32_t detents, uint8_t accel){
	Settings* s = &settings[screen];
	int8_t* top = &s->clip_top[clip_cursor];
	int8_t* bottom = &s->clip_bottom[clip_cursor];
	int32_t value = (clip_limit == CLIP_TOP ? *top : *bottom) + detents * accel_clip[accel];

	if (clip_limit == CLIP_TOP){
		if (value > CLIP_LIMIT) value = CLIP_LIMIT;
		if (value <= *bottom) value = *bottom + 1;
		*top = value;
	}
	else {
		if (value < -CLIP_LIMIT) value = -CLIP_LIMIT;
		if (value >= *top) value = *top - 1;
		*bottom = value;
	}
}
//-----------------------------------------------------------------------------------------
/**
 * @brief changes the angle of the selected phase, it stays between the angles of the
 * 		  neighbouring phases (previous and next phase the mode uses, around the circle)
 * @param detents  positive: larger angle, negative: smaller angle
 * @param accel    acceleration level 0 ... ACCEL_LEVELS - 1
 */
void Menu::stepAngle(int32_t detents, uint8_t accel){
	uint8_t prev = nextPhase(edit_cursor, false);
	uint8_t next = nextPhase(edit_cursor, true);
	int32_t base = edit_angle[prev];
	// distances measured from the previous phase, going up around the circle
	int32_t span = (edit_angle[next] - base + 360) % 360;
	int32_t pos = (edit_angle[edit_cursor] - base + 360) % 360;

	if (span == 0)
		span = 360;			// only possible with a single neighbour on both sides
	pos += detents * accel_angle[accel];
	if (pos < 1) pos = 1;
	if (pos > span - 1) pos = span - 1;
	edit_angle[edit_cursor] = (base + pos) % 360;
}
//-----------------------------------------------------------------------------------------
/**
 * @brief sends waveform, amplitude, frequency, phases, angles and clipping of the current
 * 		  screen to the generator
 */
void Menu::apply(){
	Settings* s = &settings[screen];

	gen.setWaveform(screen_wave[screen]);
	gen.setAmplitude(s->amplitude / 100.0f);
	gen.setFrequency(s->frequency / 10.0f);
	gen.setActivePhases(s->phases);
	gen.setPhaseAngles(s->angle);
	gen.setClipping((hasClipping() && s->clip_on) ? s->clip_phases : 0, s->clip_top, s->clip_bottom);
}
//-----------------------------------------------------------------------------------------
void Menu::drawScreen(){
	ILI9341_Fill_Screen(BLACK);
	drawHeader();
	drawPlot(false);
	drawFields();
	drawFooter();
}
//-----------------------------------------------------------------------------------------
/**
 * @brief title bar: waveform, screen number, phase mode, output state
 *
 */
void Menu::drawHeader(){
	char page[] = "1/3";

	ILI9341_Draw_Filled_Rectangle(NAVY, 0, 0, LCD_WIDTH - 1, HEADER_H - 1);
	lcd_text(8, 6, WHITE, NAVY, screen_name[screen], 8);
	page[0] = '1' + screen;
	page[2] = '0' + MENU_SCREENS;
	lcd_text(88, 6, LIGHTGREY, NAVY, page, 3);
	lcd_text(128, 6, LIGHTGREY, NAVY, gen.getMode() == SIGGEN_SIX_PHASE ? "6-phase" : "3-phase", 7);
	drawOutput();
}
//-----------------------------------------------------------------------------------------
void Menu::drawOutput(){
	if (output_on)
		lcd_text(248, 6, BLACK, GREEN, "OUT ON ", 7);
	else
		lcd_text(248, 6, WHITE, RED, "OUT OFF", 7);
}
//-----------------------------------------------------------------------------------------
/**
 * @brief active phases over a time window of 1000 ms (below 10 Hz) or 100 ms, so
 * 		  1 ... 10 periods are visible, each in its color and shifted by its phase angle,
 * 		  height scaled by the amplitude; the reference is drawn as 50 % line
 * @param clip_view  true: clip screen, clipping always shown, limit lines drawn;
 * 		             false: clipping shown when it is switched on
 */
void Menu::drawPlot(bool clip_view){
	const Settings* s = &settings[screen];
	const int16_t* table = screen_lut[screen];
	const int32_t width = PLOT_X1 - PLOT_X0 - 1;			// inner width
	const int32_t mid = (PLOT_Y0 + PLOT_Y1) / 2;
	const int32_t half = (PLOT_Y1 - PLOT_Y0) / 2 - 4;		// keep a gap to the frame
	int32_t amp = s->amplitude;
	bool slow = s->frequency < PLOT_WINDOW_SWITCH;
	uint32_t window_ms = slow ? PLOT_WINDOW_SLOW_MS : PLOT_WINDOW_FAST_MS;
	// table steps per pixel: periods in the window = f * window, f in 0.1 Hz units
	uint32_t periods_x1000 = (uint32_t)s->frequency * window_ms / 10;
	bool clipping = hasClipping() && (clip_view || s->clip_on);

	ILI9341_Draw_Filled_Rectangle(BLACK, PLOT_X0 + 1, PLOT_Y0 + 1, PLOT_X1 - 1, PLOT_Y1 - 1);
	ILI9341_Draw_Empty_Rectangle(DARKGREY, PLOT_X0, PLOT_Y0, PLOT_X1, PLOT_Y1);
	ILI9341_Draw_Line(DARKGREY, PLOT_X0 + 1, mid, PLOT_X1 - 1, mid);		// 50 % duty line
	for (int32_t t = 1; t < PLOT_TICKS; t++){
		int32_t x = PLOT_X0 + 1 + t * width / PLOT_TICKS;
		ILI9341_Draw_Line(DARKGREY, x, PLOT_Y1 - 4, x, PLOT_Y1 - 1);	// time marks
	}
	char scale[] = "100ms/div";											// small font, top right
	if (!slow)
		strcpy(scale, " 10ms/div");
	ILI9341_Draw_String(PLOT_X1 - 58, PLOT_Y0 + 3, DARKGREY, BLACK, scale, 1);

	// Q6 first so Q1 ends up on top
	for (int8_t q = SIGGEN_CHANNELS - 1; q >= 0; q--){
		if (gen.isReference(q)){
			ILI9341_Draw_Line(phase_color[q], PLOT_X0 + 1, mid, PLOT_X1 - 1, mid);
			continue;
		}
		if (!gen.isActive(q))
			continue;

		bool clip_q = clipping && (s->clip_phases & (1u << q));
		int32_t top = (int32_t)s->clip_top[q] * 32767 / 100;		// same Q15 limits as the generator
		int32_t bottom = (int32_t)s->clip_bottom[q] * 32767 / 100;
		uint32_t offset = (uint32_t)gen.phaseDegree(q) * WAVE_LUT_SIZE / 360;	// phase shift in table steps
		int32_t last_y = mid;
		for (int32_t x = 0; x < width; x++){
			uint32_t index = ((uint32_t)((uint64_t)x * periods_x1000 * WAVE_LUT_SIZE / (1000u * width)) + offset)
							 & (WAVE_LUT_SIZE - 1);
			int32_t value = wave_value(table, index) * amp / AMPLITUDE_MAX;	// Q15 like the generator
			if (clip_q){
				if (value > top) value = top;
				else if (value < bottom) value = bottom;
			}
			int32_t y = mid - value * half / 32767;
			int32_t y_top = (x == 0) ? y : last_y;
			int32_t y_bottom = y;

			// vertical strip from the previous point, keeps steep edges (square) continuous
			if (y_top > y_bottom) { y_bottom = y_top; y_top = y; }
			ILI9341_Draw_Filled_Rectangle(phase_color[q], PLOT_X0 + 1 + x, y_top, PLOT_X0 + 1 + x, y_bottom);
			last_y = y;
		}
	}

	if (clip_view){
		// limit lines of the phase selected on the clip screen
		int32_t y_top = mid - s->clip_top[clip_cursor] * half / CLIP_LIMIT;
		int32_t y_bottom = mid - s->clip_bottom[clip_cursor] * half / CLIP_LIMIT;
		ILI9341_Draw_Line(clip_limit == CLIP_TOP ? LINE_SELECTED : LINE_OTHER, PLOT_X0 + 1, y_top, PLOT_X1 - 1, y_top);
		ILI9341_Draw_Line(clip_limit == CLIP_BOTTOM ? LINE_SELECTED : LINE_OTHER, PLOT_X0 + 1, y_bottom, PLOT_X1 - 1, y_bottom);
	}
}
//-----------------------------------------------------------------------------------------
/**
 * @brief draws marker and label of a field, the marker sits 2 characters left of the label
 * 		  selected: ">" and yellow label, otherwise grey label
 */
static void draw_label(unsigned int x, unsigned int y, const char* label, bool selected)
{
	lcd_text(x - COL_LABEL, y, YELLOW, BLACK, selected ? ">" : " ", 1);
	lcd_text(x, y, selected ? YELLOW : LIGHTGREY, BLACK, label, strlen(label));
}
//-----------------------------------------------------------------------------------------
/**
 * @brief all fields: the selected one has a yellow label, the one being edited shows
 * 		  its value inverted
 */
void Menu::drawFields(){
	char text[12];
	bool edit_amp = isEditing(F_AMPLITUDE);
	bool edit_freq = isEditing(F_FREQUENCY);

	// one row: "Amp 100 %       Freq 50.0 Hz"
	draw_label(COL_LABEL, ROW_AMP_FREQ, "Amp", isSelected(F_AMPLITUDE));
	format_amplitude(text, edit_amp ? edit_value : settings[screen].amplitude);
	lcd_text(COL_AMP_VALUE, ROW_AMP_FREQ, edit_amp ? BLACK : WHITE, edit_amp ? YELLOW : BLACK, text, 5);

	draw_label(COL_FREQ_LABEL, ROW_AMP_FREQ, "Freq", isSelected(F_FREQUENCY));
	format_frequency(text, edit_freq ? edit_value : settings[screen].frequency);
	lcd_text(COL_FREQ_VALUE, ROW_AMP_FREQ, edit_freq ? BLACK : WHITE, edit_freq ? YELLOW : BLACK, text, 8);

	drawPhases();
	drawClipRow();
}
//-----------------------------------------------------------------------------------------
/**
 * @brief run screen (output on): plot, the active settings in one row, the active phases
 * 		  with their angle and RMS current; inactive phases are not shown
 */
void Menu::drawRunScreen(){
	char name[] = "Q1";
	char angle[6];

	ILI9341_Fill_Screen(BLACK);
	drawHeader();
	drawPlot(false);
	drawRunSettings();
	plot_pending = false;

	lcd_text(COL_LABEL, ROW_RUN_PHASES, LIGHTGREY, BLACK, "Phase", 9);
	lcd_text(COL_LABEL, ROW_RUN_ANGLES, LIGHTGREY, BLACK, "Angle", 9);
	for (uint8_t q = 0; q < SIGGEN_CHANNELS; q++){
		unsigned int x = COL_VALUE + q * PHASE_DX;
		bool reference = gen.isReference(q);
		if (!gen.isActive(q) && !reference)
			continue;
		name[1] = '1' + q;
		lcd_text(x, ROW_RUN_PHASES, phase_color[q], BLACK, name, 2);
		if (reference)
			strcpy(angle, "ref");
		else
			put_number(angle, gen.phaseDegree(q));
		lcd_text(x, ROW_RUN_ANGLES, phase_color[q], BLACK, angle, 3);
	}
	drawCurrents();
	lcd_text(0, ROW_FOOTER, DARKGREY, BLACK, "SW1 output off  Knob frequency", LCD_MAX_CHARS);
	last_current = HAL_GetTick();
}
//-----------------------------------------------------------------------------------------
/**
 * @brief run screen: active settings in one row, "Amp 100 %  Freq 50.0 Hz  Clip +80/-80",
 * 		  clipping only when it is switched on
 */
void Menu::drawRunSettings(){
	const Settings* s = &settings[screen];
	char text[LCD_MAX_CHARS + 1];
	char* p;

	strcpy(text, "Amp ");
	format_amplitude(text + strlen(text), s->amplitude);
	strcat(text, "  Freq ");
	format_frequency(text + strlen(text), s->frequency);
	if (hasClipping() && s->clip_on)
		strcat(text, "  Clip on");				// limits per phase: see the clip screen
	lcd_text(COL_LABEL, ROW_RUN_SETTINGS, WHITE, BLACK, text, LCD_MAX_CHARS - 2);
}
//-----------------------------------------------------------------------------------------
/**
 * @brief run screen: RMS load current of the active phases in A, "FLT" when the BTS7960
 * 		  signals a fault on its IS output; inactive phases stay empty
 */
void Menu::drawCurrents(){
	char text[6];

	lcd_text(COL_LABEL, ROW_RUN_CURRENT, LIGHTGREY, BLACK, "I rms A", 9);
	for (uint8_t q = 0; q < SIGGEN_CHANNELS; q++){
		unsigned int x = COL_VALUE + q * PHASE_DX;

		if (!gen.isActive(q) && !gen.isReference(q)){
			continue;
		}
		else if (sense.isFault(q)){
			lcd_text(x, ROW_RUN_CURRENT, WHITE, RED, "FLT", 4);
		}
		else {
			uint16_t tenths = (uint16_t)(sense.getRms(q) * 10.0f + 0.5f);
			if (tenths > 999)
				tenths = 999;
			char* p = put_number(text, tenths / 10);		// "12.3"
			*p++ = '.';
			*p++ = '0' + tenths % 10;
			*p = '\0';
			lcd_text(x, ROW_RUN_CURRENT, phase_color[q], BLACK, text, 4);
		}
	}
}
//-----------------------------------------------------------------------------------------
/**
 * @brief Q1 ... Q6 with their phase angle below
 * 		  active: phase color, available but off: grey, reference: "ref", unused: "--"
 * 		  while editing the selected phase or angle is shown inverted
 */
void Menu::drawPhases(){
	bool edit_phases = isEditing(F_PHASES);
	bool edit_angles = isEditing(F_ANGLES);
	uint8_t mask = edit_phases ? edit_value : settings[screen].phases;
	const uint16_t* angles = edit_angles ? edit_angle : settings[screen].angle;
	uint8_t available = gen.availablePhases();
	char name[] = "Q1";
	char angle[6];

	draw_label(COL_LABEL, ROW_PHASES, "Phases", isSelected(F_PHASES));
	draw_label(COL_LABEL, ROW_ANGLES, "Angles", isSelected(F_ANGLES));
	for (uint8_t q = 0; q < SIGGEN_CHANNELS; q++){
		unsigned int x = COL_VALUE + q * PHASE_DX;
		bool usable = (available & (1u << q)) != 0;
		bool reference = gen.isReference(q);
		bool active = usable && (mask & (1u << q));
		uint16_t color = (active || reference) ? phase_color[q] : DARKGREY;
		uint16_t inverted = active ? phase_color[q] : LIGHTGREY;

		name[1] = '1' + q;
		if (edit_phases && q == edit_cursor)
			lcd_text(x, ROW_PHASES, BLACK, inverted, name, 2);
		else
			lcd_text(x, ROW_PHASES, color, BLACK, (usable || reference) ? name : "--", 2);

		if (reference)
			strcpy(angle, "ref");
		else if (usable)
			put_number(angle, angles[q]);
		else
			angle[0] = '\0';
		if (edit_angles && q == edit_cursor)
			lcd_text(x, ROW_ANGLES, BLACK, inverted, angle, 3);
		else
			lcd_text(x, ROW_ANGLES, color, BLACK, angle, 3);
	}
}
//-----------------------------------------------------------------------------------------
/**
 * @brief clip on / off and the settings field, empty for the square wave
 *
 */
void Menu::drawClipRow(){
	if (!hasClipping()){
		lcd_text(0, ROW_CLIP, BLACK, BLACK, "", LCD_MAX_CHARS);
		return;
	}

	bool edit_on = isEditing(F_CLIP);
	bool select_settings = isSelected(F_SETTINGS);
	bool on = edit_on ? (edit_value != 0) : settings[screen].clip_on;

	draw_label(COL_LABEL, ROW_CLIP, "Clip", isSelected(F_CLIP) || select_settings);
	lcd_text(COL_VALUE, ROW_CLIP, edit_on ? BLACK : (on ? GREEN : WHITE), edit_on ? YELLOW : BLACK, on ? "on" : "off", 3);
	lcd_text(COL_SETTINGS, ROW_CLIP, select_settings ? BLACK : LIGHTGREY, select_settings ? YELLOW : BLACK, "Settings", 8);
}
//-----------------------------------------------------------------------------------------
void Menu::drawFooter(){
	// buttons in ascending order, knob last
	const char* text;

	if (state == BROWSE)
		text = "SW1 out  SW3/4 screen  SW5 edit";
	else if (state == SELECT)
		text = (field == F_SETTINGS) ? "SW1 out  SW5 end  SW6 open  Knob field"
									 : "SW1 out  SW5 end  SW6 edit  Knob field";
	else switch (field){
		case F_PHASES:	text = "SW3/4 Q  SW5 end  SW6 save  Knob on/off";	break;
		case F_ANGLES:	text = "SW3/4 Q  SW5 end  SW6 save  Knob angle";	break;
		case F_CLIP:	text = "SW1 out  SW5 end  SW6 save  Knob on/off";	break;
		default:		text = "SW1 out  SW5 end  SW6 save  Knob -/+";		break;
	}
	lcd_text(0, ROW_FOOTER, DARKGREY, BLACK, text, LCD_MAX_CHARS);
}
//-----------------------------------------------------------------------------------------
/**
 * @brief clip screen: waveform with limit lines, limit values, clipped phases
 *
 */
void Menu::drawClipScreen(){
	ILI9341_Fill_Screen(BLACK);
	ILI9341_Draw_Filled_Rectangle(NAVY, 0, 0, LCD_WIDTH - 1, HEADER_H - 1);
	lcd_text(8, 6, WHITE, NAVY, "CLIP", 4);
	lcd_text(48, 6, LIGHTGREY, NAVY, screen_name[screen], 8);
	drawOutput();

	drawPlot(true);
	lcd_text(COL_LABEL, ROW_CLIP_TOP, LIGHTGREY, BLACK, "Top %", 9);
	lcd_text(COL_LABEL, ROW_CLIP_BOTTOM, LIGHTGREY, BLACK, "Bottom %", 9);
	lcd_text(COL_LABEL, ROW_CLIP_PHASES, LIGHTGREY, BLACK, "Phases", 9);
	drawClipValues();
	drawClipPhases();

	// buttons in ascending order, knob last
	lcd_text(0, ROW_FOOTER_1, DARKGREY, BLACK, "SW1 top  SW2 bottom  SW3/4 phase", LCD_MAX_CHARS);
	lcd_text(0, ROW_FOOTER_2, DARKGREY, BLACK, "SW5 back  SW6 on/off  Knob value", LCD_MAX_CHARS);
}
//-----------------------------------------------------------------------------------------
/**
 * @brief table of the top and bottom limits, one column per phase (under Q1 ... Q6):
 * 		  clipped phases in their color, others grey, phases the mode does not use empty;
 * 		  the limit the encoder changes (selected phase and row) is highlighted
 */
void Menu::drawClipValues(){
	const Settings* s = &settings[screen];
	uint8_t available = gen.availablePhases();
	bool top_row = (clip_limit == CLIP_TOP);
	char text[8];

	lcd_text(0, ROW_CLIP_TOP, LINE_SELECTED, BLACK, top_row ? ">" : " ", 1);
	lcd_text(0, ROW_CLIP_BOTTOM, LINE_SELECTED, BLACK, top_row ? " " : ">", 1);

	for (uint8_t q = 0; q < SIGGEN_CHANNELS; q++){
		unsigned int x = COL_VALUE + q * PHASE_DX;
		bool usable = (available & (1u << q)) != 0;
		uint16_t color = (s->clip_phases & (1u << q)) ? phase_color[q] : DARKGREY;

		for (uint8_t row = 0; row < 2; row++){
			unsigned int y = row ? ROW_CLIP_BOTTOM : ROW_CLIP_TOP;
			bool selected = (q == clip_cursor) && (row == (top_row ? 0 : 1));

			if (!usable){
				lcd_text(x, y, BLACK, BLACK, "", 4);
				continue;
			}
			format_signed(text, row ? s->clip_bottom[q] : s->clip_top[q]);
			text[strlen(text) - 2] = '\0';		// drop " %", the unit is in the label
			lcd_text(x, y, selected ? BLACK : color, selected ? YELLOW : BLACK, text, 4);
		}
	}
}
//-----------------------------------------------------------------------------------------
/**
 * @brief Q1 ... Q6 on the clip screen: clipped phases in their color, others grey,
 * 		  phases the mode does not use "--", the selected phase inverted
 */
void Menu::drawClipPhases(){
	uint8_t available = gen.availablePhases();
	uint8_t mask = settings[screen].clip_phases;
	char name[] = "Q1";

	for (uint8_t q = 0; q < SIGGEN_CHANNELS; q++){
		unsigned int x = COL_VALUE + q * PHASE_DX;
		bool usable = (available & (1u << q)) != 0;
		bool clipped = usable && (mask & (1u << q));

		name[1] = '1' + q;
		if (q == clip_cursor)
			lcd_text(x, ROW_CLIP_PHASES, BLACK, clipped ? phase_color[q] : LIGHTGREY, name, 2);
		else
			lcd_text(x, ROW_CLIP_PHASES, clipped ? phase_color[q] : DARKGREY, BLACK, usable ? name : "--", 2);
	}
}

//=========================================================================================
// remote control (USB)
//=========================================================================================

//-----------------------------------------------------------------------------------------
/**
 * @brief a remote setter changed a value: a local edit in progress is discarded (field
 * 		  selection, edit and clip screen go back to browsing), the display is redrawn
 * 		  once in the next update()
 */
void Menu::remoteChanged(){
	if (state != RUN)
		state = BROWSE;
	else if (run_return != BROWSE)
		run_return = BROWSE;
	remote_changed = true;
}
//-----------------------------------------------------------------------------------------
uint8_t Menu::getWave(){
	return screen;
}
//-----------------------------------------------------------------------------------------
/**
 * @brief shows the screen of a waveform, it becomes the generated waveform
 * @param wave  0 sine, 1 square, 2 triangle
 */
bool Menu::setWave(uint8_t wave){
	if (wave >= MENU_SCREENS)
		return false;
	screen = wave;
	apply();
	remoteChanged();
	return true;
}
//-----------------------------------------------------------------------------------------
bool Menu::getOutput(){
	return output_on;
}
//-----------------------------------------------------------------------------------------
/**
 * @brief output on: run screen, off: setup screen (browsing), like SW1
 */
void Menu::setOutput(bool on){
	output_on = on;
	gen.enableOutputs(on);
	if (on){
		state = RUN;
		run_return = BROWSE;
	}
	else {
		state = BROWSE;
	}
	remote_changed = true;
}
//-----------------------------------------------------------------------------------------
uint8_t Menu::getAmplitude(){
	return settings[screen].amplitude;
}
//-----------------------------------------------------------------------------------------
/**
 * @param percent  0 ... 100
 */
bool Menu::setAmplitude(int32_t percent){
	if (percent < 0 || percent > AMPLITUDE_MAX)
		return false;
	settings[screen].amplitude = percent;
	apply();
	remoteChanged();
	return true;
}
//-----------------------------------------------------------------------------------------
uint16_t Menu::getFrequency(){
	return settings[screen].frequency;
}
//-----------------------------------------------------------------------------------------
/**
 * @param decihertz  frequency in 0.1 Hz, FREQ_MIN ... FREQ_MAX
 */
bool Menu::setFrequency(int32_t decihertz){
	if (decihertz < FREQ_MIN || decihertz > FREQ_MAX)
		return false;
	settings[screen].frequency = decihertz;
	apply();
	remoteChanged();
	return true;
}
//-----------------------------------------------------------------------------------------
uint8_t Menu::getPhases(){
	return settings[screen].phases & gen.availablePhases();
}
//-----------------------------------------------------------------------------------------
/**
 * @param mask  bit 0 = Q1 ... bit 5 = Q6, phases the mode does not use are an error
 */
bool Menu::setPhases(uint8_t mask){
	if (mask & ~gen.availablePhases())
		return false;
	settings[screen].phases = mask;
	apply();
	remoteChanged();
	return true;
}
//-----------------------------------------------------------------------------------------
uint16_t Menu::getAngle(uint8_t q){
	return q < SIGGEN_CHANNELS ? settings[screen].angle[q] : 0;
}
//-----------------------------------------------------------------------------------------
/**
 * @brief sets the phase angles; like on the device every phase must lie between its
 * 		  neighbours (phases of the mode, around the circle): going from Q1 upwards the
 * 		  angles increase and wrap around exactly once
 * @param angle  6 angles in degree, 0 ... 359, unused phases are not checked
 */
bool Menu::setAngles(const uint16_t* angle){
	uint8_t available = gen.availablePhases();
	uint8_t first = nextPhase(SIGGEN_CHANNELS - 1, true);
	uint8_t q = first;
	uint32_t total = 0;

	for (uint8_t i = 0; i < SIGGEN_CHANNELS; i++)
		if ((available & (1u << i)) && angle[i] >= 360)
			return false;

	// distances to the next phase around the circle: all > 0 and together one turn
	do {
		uint8_t next = nextPhase(q, true);
		int32_t distance = ((int32_t)angle[next] - angle[q] + 360) % 360;
		if (next != q && distance == 0)
			return false;
		total += distance;
		q = next;
	} while (q != first);
	if (total != 360 && total != 0)
		return false;

	for (uint8_t i = 0; i < SIGGEN_CHANNELS; i++)
		if (available & (1u << i))
			settings[screen].angle[i] = angle[i];
	apply();
	remoteChanged();
	return true;
}
//-----------------------------------------------------------------------------------------
bool Menu::getClip(){
	return hasClipping() && settings[screen].clip_on;
}
//-----------------------------------------------------------------------------------------
/**
 * @brief clipping on / off, only sine and triangle have clipping
 */
bool Menu::setClip(bool on){
	if (!hasClipping())
		return false;
	settings[screen].clip_on = on;
	apply();
	remoteChanged();
	return true;
}
//-----------------------------------------------------------------------------------------
int8_t Menu::getClipTop(uint8_t q){
	return q < SIGGEN_CHANNELS ? settings[screen].clip_top[q] : 0;
}
//-----------------------------------------------------------------------------------------
int8_t Menu::getClipBottom(uint8_t q){
	return q < SIGGEN_CHANNELS ? settings[screen].clip_bottom[q] : 0;
}
//-----------------------------------------------------------------------------------------
/**
 * @brief clip limits of all phases, checked like on the clip screen: every phase of the
 * 		  mode needs -100 <= bottom < top <= 100; phases the mode does not use are kept
 * @param top     6 upper limits, % of the full swing
 * @param bottom  6 lower limits
 */
bool Menu::setClipLimits(const int8_t* top, const int8_t* bottom){
	uint8_t available = gen.availablePhases();

	if (!hasClipping())
		return false;
	for (uint8_t q = 0; q < SIGGEN_CHANNELS; q++)
		if ((available & (1u << q)) &&
			(top[q] > CLIP_LIMIT || bottom[q] < -CLIP_LIMIT || bottom[q] >= top[q]))
			return false;
	for (uint8_t q = 0; q < SIGGEN_CHANNELS; q++){
		if (available & (1u << q)){
			settings[screen].clip_top[q] = top[q];
			settings[screen].clip_bottom[q] = bottom[q];
		}
	}
	apply();
	remoteChanged();
	return true;
}
//-----------------------------------------------------------------------------------------
uint8_t Menu::getClipPhases(){
	return settings[screen].clip_phases & gen.availablePhases();
}
//-----------------------------------------------------------------------------------------
/**
 * @param mask  bit 0 = Q1 ... bit 5 = Q6, phases the mode does not use are an error
 */
bool Menu::setClipPhases(uint8_t mask){
	if (!hasClipping() || (mask & ~gen.availablePhases()))
		return false;
	settings[screen].clip_phases = mask;
	apply();
	remoteChanged();
	return true;
}
