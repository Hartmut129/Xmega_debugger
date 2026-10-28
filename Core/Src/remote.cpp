/*
 * remote.cpp
 *
 *  Created on: Oct 26, 2026
 *      Author: Hartmut
 */

#include "remote.hpp"
#include "usb_parser.h"
#include <string.h>

static Menu* menu = 0;
static SignalGenerator* gen = 0;
static CurrentSense* sense = 0;

static const char* const wave_name[MENU_SCREENS] = { "sine", "square", "triangle" };

//=========================================================================================
// value parsing and formatting
//=========================================================================================

//----------------------------------------------------------------------------------
/// @brief true for an empty value or "?": the command is a query
static bool is_query(const char* value)
{
	return value[0] == '\0' || strcmp(value, "?") == 0;
}
//----------------------------------------------------------------------------------
/// @brief compares without case
static bool same_text(const char* a, const char* b)
{
	while (*a && *b){
		char ca = (*a >= 'A' && *a <= 'Z') ? *a + ('a' - 'A') : *a;
		char cb = (*b >= 'A' && *b <= 'Z') ? *b + ('a' - 'A') : *b;
		if (ca != cb)
			return false;
		a++;
		b++;
	}
	return *a == *b;
}
//----------------------------------------------------------------------------------
/// @brief reads a signed integer, the whole text must be the number
/// @return false on any other character or more than 6 digits
static bool parse_int(const char* text, int32_t* value)
{
	bool negative = false;
	int32_t result = 0;
	uint8_t digits = 0;

	if (*text == '-' || *text == '+')
		negative = (*text++ == '-');
	while (*text >= '0' && *text <= '9'){
		if (++digits > 6)
			return false;
		result = result * 10 + (*text++ - '0');
	}
	if (*text != '\0' || digits == 0)
		return false;
	*value = negative ? -result : result;
	return true;
}
//----------------------------------------------------------------------------------
/// @brief reads a number with up to one decimal ("50", "50.5", "50,5") in tenths
static bool parse_tenths(const char* text, int32_t* tenths)
{
	char integer[8];
	uint8_t n = 0;
	int32_t whole;
	int32_t decimal = 0;

	while (*text && *text != '.' && *text != ','){
		if (n >= sizeof(integer) - 1)
			return false;
		integer[n++] = *text++;
	}
	integer[n] = '\0';
	if (!parse_int(integer, &whole) || whole < 0)
		return false;
	if (*text){
		text++;
		if (*text < '0' || *text > '9' || text[1] != '\0')	// exactly one decimal
			return false;
		decimal = *text - '0';
	}
	*tenths = whole * 10 + decimal;
	return true;
}
//----------------------------------------------------------------------------------
/// @brief reads a list of numbers separated by ',' (blanks allowed)
/// @return number of values, -1 on a format error or more than max values
static int8_t parse_list(const char* text, int32_t* values, uint8_t max)
{
	char item[8];
	uint8_t count = 0;

	while (*text){
		uint8_t n = 0;
		while (*text == ' ')
			text++;
		while (*text && *text != ',' && *text != ' '){
			if (n >= sizeof(item) - 1)
				return -1;
			item[n++] = *text++;
		}
		while (*text == ' ')
			text++;
		item[n] = '\0';
		if (count >= max || !parse_int(item, &values[count]))
			return -1;
		count++;
		if (*text == ','){
			text++;
			if (*text == '\0')
				return -1;		// trailing ','
		}
	}
	return count;
}
//----------------------------------------------------------------------------------
/// @brief appends a signed integer
static void put_int(char* dst, int32_t value)
{
	char digits[11];
	uint8_t n = 0;
	uint32_t magnitude;

	dst += strlen(dst);
	if (value < 0){
		*dst++ = '-';
		magnitude = 0u - (uint32_t)value;
	}
	else
		magnitude = value;
	do {
		digits[n++] = '0' + magnitude % 10;
		magnitude /= 10;
	} while (magnitude);
	while (n)
		*dst++ = digits[--n];
	*dst = '\0';
}
//----------------------------------------------------------------------------------
/// @brief appends a value in tenths as "50.5"
static void put_tenths(char* dst, int32_t tenths)
{
	put_int(dst, tenths / 10);
	dst += strlen(dst);
	*dst++ = '.';
	*dst++ = '0' + tenths % 10;
	*dst = '\0';
}
//----------------------------------------------------------------------------------
/// @brief phase mask as list "1,3,5", empty mask "-"
static void put_phases(char* dst, uint8_t mask)
{
	bool first = true;
	dst[0] = '\0';
	for (uint8_t q = 0; q < SIGGEN_CHANNELS; q++){
		if (mask & (1u << q)){
			if (!first)
				strcat(dst, ",");
			put_int(dst, q + 1);
			first = false;
		}
	}
	if (first)
		strcpy(dst, "-");
}
//----------------------------------------------------------------------------------
/// @brief reads a phase list "1,3,5" (or "-" for none) into a mask
static bool parse_phases(const char* text, uint8_t* mask)
{
	int32_t values[SIGGEN_CHANNELS];
	int8_t count;

	*mask = 0;
	if (strcmp(text, "-") == 0)
		return true;
	count = parse_list(text, values, SIGGEN_CHANNELS);
	if (count <= 0)
		return false;
	for (int8_t i = 0; i < count; i++){
		if (values[i] < 1 || values[i] > SIGGEN_CHANNELS)
			return false;
		*mask |= 1u << (values[i] - 1);
	}
	return true;
}
//----------------------------------------------------------------------------------
/// @brief "on" / "1" -> true, "off" / "0" -> false
static bool parse_on_off(const char* text, bool* on)
{
	if (same_text(text, "on") || strcmp(text, "1") == 0){
		*on = true;
		return true;
	}
	if (same_text(text, "off") || strcmp(text, "0") == 0){
		*on = false;
		return true;
	}
	return false;
}

//=========================================================================================
// command handlers: query on empty value or "?", otherwise set; the reply is the value
// in use, "ERR" (return -1, empty result) when the value is rejected
//=========================================================================================

static int8_t cmd_ping(const char* value, char* result, uint16_t size)
{
	(void)value;
	strncpy(result, "pong", size);
	return 0;
}

static int8_t cmd_version(const char* value, char* result, uint16_t size)
{
	(void)value;
	strncpy(result, __DATE__ " " __TIME__, size);
	return 0;
}

static int8_t cmd_wave(const char* value, char* result, uint16_t size)
{
	if (!is_query(value)){
		uint8_t wave = MENU_SCREENS;
		for (uint8_t i = 0; i < MENU_SCREENS; i++)
			if (same_text(value, wave_name[i]))
				wave = i;
		if (!menu->setWave(wave))
			return -1;
	}
	strncpy(result, wave_name[menu->getWave()], size);
	return 0;
}

static int8_t cmd_out(const char* value, char* result, uint16_t size)
{
	if (!is_query(value)){
		bool on;
		if (!parse_on_off(value, &on))
			return -1;
		menu->setOutput(on);
	}
	strncpy(result, menu->getOutput() ? "on" : "off", size);
	return 0;
}

static int8_t cmd_amp(const char* value, char* result, uint16_t size)
{
	(void)size;
	if (!is_query(value)){
		int32_t percent;
		if (!parse_int(value, &percent) || !menu->setAmplitude(percent))
			return -1;
	}
	result[0] = '\0';
	put_int(result, menu->getAmplitude());
	return 0;
}

static int8_t cmd_freq(const char* value, char* result, uint16_t size)
{
	(void)size;
	if (!is_query(value)){
		int32_t tenths;
		if (!parse_tenths(value, &tenths) || !menu->setFrequency(tenths))
			return -1;
	}
	result[0] = '\0';
	put_tenths(result, menu->getFrequency());
	return 0;
}

static int8_t cmd_phases(const char* value, char* result, uint16_t size)
{
	(void)size;
	if (!is_query(value)){
		uint8_t mask;
		if (!parse_phases(value, &mask) || !menu->setPhases(mask))
			return -1;
	}
	put_phases(result, menu->getPhases());
	return 0;
}

static int8_t cmd_angles(const char* value, char* result, uint16_t size)
{
	(void)size;
	if (!is_query(value)){
		int32_t values[SIGGEN_CHANNELS];
		uint16_t angle[SIGGEN_CHANNELS];
		int8_t count = parse_list(value, values, SIGGEN_CHANNELS);
		if (count <= 0)
			return -1;
		// given values for Q1, Q2 ..., the others keep their angle
		for (uint8_t q = 0; q < SIGGEN_CHANNELS; q++){
			if (q < count){
				if (values[q] < 0 || values[q] > 359)
					return -1;
				angle[q] = values[q];
			}
			else
				angle[q] = menu->getAngle(q);
		}
		if (!menu->setAngles(angle))
			return -1;
	}
	result[0] = '\0';
	for (uint8_t q = 0; q < SIGGEN_CHANNELS; q++){
		if (q)
			strcat(result, ",");
		put_int(result, menu->getAngle(q));
	}
	return 0;
}

static int8_t cmd_clip(const char* value, char* result, uint16_t size)
{
	if (!is_query(value)){
		bool on;
		if (!parse_on_off(value, &on) || !menu->setClip(on))
			return -1;
	}
	strncpy(result, menu->getClip() ? "on" : "off", size);
	return 0;
}

//----------------------------------------------------------------------------------
/// @brief cliptop / clipbot: list of limits for Q1, Q2 ... (the others are kept),
/// 		every phase is checked against its other limit; the reply lists all 6 phases
/// @param top  true: upper limits, false: lower limits
static int8_t clip_limits(bool top, const char* value, char* result)
{
	if (!is_query(value)){
		int32_t values[SIGGEN_CHANNELS];
		int8_t upper[SIGGEN_CHANNELS];
		int8_t lower[SIGGEN_CHANNELS];
		int8_t count = parse_list(value, values, SIGGEN_CHANNELS);
		if (count <= 0)
			return -1;
		for (uint8_t q = 0; q < SIGGEN_CHANNELS; q++){
			upper[q] = menu->getClipTop(q);
			lower[q] = menu->getClipBottom(q);
			if (q < count){
				if (values[q] < -100 || values[q] > 100)
					return -1;
				if (top)
					upper[q] = values[q];
				else
					lower[q] = values[q];
			}
		}
		if (!menu->setClipLimits(upper, lower))
			return -1;
	}
	result[0] = '\0';
	for (uint8_t q = 0; q < SIGGEN_CHANNELS; q++){
		if (q)
			strcat(result, ",");
		put_int(result, top ? menu->getClipTop(q) : menu->getClipBottom(q));
	}
	return 0;
}

static int8_t cmd_clip_top(const char* value, char* result, uint16_t size)
{
	(void)size;
	return clip_limits(true, value, result);
}

static int8_t cmd_clip_bottom(const char* value, char* result, uint16_t size)
{
	(void)size;
	return clip_limits(false, value, result);
}

static int8_t cmd_clip_phases(const char* value, char* result, uint16_t size)
{
	(void)size;
	if (!is_query(value)){
		uint8_t mask;
		if (!parse_phases(value, &mask) || !menu->setClipPhases(mask))
			return -1;
	}
	put_phases(result, menu->getClipPhases());
	return 0;
}

static int8_t cmd_mode(const char* value, char* result, uint16_t size)
{
	if (!is_query(value))
		return -1;			// read only
	strncpy(result, gen->getMode() == SIGGEN_SIX_PHASE ? "6-phase" : "3-phase", size);
	return 0;
}

static int8_t cmd_current(const char* value, char* result, uint16_t size)
{
	(void)size;
	if (!is_query(value))
		return -1;			// read only
	result[0] = '\0';
	for (uint8_t q = 0; q < SIGGEN_CHANNELS; q++){
		if (q)
			strcat(result, ",");
		if (sense->isFault(q))
			strcat(result, "FLT");
		else {
			int32_t tenths = (int32_t)(sense->getRms(q) * 10.0f + 0.5f);
			put_tenths(result, tenths > 999 ? 999 : tenths);
		}
	}
	return 0;
}

static const UsbCommand commands[] = {
	{ "ping",       cmd_ping },
	{ "ver",        cmd_version },
	{ "wave",       cmd_wave },
	{ "out",        cmd_out },
	{ "amp",        cmd_amp },
	{ "freq",       cmd_freq },
	{ "phases",     cmd_phases },
	{ "angles",     cmd_angles },
	{ "clip",       cmd_clip },
	{ "cliptop",    cmd_clip_top },
	{ "clipbot",    cmd_clip_bottom },
	{ "clipphases", cmd_clip_phases },
	{ "mode",       cmd_mode },
	{ "current",    cmd_current },
};

//----------------------------------------------------------------------------------
/// @brief connects the commands with menu, generator and current sense and registers
/// 		them at the USB parser; call after Menu::init()
void remote_init(Menu& m, SignalGenerator& g, CurrentSense& s)
{
	menu = &m;
	gen = &g;
	sense = &s;
	usb_parser_init(commands, sizeof(commands) / sizeof(commands[0]));
}
