/****************************************************************************
 Module
   CookSingleLEDService.c

 Notes

 History
 When           Who     What/Why
 -------------- ---     --------
 11/08/26 11:11  bp      Initial commit and base structure of the knife state machine
****************************************************************************/

/*----------------------------- Include Files -----------------------------*/
#include "ES_Configure.h"
#include "ES_Framework.h"
#include "CookSingleLEDService.h"



/*----------------------------- Module Defines ----------------------------*/

/*---------------------------- Module Functions ---------------------------*/
/* prototypes for private functions for this machine.They should be functions
   relevant to the behavior of this state machine
*/



/*---------------------------- Module Variables ---------------------------*/
// everybody needs a state variable, you may need others as well.
// type of state variable should match htat of enum in header file
static CookSingleLEDServiceState_t CurrentState;

// with the introduction of Gen2, we need a module level Priority var as well
static uint8_t MyPriority;



/*------------------------------ Module Code ------------------------------*/

/****************************************************************************
InitCookSingleLEDService
****************************************************************************/
bool InitCookSingleLEDService(uint8_t Priority)
{
    ES_Event_t ThisEvent;
    
    MyPriority = Priority;
    
    CurrentState = CookLED_InitPState;
    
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
PostToCookSingleLEDService
****************************************************************************/
bool PostToCookSingleLEDService(ES_Event_t ThisEvent)
{
    return ES_PostToService(MyPriority, ThisEvent);
}

/****************************************************************************
RunCookSingleLEDService
****************************************************************************/
ES_Event_t RunCookSingleLEDService(ES_Event_t ThisEvent)
{
    ES_Event_t ReturnEvent;

    ReturnEvent.EventType = ES_NO_EVENT; //assume no errors

    switch (CurrentState)
    {
        case CookLED_InitPState: //Initial Pseudo State
        {
            if (ThisEvent.EventType == ES_INIT)
            {
                CurrentState = CookLED_Off; // Replace with the actual next state
            }
        }
        break;

        case CookLED_Off:
        {

        }
        // Handle events for this state
        break;

        case CookLED_On:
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
CookSingleLEDServiceState_t QueryCookSingleLEDService(void)
{
    return CurrentState;
}

/***************************************************************************
 private functions
 ***************************************************************************/


