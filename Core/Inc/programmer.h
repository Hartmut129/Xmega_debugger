/*
 * programmer.h
 *
 *  xMega_Programmer: USB commands, write sessions and PDI programming, see USB_Commands.txt
 */

#ifndef INC_PROGRAMMER_H_
#define INC_PROGRAMMER_H_

#ifdef __cplusplus
extern "C" {
#endif

/// @brief initialises the target lines and the PDI and registers the USB handlers
void programmer_init(void);

/// @brief makes sure PDI_CLK keeps running while connected, call from the main loop
void programmer_poll(void);

#ifdef __cplusplus
}
#endif

#endif /* INC_PROGRAMMER_H_ */
