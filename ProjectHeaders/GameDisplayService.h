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