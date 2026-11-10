/****************************************************************************
 Header file for LEDMatrixService

 Handles the row-by-row copy of the shared display buffer (owned by the
 DM_Display HAL) out to the MAX7219 modules, without blocking the framework.
 ****************************************************************************/
#ifndef LEDMatrixService_H
#define LEDMatrixService_H

#include <stdint.h>
#include <stdbool.h>
#include "ES_Events.h"
#include "ES_Port.h"

// States are prefixed so they don't collide with other services' enums
typedef enum
{
  LEDM_Initializing,
  LEDM_Idle,
  LEDM_Updating
} LEDMatrixState_t;

// Public Function Prototypes
bool InitLEDMatrixService(uint8_t Priority);
bool PostToLEDMatrixService(ES_Event_t ThisEvent);
ES_Event_t RunLEDMatrixService(ES_Event_t ThisEvent);
LEDMatrixState_t QueryLEDMatrixService(void);

#endif /* LEDMatrixService_H */