/****************************************************************************
 Module
   KnifeSM.c

 Revision
   1.0.1

 Description
   KnifeSM

 Notes

 History
 When           Who     What/Why
 -------------- ---     --------
 11/08/26 11:11  bp      Initial commit and base structure of the knife state machine
****************************************************************************/

/*----------------------------- Include Files -----------------------------*/
#include "ES_Configure.h"
#include "ES_Framework.h"
#include "KnifeSM.h"



/*----------------------------- Module Defines ----------------------------*/

/*---------------------------- Module Functions ---------------------------*/
/* prototypes for private functions for this machine.They should be functions
   relevant to the behavior of this state machine
*/



/*---------------------------- Module Variables ---------------------------*/
// everybody needs a state variable, you may need others as well.
// type of state variable should match htat of enum in header file
static KnifeSMState_t CurrentState;

// with the introduction of Gen2, we need a module level Priority var as well
static uint8_t MyPriority;



/*------------------------------ Module Code ------------------------------*/

/****************************************************************************
InitKnifeSM
****************************************************************************/
bool InitKnifeSM(uint8_t Priority)
{
    ES_Event_t ThisEvent;
    
    MyPriority = Priority;
    
    CurrentState = KnifeInitPState;
    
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
PostToKnifeSM
****************************************************************************/
bool PostToKnifeSM(ES_Event_t ThisEvent)
{
    return ES_PostToService(MyPriority, ThisEvent);
}

/****************************************************************************
RunKnifeSM
****************************************************************************/
ES_Event_t RunKnifeSM(ES_Event_t ThisEvent)
{
    ES_Event_t ReturnEvent;

    ReturnEvent.EventType = ES_NO_EVENT; //assume no errors

    switch (CurrentState)
    {
        case KnifeInitPState: //Initial Pseudo State
        {
            if (ThisEvent.EventType == ES_INIT)
            {
                CurrentState = KnifeFullyUp; // Replace with the actual next state
            }
        }
        break;

        case KnifeFullyUp:
        {

        }
        // Handle events for this state
        break;

        case KnifeDropping:
        {

        }
        break;

        case KnifeFullyDown:
        {

        }
        break;
        

        case KnifeRising:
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
KnifeSMState_t QueryKnifeSM(void)
{
    return CurrentState;
}

/***************************************************************************
 private functions
 ***************************************************************************/


