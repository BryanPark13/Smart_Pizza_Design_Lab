/****************************************************************************

    Header file for NeoPixelStripService
    based on the Gen2 Events and Services Framework

 ****************************************************************************/
#ifndef NEO_PIXEL_STRIP_SERVICE_H
#define NEO_PIXEL_STRIP_SERVICE_H

// Event Definitions
#include "ES_Configure.h" /* gets us event definitions */
#include "ES_Types.h"     /* gets bool type for returns */

// typedefs for the states
// State definitions for use with the query function
typedef enum
{
  NPSS_InitPState, NPSS_Welcome, NPSS_PlayGame, NPSS_GameOver
}NeoPixelStripServiceState_t;

// Public Function Prototypes

bool InitNeoPixelStripService(uint8_t Priority);
bool PostToNeoPixelStripService(ES_Event_t ThisEvent);
ES_Event_t RunNeoPixelStripService(ES_Event_t ThisEvent);
NeoPixelStripServiceState_t QueryNeoPixelStripService(void);

#endif /* NEO_PIXEL_STRIP_SERVICE_H */
