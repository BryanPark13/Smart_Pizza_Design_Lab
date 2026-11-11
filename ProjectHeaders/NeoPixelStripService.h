/****************************************************************************

    Header file for NeoPixelStripService
    based on the Gen2 Events and Services Framework

    Drives the WS2812 (NeoPixel) chain on ONE data wire (SDO2).
    NPSS decides what the strip shows from the events it is sent:
      GameManagerSM : WELCOME, GAME_SETUP, GAME_START, GAME_OVER
      OvenSM        : NEW_PIZZA, COOK_TICK_RAW, COOK_TICK, COOK_TICK_BURNT,
                      NO_PIZZA
      SlicerSM      : NEW_PIZZA_TO_CUT, ONE_CUT..FOUR_CUT, PIZZA_CUT_DONE
    It does not talk to GameDisplayService.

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
  NPSS_InitPState,
  NPSS_Idle,        // Welcome / Setup / Countdown / GameOver: attract animation
  NPSS_Playing      // cook gauge + cut gauge
}NeoPixelStripServiceState_t;

// Public Function Prototypes

bool InitNeoPixelStripService(uint8_t Priority);
bool PostToNeoPixelStripService(ES_Event_t ThisEvent);
ES_Event_t RunNeoPixelStripService(ES_Event_t ThisEvent);
NeoPixelStripServiceState_t QueryNeoPixelStripService(void);

#endif /* NEO_PIXEL_STRIP_SERVICE_H */
