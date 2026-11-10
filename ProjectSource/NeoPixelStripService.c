/****************************************************************************
 Module
   NeoPixelStripService.c

 Revision
   1.0.1

 Description
   NeoPixelStripService

 Notes

 History
 When           Who     What/Why
 -------------- ---     --------
 11/09/26 11:11  bp      Initial commit and base structure of the neo pixel strip service state machine
****************************************************************************/

/*----------------------------- Include Files -----------------------------*/
#include "ES_Configure.h"
#include "ES_Framework.h"
#include "NeoPixelStripService.h"
#include "GameManagerSM.h"
#include "SlicerSM.h"



/*----------------------------- Module Defines ----------------------------*/

/*---------------------------- Module Functions ---------------------------*/
/* prototypes for private functions for this machine.They should be functions
   relevant to the behavior of this state machine
*/



/*---------------------------- Module Variables ---------------------------*/
// everybody needs a state variable, you may need others as well.
// type of state variable should match htat of enum in header file
static NeoPixelStripServiceState_t CurrentState;

// with the introduction of Gen2, we need a module level Priority var as well
static uint8_t MyPriority;



/*------------------------------ Module Code ------------------------------*/

/****************************************************************************
InitNeoPixelStripService
****************************************************************************/
bool InitNeoPixelStripService(uint8_t Priority)
{
    ES_Event_t ThisEvent;
    
    MyPriority = Priority;
    
    CurrentState = NPSS_InitPState;
    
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
PostToNeoPixelStripService
****************************************************************************/
bool PostToNeoPixelStripService(ES_Event_t ThisEvent)
{
    return ES_PostToService(MyPriority, ThisEvent);
}

/****************************************************************************
RunNeoPixelStripService
****************************************************************************/
ES_Event_t RunNeoPixelStripService(ES_Event_t ThisEvent)
{
    ES_Event_t ReturnEvent;

    ReturnEvent.EventType = ES_NO_EVENT; //assume no errors

    switch (CurrentState)
    {
        case NPSS_InitPState: //Initial Pseudo State
        {
            if (ThisEvent.EventType == ES_INIT)
            {
                CurrentState = NPSS_Welcome; // Replace with the actual next state
            }
        }
        break;

        case NPSS_Welcome:
        {

        }
        // Handle events for this state
        break;

        case NPSS_PlayGame:
        {

        }
        break;

        case NPSS_GameOver:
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
NeoPixelStripServiceState_t QueryNeoPixelStripService(void)
{
    return CurrentState;
}

/***************************************************************************
 private functions
 ***************************************************************************/


