/****************************************************************************

    Header file for CookSingleLEDService
    based on the Gen2 Events and Services Framework

 ****************************************************************************/

#ifndef COOK_SINGLE_LED_SERVICE_H
#define COOK_SINGLE_LED_SERVICE_H

// Event Definitions
#include "ES_Configure.h" /* gets us event definitions */
#include "ES_Types.h"     /* gets bool type for returns */

// typedefs for the states
// State definitions for use with the query function
typedef enum
{
  CookLED_InitPState, CookLED_Off, CookLED_On
}CookSingleLEDServiceState_t;

// Public Function Prototypes

bool InitCookSingleLEDService(uint8_t Priority);
bool PostToCookSingleLEDService(ES_Event_t ThisEvent);
ES_Event_t RunCookSingleLEDService(ES_Event_t ThisEvent);
CookSingleLEDServiceState_t QueryCookSingleLEDService(void);

#endif /* COOK_SINGLE_LED_SERVICE_H */