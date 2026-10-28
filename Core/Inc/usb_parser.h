/*
 * usb_parser.h
 *
 *  Created on: Oct 26, 2026
 *      Author: Hartmut
 *
 *  Command parser for the USB virtual COM port, uses usb_vcp_recv() / usb_vcp_send()
 *
 *  protocol:   <command>:<value>;<command>:<value>;...\n
 *              a transmission (line) holds any number of command:value pairs, each one
 *              finished by ';', the line is finished by '\n' ('\r' is ignored),
 *              blanks around command and value are ignored, commands are not case sensitive
 *
 *  reply:      one line per received line, one entry per pair in the same order:
 *              <command>:<result>;...\n
 *              result: text of the handler, "OK" / "ERR" if it gives none,
 *              "UNKNOWN" for an unknown command, "SYNTAX" for a pair without ':' or
 *              text after the last ';'; a too long line is answered with "LINE:OVERFLOW;"
 *
 *  example:    host:   freq:50.0;amp:80;\n
 *              reply:  freq:OK;amp:OK;\n
 */

#ifndef INC_USB_PARSER_H_
#define INC_USB_PARSER_H_

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

#define USB_PARSER_LINE_MAX		256		// characters per received line without '\n'
#define USB_PARSER_RESULT_MAX	48		// characters of one handler result
#define USB_PARSER_REPLY_MAX	512		// characters of one reply line

/// command handler
/// @param value   value string of the pair, trimmed, may be empty
/// @param result  buffer for the result text, empty: "OK" / "ERR" from the return value
/// @param size    size of result
/// @return 0: ok, < 0: error
typedef int8_t (*UsbCommandHandler)(const char* value, char* result, uint16_t size);

typedef struct {
	const char* name;				// command string, compared without case
	UsbCommandHandler handler;
} UsbCommand;

void usb_parser_init(const UsbCommand* table, uint8_t count);
void usb_parser_poll(void);

#ifdef __cplusplus
}
#endif

#endif /* INC_USB_PARSER_H_ */
