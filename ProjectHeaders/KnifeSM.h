/****************************************************************************

    Header file for KnifeSM
    based on the Gen2 Events and Services Framework

 ****************************************************************************/

#ifndef KNIFE_SM_H
#define KNIFE_SM_H

// Event Definitions
#include "ES_Configure.h" /* gets us event definitions */
#include "ES_Types.h"     /* gets bool type for returns */

// typedefs for the states
// State definitions for use with the query function
typedef enum
{
  KnifeInitPState, KnifeFullyUp, KnifeDropping, KnifeFullyDown, KnifeRising
}KnifeSMState_t;

// Public Function Prototypes

bool InitKnifeSM(uint8_t Priority);
bool PostToKnifeSM(ES_Event_t ThisEvent);
ES_Event_t RunKnifeSM(ES_Event_t ThisEvent);
KnifeSMState_t QueryKnifeSM(void);

#endif /* KNIFE_SM_H */
    