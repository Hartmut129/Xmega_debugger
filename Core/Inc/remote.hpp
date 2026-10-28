/*
 * remote.hpp
 *
 *  Created on: Oct 26, 2026
 *      Author: Hartmut
 *
 *  Remote control via USB: commands of the USB parser that read and write the parameter
 *  fields of the menu (see usb_parser.h for the line format)
 *
 *  command      value                          reply
 *  ping         any                            pong
 *  ver          -                              build date
 *  wave         sine | square | triangle       waveform
 *  out          on | off | 1 | 0               on / off (on: run screen, like SW1)
 *  amp          0 ... 100                      amplitude in %
 *  freq         1.0 ... 100.0                  frequency in Hz, one decimal
 *  phases       list, e.g. 1,3,5               active phases
 *  angles       1 ... 6 values for Q1, Q2 ...  all angles, e.g. 0,60,120,180,240,300
 *  clip         on | off                       clipping (sine, triangle)
 *  cliptop      1 ... 6 values -100 ... 100    upper clip limits of all phases in %,
 *               for Q1, Q2 ...                 e.g. 80,60,80,80,80,80
 *  clipbot      1 ... 6 values -100 ... 100    lower clip limits of all phases in %
 *  clipphases   list, e.g. 1,2,3               clipped phases
 *  mode         - (query only)                 6-phase / 3-phase
 *  current      - (query only)                 RMS current of Q1 ... Q6 in A, FLT on fault
 *
 *  an empty value or "?" queries; a set command replies with the value now in use,
 *  "ERR" when the value is rejected (out of range, wrong format, not possible for the
 *  waveform); the parameters belong to the waveform selected with "wave"
 */

#ifndef INC_REMOTE_HPP_
#define INC_REMOTE_HPP_

#include "menu.hpp"
#include "current_sense.hpp"
#include "signal_generator.hpp"

void remote_init(Menu& menu, SignalGenerator& gen, CurrentSense& sense);

#endif /* INC_REMOTE_HPP_ */
