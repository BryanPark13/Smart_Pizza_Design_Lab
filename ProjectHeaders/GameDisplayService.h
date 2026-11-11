/****************************************************************************
 Header file for GameDisplayService

 Handles the row-by-row copy of the shared display buffer (owned by the
 DM_Display HAL) out to the MAX7219 modules, without blocking the framework.
 ****************************************************************************/
#ifndef GameDisplayService_H
#define GameDisplayService_H

#include <stdint.h>
#include <stdbool.h>
#include "ES_Events.h"
#include "ES_Port.h"

// OVEN_GAUGE / CUT_GAUGE event param: goal and level, each 0-255 along the
// strip (0 = first LED, 255 = last LED). Level > goal shows red (overshoot).
// Example (in OvenSM):
//   ES_Event_t E;
//   E.EventType  = OVEN_GAUGE;
//   E.EventParam = GAUGE_PARAM(OvenGoal, CookLevel);
//   PostToGameDisplayService(E);
#define GAUGE_PARAM(goal, level) \
        ((uint16_t)((((uint16_t)(goal) & 0xFF) << 8) | ((level) & 0xFF)))
#define GAUGE_GOAL(param)   ((uint8_t)((param) >> 8))
#define GAUGE_LEVEL(param)  ((uint8_t)((param) & 0xFF))

typedef enum
{
  GDS_InitPState, GDS_Welcome, GDS_SetupGame, GDS_Countdown,
  GDS_PlayGame, GDS_GameOver
}GameDisplayServiceState_t;

// Public Function Prototypes
bool InitGameDisplayService(uint8_t Priority);
bool PostToGameDisplayService(ES_Event_t ThisEvent);
ES_Event_t RunGameDisplayService(ES_Event_t ThisEvent);
GameDisplayServiceState_t QueryGameDisplayService(void);

#endif /* GameDisplayService_H */