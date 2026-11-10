/****************************************************************************

    Header file for CutSingleLEDService
    based on the Gen2 Events and Services Framework

 ****************************************************************************/

#ifndef CUT_SINGLE_LED_SERVICE_H
#define CUT_SINGLE_LED_SERVICE_H

// Event Definitions
#include "ES_Configure.h" /* gets us event definitions */
#include "ES_Types.h"     /* gets bool type for returns */

// typedefs for the states
// State definitions for use with the query function
typedef enum
{
  CutLED_InitPState, CutLED_Off, CutLED_On, CutLED_Blink
}CutSingleLEDServiceState_t;

// Public Function Prototypes
bool InitCutSingleLEDService(uint8_t Priority);
bool PostToCutSingleLEDService(ES_Event_t ThisEvent);
ES_Event_t RunCutSingleLEDService(ES_Event_t ThisEvent);
CutSingleLEDServiceState_t QueryCutSingleLEDService(void);

#endif /* CUT_SINGLE_LED_SERVICE_H */