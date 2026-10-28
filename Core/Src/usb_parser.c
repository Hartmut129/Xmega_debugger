/*
 * usb_parser.c
 *
 *  Created on: Oct 26, 2026
 *      Author: Hartmut
 */

#include "usb_parser.h"
#include "usb_vcp.h"
#include <string.h>
#include <stdbool.h>

//---------------------Private Variable Declarations--------------------------------

static const UsbCommand* commands = 0;
static uint8_t command_count = 0;

static char line[USB_PARSER_LINE_MAX + 1];		// received characters of the current line
static uint16_t line_length = 0;
static bool line_overflow = false;				// line longer than USB_PARSER_LINE_MAX

static char reply[USB_PARSER_REPLY_MAX + 1];	// reply line being assembled
static uint16_t reply_length = 0;

//---------------------Private Function Declarations--------------------------------

static void process_line(void);
static void process_pair(char* pair);
static void reply_add(const char* text);
static void reply_entry(const char* command, const char* result);
static char* trim(char* text);
static bool same_text(const char* a, const char* b);

//----------------------------------------------------------------------------------
/// @brief sets the command table
///
/// @param table  commands and their handlers
/// @param count  number of entries
void usb_parser_init(const UsbCommand* table, uint8_t count)
{
	commands = table;
	command_count = count;
	line_length = 0;
	line_overflow = false;
}
//----------------------------------------------------------------------------------
/// @brief reads the received characters, every complete line is parsed and answered
/// 		call regularly from the main loop (not from an interrupt)
void usb_parser_poll(void)
{
	uint8_t chunk[64];
	int count;

	if (!usb_is_init())
		return;			// USB buffers exist only after enumeration

	while ((count = usb_vcp_recv(chunk, sizeof(chunk))) > 0){
		for (int i = 0; i < count; i++){
			char c = (char)chunk[i];

			if (c == '\n'){
				if (line_overflow){
					usb_vcp_send((uint8_t*)"LINE:OVERFLOW;\n", 15);
				}
				else {
					line[line_length] = '\0';
					process_line();
				}
				line_length = 0;
				line_overflow = false;
			}
			else if (c == '\r'){
				// ignored, the line ends with '\n'
			}
			else if (line_length < USB_PARSER_LINE_MAX){
				line[line_length++] = c;
			}
			else {
				line_overflow = true;		// rest of the line is dropped
			}
		}
	}
}
//----------------------------------------------------------------------------------
/// @brief splits the line into pairs at ';' and sends one reply line
static void process_line(void)
{
	char* pair = line;
	char* end;

	reply_length = 0;
	while ((end = strchr(pair, ';')) != 0){
		*end = '\0';
		process_pair(pair);
		pair = end + 1;
	}

	// text after the last ';': the pair is not finished
	pair = trim(pair);
	if (*pair)
		reply_entry(pair, "SYNTAX");

	if (reply_length > 0){
		reply_add("\n");
		usb_vcp_send((uint8_t*)reply, reply_length);
	}
}
//----------------------------------------------------------------------------------
/// @brief splits "command:value" at the first ':' and calls the handler
static void process_pair(char* pair)
{
	char result[USB_PARSER_RESULT_MAX + 1];
	char* colon;
	char* command;
	char* value;

	pair = trim(pair);
	if (*pair == '\0')
		return;			// empty pair, e.g. ";;"

	colon = strchr(pair, ':');
	if (colon == 0){
		reply_entry(pair, "SYNTAX");
		return;
	}
	*colon = '\0';
	command = trim(pair);
	value = trim(colon + 1);

	for (uint8_t i = 0; i < command_count; i++){
		if (same_text(command, commands[i].name)){
			int8_t status;
			result[0] = '\0';
			status = commands[i].handler(value, result, sizeof(result));
			result[USB_PARSER_RESULT_MAX] = '\0';
			if (result[0] == '\0')
				strcpy(result, status < 0 ? "ERR" : "OK");
			reply_entry(command, result);
			return;
		}
	}
	reply_entry(command, "UNKNOWN");
}
//----------------------------------------------------------------------------------
/// @brief appends "<command>:<result>;" to the reply line
static void reply_entry(const char* command, const char* result)
{
	reply_add(command);
	reply_add(":");
	reply_add(result);
	reply_add(";");
}
//----------------------------------------------------------------------------------
/// @brief appends text to the reply line, a full reply line is sent and started again
static void reply_add(const char* text)
{
	while (*text){
		if (reply_length >= USB_PARSER_REPLY_MAX){
			usb_vcp_send((uint8_t*)reply, reply_length);
			reply_length = 0;
		}
		reply[reply_length++] = *text++;
	}
}
//----------------------------------------------------------------------------------
/// @brief removes blanks and tabs at both ends
/// @return pointer to the first character that is not blank
static char* trim(char* text)
{
	char* end;

	while (*text == ' ' || *text == '\t')
		text++;
	end = text + strlen(text);
	while (end > text && (end[-1] == ' ' || end[-1] == '\t'))
		*--end = '\0';
	return text;
}
//----------------------------------------------------------------------------------
/// @brief compares two strings without case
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
