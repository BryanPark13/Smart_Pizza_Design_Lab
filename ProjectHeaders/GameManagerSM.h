/****************************************************************************

    Header file for GameManagerSM
    based on the Gen2 Events and Services Framework

 ****************************************************************************/

#ifndef GAME_MANAGER_SM_H
#define GAME_MANAGER_SM_H

// Event Definitions
#include "ES_Configure.h" /* gets us event definitions */
#include "ES_Types.h"     /* gets bool type for returns */

// typedefs for the states
// State definitions for use with the query function
typedef enum
{
  InitPState, Welcome, SetupGame, Countdown,
  PlayGame, GameOver
}GameManagerSMState_t;

// Public Function Prototypes

bool InitGameManagerSM(uint8_t Priority);
bool PostToGameManagerSM(ES_Event_t ThisEvent);
ES_Event_t RunGameManagerSM(ES_Event_t ThisEvent);
GameManagerSMState_t QueryGameManagerSM(void);

#endif /* GAME_MANAGER_SM_H */
