/****************************************************************************
 Header
   ServoPWM.h
 
 Description
   Shared hardware settings for the two servos on the PWM library.
   GameManagerSM sets up the hardware once; KnifeSM (cutter) and whichever
   module drives the treat servo only write pulse widths.
 
 Notes
   Both servos share Timer3 at 50 Hz. Anything that needs a different
   PWM frequency must go on Timer2 instead.
****************************************************************************/
#ifndef SERVO_PWM_H
#define SERVO_PWM_H
 
#include "PWM_PIC32.h"
 
// ---- Cutter servo (M1): OC4 -> RA2, pin 9
#define CUTTER_SERVO_CHANNEL     4
#define CUTTER_SERVO_PIN         PWM_RPA2
 
// ---- Treat servo: OC2 -> RB5, pin 14
#define TREAT_SERVO_CHANNEL      2
#define TREAT_SERVO_PIN          PWM_RPB5
 
// ---- Shared time base
#define SERVO_TIMER              _Timer3_
#define SERVO_PERIOD_TICKS       50000      // 20 ms at 2.5 ticks/us = 50 Hz
#define SERVO_TICKS_PER_US_X10   25         // 20 MHz PBCLK / 8 prescale = 2.5 ticks/us
 
// ---- BasicConfig enables channels 1..N, so N must reach the highest
// ---- channel in use (OC4)
#define NUM_PWM_CHANNELS         4
 
// Convert a servo pulse width in microseconds to PWM timer ticks
#define SERVO_US_TO_TICKS(us)    ((uint16_t)(((uint32_t)(us) * SERVO_TICKS_PER_US_X10) / 10))
 
#endif /* SERVO_PWM_H */