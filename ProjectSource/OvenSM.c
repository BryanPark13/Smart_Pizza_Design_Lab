/****************************************************************************
 Module
   OvenSM.c

 Revision
   1.0.1

 Description
   OvenSM 

 Notes

 History
 When           Who     What/Why
 -------------- ---     --------
 11/08/26 11:11  bp      Initial commit and base structure of the oven state machine
****************************************************************************/

/*----------------------------- Include Files -----------------------------*/
#include "ES_Configure.h"
#include "ES_Framework.h"
#include "OvenSM.h"



/*----------------------------- Module Defines ----------------------------*/

/*---------------------------- Module Functions ---------------------------*/
/* prototypes for private functions for this machine.They should be functions
   relevant to the behavior of this state machine
*/



/*---------------------------- Module Variables ---------------------------*/
// everybody needs a state variable, you may need others as well.
// type of state variable should match htat of enum in header file
static OvenSMState_t CurrentState;

// with the introduction of Gen2, we need a module level Priority var as well
static uint8_t MyPriority;



/*------------------------------ Module Code ------------------------------*/

/****************************************************************************
InitOvenSM
****************************************************************************/
bool InitOvenSM(uint8_t Priority)
{
    ES_Event_t ThisEvent;
    
    MyPriority = Priority;
    
    CurrentState = OvenInitPState;
    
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
PostToOvenSM
****************************************************************************/
bool PostToOvenSM(ES_Event_t ThisEvent)
{
    return ES_PostToService(MyPriority, ThisEvent);
}

/****************************************************************************
RunOvenSM
****************************************************************************/
ES_Event_t RunOvenSM(ES_Event_t ThisEvent)
{
    ES_Event_t ReturnEvent;

    ReturnEvent.EventType = ES_NO_EVENT; //assume no errors

    switch (CurrentState)
    {
        case OvenInitPState: //Initial Pseudo State
        {
            if (ThisEvent.EventType == ES_INIT)
            {
                CurrentState = OvenOff; // Replace with the actual next state
            }
        }
        break;

        case OvenOff:
        {

        }
        // Handle events for this state
        break;

        case OvenSetup:
        {

        }
        break;

        case OvenOn:
        {

        }
        break;
        

        case ReadyPanOut:
        {

        }
        break;

        case IdlePanOut:
        {

        }
        break;

        case StillRaw:
        {

        }
        break;

        case Cooking:
        {

        }
        break;

        case Burnt:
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
OvenSMState_t QueryOvenSM(void)
{
    return CurrentState;
}

/***************************************************************************
 private functions
 ***************************************************************************/


