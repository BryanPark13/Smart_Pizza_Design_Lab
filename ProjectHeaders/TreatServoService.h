/****************************************************************************

    Header file for TreatServoService
    based on the Gen2 Events and Services Framework

 ****************************************************************************/

#ifndef TREAT_SERVO_SERVICE_H
#define TREAT_SERVO_SERVICE_H

// Event Definitions
#include "ES_Configure.h" /* gets us event definitions */
#include "ES_Types.h"     /* gets bool type for returns */

// typedefs for the states
// State definitions for use with the query function
typedef enum
{
  TreatServo_InitPState, TreatServoIdle, TreatServoDispensing, TreatServoHoldingOut,
  TreatServoReturning
}TreatServoServiceState_t;

// Public Function Prototypes

bool InitTreatServoService(uint8_t Priority);
bool PostToTreatServoService(ES_Event_t ThisEvent);
ES_Event_t RunTreatServoService(ES_Event_t ThisEvent);
TreatServoServiceState_t QueryTreatServoService(void);

#endif /* TREAT_SERVO_SERVICE_H */