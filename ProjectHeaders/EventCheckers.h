/****************************************************************************
 Module
     EventCheckers.h
 Description
     header file for the event checking functions
 Notes

 History
 When           Who     What/Why
 -------------- ---     --------
 10/18/15 11:50 jec      added #include for stdint & stdbool
 08/06/13 14:37 jec      started coding
*****************************************************************************/

#ifndef EventCheckers_H
#define EventCheckers_H

// the common headers for C99 types
#include <stdint.h>
#include <stdbool.h>

// prototypes for event checkers

bool Check4Keystroke(void);
bool Check4SoundComplete(void);
bool Check4PanAngle(void);      // AS5600 analog OUT on RB12/AN12 -> SlicerSM
uint16_t QueryPanAngle(void); 
bool Check4StartButton(void);   // start button on RA4 -> GameManagerSM
bool Check4CutButton(void);     // cut button on RB9 -> KnifeSM
bool Check4IRBeam(void);        // IR beam on RA1 -> OvenSM
bool IsIRBeamBroken(void);


#endif /* EventCheckers_H */
