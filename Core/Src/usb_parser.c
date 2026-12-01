/*
 * usb_parser.c
 *
 *  Intel HEX receiver for the USB virtual COM port, see usb_parser.h
 */

#include "usb_parser.h"
#include "usb_vcp.h"
#include <string.h>
#include <stdbool.h>

// record layout after decoding the hex digits:  LL AAAA TT <data> CC
#define RECORD_LENGTH_INDEX		0		// LL: number of data bytes
#define RECORD_OFFSET_HIGH		1		// AAAA: 16 bit address offset, high byte first
#define RECORD_TYPE_INDEX		3		// TT
#define RECORD_DATA_INDEX		4		// first data byte
#define RECORD_OVERHEAD			5		// LL + AAAA + TT + CC
#define RECORD_DATA_MAX			255		// LL is one byte
#define RECORD_MAX				(RECORD_OVERHEAD + RECORD_DATA_MAX)
#define RECORD_START_CHARACTER	':'
#define DIGITS_PER_BYTE			2

#define TYPE_DATA				0x00
#define TYPE_END_OF_FILE		0x01
#define TYPE_SEGMENT_ADDRESS	0x02
#define TYPE_START_SEGMENT		0x03
#define TYPE_LINEAR_ADDRESS		0x04
#define TYPE_START_LINEAR		0x05

#define ADDRESS_RECORD_LENGTH	2		// data bytes of type 02 / 04
#define START_RECORD_LENGTH		4		// data bytes of type 03 / 05
#define SEGMENT_ADDRESS_SHIFT	4		// type 02: base = value * 16
#define LINEAR_ADDRESS_SHIFT	16		// type 04: base = value * 65536
#define BITS_PER_BYTE			8
#define BITS_PER_DIGIT			4
#define DIGIT_MASK				0x0F
#define DECIMAL_DIGIT_COUNT		10		// hex digit value of 'A'
#define HEX32_DIGITS			8		// digits of a 32 bit value
#define REPLY_END_VALUES		3		// bytes, first, last

#define RECEIVE_CHUNK_SIZE		64		// bytes read from the USB FIFO at once

static const char REPLY_OK[]		= "OK\n";
static const char REPLY_END[]		= "OK:END:";
static const char ERROR_SYNTAX[]	= "ERR:SYNTAX\n";
static const char ERROR_LENGTH[]	= "ERR:LENGTH\n";
static const char ERROR_CHECKSUM[]	= "ERR:CHECKSUM\n";
static const char ERROR_TYPE[]		= "ERR:TYPE\n";
static const char ERROR_WRITE[]		= "ERR:WRITE\n";
static const char ERROR_STATE[]		= "ERR:STATE\n";
static const char ERROR_ORDER[]		= "ERR:ORDER\n";
static const char ERROR_OVERFLOW[]	= "ERR:OVERFLOW\n";

//---------------------Private Variable Declarations--------------------------------

static const UsbHexSink* sink = 0;

static char line[USB_PARSER_LINE_MAX + 1];		// received characters of the current line
static uint16_t line_length = 0;
static bool line_overflow = false;				// line longer than USB_PARSER_LINE_MAX

static uint32_t base_address = 0;				// from record type 02 / 04
static uint32_t byte_count = 0;					// data bytes since the last end of file
static uint32_t first_address = 0;
static uint32_t last_address = 0;

//---------------------Private Function Declarations--------------------------------

static void process_line(void);
static const char* process_record(const uint8_t* record, uint16_t count);
static const char* process_data(uint16_t offset, const uint8_t* data, uint8_t data_length);
static uint16_t read_big_endian16(const uint8_t* bytes);
static int hex_digit(char character);
static void reply(const char* text);
static const char* handler_error(int8_t status);
static void process_command(char* text, uint16_t length);
static void reply_end(void);
static char* write_hex32(char* text, uint32_t value);

//----------------------------------------------------------------------------------
/// @brief sets the receiver of the records and resets the parser
///
/// @param receiver  data and end of file handlers, may be 0
void usb_parser_init(const UsbHexSink* receiver)
{
	sink = receiver;
	line_length = 0;
	line_overflow = false;
	usb_parser_reset();
}
//----------------------------------------------------------------------------------
/// @brief forgets the base address and the statistics, e.g. after an aborted transfer
void usb_parser_reset(void)
{
	base_address = 0;
	byte_count = 0;
	first_address = 0;
	last_address = 0;
}
//----------------------------------------------------------------------------------
/// @brief reads the received characters, every complete line is parsed and answered
/// 		call regularly from the main loop (not from an interrupt)
void usb_parser_poll(void)
{
	uint8_t chunk[RECEIVE_CHUNK_SIZE];
	int count;

	if (!usb_is_init())
		return;			// USB buffers exist only after enumeration

	while ((count = usb_vcp_recv(chunk, sizeof(chunk))) > 0){
		for (int i = 0; i < count; i++){
			char character = (char)chunk[i];

			if (character == '\n'){
				if (line_overflow){
					reply(ERROR_OVERFLOW);
				}
				else {
					line[line_length] = '\0';
					process_line();
				}
				line_length = 0;
				line_overflow = false;
			}
			else if (character == '\r'){
				// ignored, the line ends with '\n'
			}
			else if (line_length < USB_PARSER_LINE_MAX){
				line[line_length++] = character;
			}
			else {
				line_overflow = true;		// rest of the line is dropped
			}
		}
	}
}
//----------------------------------------------------------------------------------
/// @brief decodes ":<hex digits>" into bytes and answers the record
static void process_line(void)
{
	static uint8_t record[RECORD_MAX];
	uint16_t length = line_length;
	uint16_t digit_count;
	uint16_t count;
	const char* result;

	// trailing blanks are not part of the record
	while (length > 0 && (line[length - 1] == ' ' || line[length - 1] == '\t'))
		length--;
	if (length == 0)
		return;						// empty line: no reply

	if (line[0] != RECORD_START_CHARACTER){
		process_command(line, length);
		return;
	}

	digit_count = length - 1;		// without the ':'
	count = digit_count / DIGITS_PER_BYTE;
	// every byte needs two digits, and the record needs at least LL AAAA TT CC
	if ((digit_count % DIGITS_PER_BYTE) != 0 || count < RECORD_OVERHEAD){
		reply(ERROR_SYNTAX);
		return;
	}
	if (count > RECORD_MAX){
		reply(ERROR_LENGTH);
		return;
	}

	for (uint16_t i = 0; i < count; i++){
		const char* digits = &line[1 + DIGITS_PER_BYTE * i];	// behind the ':'
		int high = hex_digit(digits[0]);
		int low = hex_digit(digits[1]);
		if (high < 0 || low < 0){
			reply(ERROR_SYNTAX);
			return;
		}
		record[i] = (uint8_t)((high << BITS_PER_DIGIT) | low);	// first digit is the high nibble
	}

	result = process_record(record, count);
	if (result)
		reply(result);
}
//----------------------------------------------------------------------------------
/// @brief checks one decoded record and passes it on
///
/// @param record  LL AAAA TT data CC
/// @param count   number of bytes in record
/// @return reply text, 0 if the reply was sent already
static const char* process_record(const uint8_t* record, uint16_t count)
{
	uint8_t data_length = record[RECORD_LENGTH_INDEX];
	uint16_t offset = read_big_endian16(&record[RECORD_OFFSET_HIGH]);
	uint8_t type = record[RECORD_TYPE_INDEX];
	const uint8_t* data = &record[RECORD_DATA_INDEX];
	uint8_t sum = 0;

	if (count != RECORD_OVERHEAD + data_length)
		return ERROR_LENGTH;
	// checksum: the 8 bit sum of all bytes including CC is 0
	for (uint16_t i = 0; i < count; i++)
		sum += record[i];
	if (sum != 0)
		return ERROR_CHECKSUM;

	switch (type){
		case TYPE_DATA:
			return process_data(offset, data, data_length);

		case TYPE_END_OF_FILE:
			if (data_length != 0)
				return ERROR_LENGTH;
			if (sink && sink->end){
				int8_t status = sink->end();
				if (status != USB_HEX_OK){
					usb_parser_reset();
					return handler_error(status);
				}
			}
			reply_end();
			usb_parser_reset();		// ready for the next file
			return 0;

		case TYPE_SEGMENT_ADDRESS:
			if (data_length != ADDRESS_RECORD_LENGTH)
				return ERROR_LENGTH;
			base_address = (uint32_t)read_big_endian16(data) << SEGMENT_ADDRESS_SHIFT;
			return REPLY_OK;

		case TYPE_LINEAR_ADDRESS:
			if (data_length != ADDRESS_RECORD_LENGTH)
				return ERROR_LENGTH;
			base_address = (uint32_t)read_big_endian16(data) << LINEAR_ADDRESS_SHIFT;
			return REPLY_OK;

		case TYPE_START_SEGMENT:
		case TYPE_START_LINEAR:
			if (data_length != START_RECORD_LENGTH)
				return ERROR_LENGTH;
			return REPLY_OK;		// start address: not needed for programming

		default:
			return ERROR_TYPE;
	}
}
//----------------------------------------------------------------------------------
/// @brief passes a data record to the sink and updates the statistics
///
/// @param offset       16 bit address of the record
/// @param data         record data
/// @param data_length  number of data bytes, 0 is accepted and ignored
/// @return reply text
static const char* process_data(uint16_t offset, const uint8_t* data, uint8_t data_length)
{
	uint32_t address = base_address + offset;
	uint32_t record_last = address + data_length - 1;	// address of the last byte

	if (data_length == 0)
		return REPLY_OK;
	if (sink && sink->data){
		int8_t status = sink->data(address, data, data_length);
		if (status != USB_HEX_OK)
			return handler_error(status);
	}

	// the first record of a file sets both limits, later ones only widen them
	if (byte_count == 0 || address < first_address)
		first_address = address;
	if (byte_count == 0 || record_last > last_address)
		last_address = record_last;
	byte_count += data_length;
	return REPLY_OK;
}
//----------------------------------------------------------------------------------
/// @brief reads a 16 bit value stored high byte first (record offset, type 02 / 04 value)
static uint16_t read_big_endian16(const uint8_t* bytes)
{
	return (uint16_t)((bytes[0] << BITS_PER_BYTE) | bytes[1]);	// high byte to bits 15 ... 8
}
//----------------------------------------------------------------------------------
/// @brief passes a command line (no ':' at the start) to the command handler
///
/// @param text    line, trailing blanks already excluded by length
/// @param length  characters without the trailing blanks
static void process_command(char* text, uint16_t length)
{
	text[length] = '\0';						// cut the trailing blanks
	while (*text == ' ' || *text == '\t')		// skip the leading blanks
		text++;

	if (sink && sink->command)
		reply(sink->command(text));
	else
		reply(ERROR_SYNTAX);
}
//----------------------------------------------------------------------------------
/// @brief reply text of a record handler status
static const char* handler_error(int8_t status)
{
	if (status == USB_HEX_ERROR_STATE)
		return ERROR_STATE;
	if (status == USB_HEX_ERROR_ORDER)
		return ERROR_ORDER;
	return ERROR_WRITE;
}
//----------------------------------------------------------------------------------
/// @brief value of one hex digit
/// @return 0 ... 15, -1 if character is no hex digit
static int hex_digit(char character)
{
	if (character >= '0' && character <= '9')
		return character - '0';
	if (character >= 'A' && character <= 'F')
		return character - 'A' + DECIMAL_DIGIT_COUNT;
	if (character >= 'a' && character <= 'f')
		return character - 'a' + DECIMAL_DIGIT_COUNT;
	return -1;
}
//----------------------------------------------------------------------------------
/// @brief sends a reply line
static void reply(const char* text)
{
	usb_vcp_send((uint8_t*)text, (uint16_t)strlen(text));
}
//----------------------------------------------------------------------------------
/// @brief sends "OK:END:<bytes>:<first>:<last>\n"
static void reply_end(void)
{
	// "OK:END:" + 3 x (8 digits + ':' or '\n') + '\0'
	char text[sizeof(REPLY_END) + REPLY_END_VALUES * (HEX32_DIGITS + 1)];
	char* position;

	strcpy(text, REPLY_END);
	position = text + strlen(REPLY_END);
	position = write_hex32(position, byte_count);
	*position++ = ':';
	position = write_hex32(position, first_address);
	*position++ = ':';
	position = write_hex32(position, last_address);
	*position++ = '\n';
	*position = '\0';
	reply(text);
}
//----------------------------------------------------------------------------------
/// @brief writes value as 8 upper case hex digits (no terminating '\0')
/// @return position behind the last digit
static char* write_hex32(char* text, uint32_t value)
{
	static const char digits[] = "0123456789ABCDEF";

	// lowest nibble goes to the last position, then shift the next one down
	for (int i = HEX32_DIGITS - 1; i >= 0; i--){
		text[i] = digits[value & DIGIT_MASK];
		value >>= BITS_PER_DIGIT;
	}
	return text + HEX32_DIGITS;
}
