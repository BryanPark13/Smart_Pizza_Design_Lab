/****************************************************************************

    Header file for SoundService
    based on the Gen2 Events and Services Framework

 ****************************************************************************/
#ifndef SOUND_SERVICE_H
#define SOUND_SERVICE_H

// Event Definitions
#include "ES_Configure.h" /* gets us event definitions */
#include "ES_Types.h"     /* gets bool type for returns */

// typedefs for the states
// State definitions for use with the query function
typedef enum
{
  SoundServiceInitPState, SpeakerIdle, SpeakerBusy
}SoundServiceState_t;

// Public Function Prototypes

bool InitSoundService(uint8_t Priority);
bool PostToSoundService(ES_Event_t ThisEvent);
ES_Event_t RunSoundService(ES_Event_t ThisEvent);
SoundServiceState_t QuerySoundService(void);

#endif /* SOUND_SERVICE_H */
