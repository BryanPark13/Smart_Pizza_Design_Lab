/****************************************************************************
 Module
   GameManagerSM.c

 Revision
   1.0.1

 Description
   GameManagerSM is the top-level state machine that runs the overall game flow.

 Notes

 History
 When           Who     What/Why
 -------------- ---     --------
 11/08/26 10:20  bp      Initial commit and base structure of the game manager state machine
****************************************************************************/

/*----------------------------- Include Files -----------------------------*/
#include "ES_Configure.h"
#include "ES_Framework.h"
#include "GameManagerSM.h"



/*----------------------------- Module Defines ----------------------------*/

/*---------------------------- Module Functions ---------------------------*/
/* prototypes for private functions for this machine.They should be functions
   relevant to the behavior of this state machine
*/



/*---------------------------- Module Variables ---------------------------*/
// everybody needs a state variable, you may need others as well.
// type of state variable should match htat of enum in header file
static GameManagerSMState_t CurrentState;

// with the introduction of Gen2, we need a module level Priority var as well
static uint8_t MyPriority;



/*------------------------------ Module Code ------------------------------*/

/****************************************************************************
InitGameManagerSM
****************************************************************************/
bool InitGameManagerSM(uint8_t Priority)
{
    ES_Event_t ThisEvent;
    
    MyPriority = Priority;
    
    CurrentState = InitPState;
    
    ThisEvent.EventType = ES_INIT;

    if (ES_PostToService(MyPriority, ThisEvent) == true)
    {
    return true;
    }
    else
    {
    return false;
  }
}

/****************************************************************************
PostToGameManagerSM
****************************************************************************/
bool PostToGameManagerSM(ES_Event_t ThisEvent)
{
    return ES_PostToService(MyPriority, ThisEvent);
}

/****************************************************************************
RunGameManagerSM
****************************************************************************/
ES_Event_t RunGameManagerSM(ES_Event_t ThisEvent)
{
    ES_Event_t ReturnEvent;

    ReturnEvent.EventType = ES_NO_EVENT; //assume no errors

    switch (CurrentState)
    {
        case InitPState: //Initial Pseudo State
        {
            if (ThisEvent.EventType == ES_INIT)
            {
                CurrentState = Welcome; // Replace with the actual next state
            }
        }
        break;

        case Welcome:
        {

        }
        // Handle events for this state
        break;

        case SetupGame:
        {

        }
        break;

        case PlayGame:
        {

        }
        break;
        

        case GameOver:
        {

        }
        break;

        default:
            break;
    }

    return ReturnEvent;
}


/***************************************************************************
 query functions
 ***************************************************************************/
GameManagerSMState_t QueryGameManagerSM(void)
{
    return CurrentState;
}

/***************************************************************************
 private functions
 ***************************************************************************/


