/*
 * usb_parser.h
 *
 *  Intel HEX receiver for the USB virtual COM port, uses usb_vcp_recv() / usb_vcp_send()
 *
 *  request:    one Intel HEX record per line  :LLAAAATT<data>CC\n
 *              hex digits in upper or lower case, '\r' and trailing blanks are ignored,
 *              empty lines are ignored (no reply)
 *  records:    00 data                      -> sink.data(absolute address, bytes)
 *              01 end of file               -> sink.end(), statistics reset afterwards
 *              02 extended segment address  base = value << 4
 *              04 extended linear address   base = value << 16
 *              03 / 05 start address        accepted and ignored
 *
 *  reply:      exactly one line per record
 *              OK\n                                     record accepted
 *              OK:END:<bytes>:<first>:<last>\n          end of file record; number of
 *                                                       data bytes, lowest and highest
 *                                                       address, all hexadecimal, 8 digits
 *              ERR:<reason>\n                           SYNTAX    no ':', odd count or no hex digit
 *                                                       LENGTH    LL does not fit the record
 *                                                       CHECKSUM  sum of all bytes not 0
 *                                                       TYPE      unknown record type
 *                                                       WRITE     the sink returned an error
 *                                                       STATE     no write session open
 *                                                       ORDER     address goes back into a written page
 *                                                       OVERFLOW  line longer than USB_PARSER_LINE_MAX
 *
 *  flow control: the host has to wait for the reply before it sends the next record,
 *              the sink may need time to program the target and the USB receive FIFO
 *              has no overflow protection
 *
 *  example:    host:   :020000040000FA\n
 *              reply:  OK\n
 *              host:   :100000000C9434000C9446000C9446000C9446006A\n
 *              reply:  OK\n
 *              host:   :00000001FF\n
 *              reply:  OK:END:00000010:00000000:0000000F\n
 */

#ifndef INC_USB_PARSER_H_
#define INC_USB_PARSER_H_

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

#define USB_PARSER_LINE_MAX		528		// characters per line without '\n' (longest record: 521)

// return values of the record handlers
#define USB_HEX_OK				0
#define USB_HEX_ERROR_WRITE		(-1)	// answered with ERR:WRITE
#define USB_HEX_ERROR_STATE		(-2)	// answered with ERR:STATE (no write session)
#define USB_HEX_ERROR_ORDER		(-3)	// answered with ERR:ORDER (address goes back)

/// receives the data of one data record
/// @param address  absolute address of data[0] (base + record offset)
/// @param data     record data
/// @param length   1 ... 255
/// @return USB_HEX_OK or USB_HEX_ERROR_*
typedef int8_t (*UsbHexData)(uint32_t address, const uint8_t* data, uint8_t length);

/// called for the end of file record
/// @return USB_HEX_OK or USB_HEX_ERROR_*
typedef int8_t (*UsbHexEnd)(void);

/// handles a line that is no HEX record
/// @param line  command line, blanks at both ends removed, may be changed by the handler
/// @return complete reply line, ending with a line feed
typedef const char* (*UsbCommandLine)(char* line);

typedef struct {
	UsbHexData data;			// may be 0
	UsbHexEnd end;				// may be 0
	UsbCommandLine command;		// may be 0: command lines are answered with ERR:SYNTAX
} UsbHexSink;

/// @brief sets the receiver of the records and command lines and resets the parser
///
/// @param receiver  data, end of file and command handlers, may be 0
void usb_parser_init(const UsbHexSink* receiver);

/// @brief forgets the base address and the statistics, e.g. after an aborted transfer
void usb_parser_reset(void);

/// @brief reads the received characters, every complete line is parsed and answered
/// 		call regularly from the main loop (not from an interrupt)
void usb_parser_poll(void);

#ifdef __cplusplus
}
#endif

#endif /* INC_USB_PARSER_H_ */
