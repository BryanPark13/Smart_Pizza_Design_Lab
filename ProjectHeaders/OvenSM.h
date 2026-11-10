/****************************************************************************

    Header file for OvenSM
    based on the Gen2 Events and Services Framework

 ****************************************************************************/
#ifndef OVEN_SM_H
#define OVEN_SM_H

// Event Definitions
#include "ES_Configure.h" /* gets us event definitions */
#include "ES_Types.h"     /* gets bool type for returns */

// typedefs for the states
// State definitions for use with the query function
typedef enum
{
  OvenInitPState, OvenOff, OvenSetup, OvenOn, ReadyPanOut, IdlePanOut, StillRaw, 
  Cooking, Burnt
}OvenSMState_t;

// Public Function Prototypes

bool InitOvenSM(uint8_t Priority);
bool PostToOvenSM(ES_Event_t ThisEvent);
ES_Event_t RunOvenSM(ES_Event_t ThisEvent);
OvenSMState_t QueryOvenSM(void);

#endif /* OVEN_SM_H */
