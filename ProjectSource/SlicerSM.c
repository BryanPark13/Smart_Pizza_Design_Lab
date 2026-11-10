/****************************************************************************
 Module
   SlicerSM.c

 Revision
   1.0.1

 Description
   SlicerSM

 Notes

 History
 When           Who     What/Why
 -------------- ---     --------
 11/08/26 11:11  bp      Initial commit and base structure of the slicer state machine
****************************************************************************/

/*----------------------------- Include Files -----------------------------*/
#include "ES_Configure.h"
#include "ES_Framework.h"
#include "SlicerSM.h"



/*----------------------------- Module Defines ----------------------------*/

/*---------------------------- Module Functions ---------------------------*/
/* prototypes for private functions for this machine.They should be functions
   relevant to the behavior of this state machine
*/



/*---------------------------- Module Variables ---------------------------*/
// everybody needs a state variable, you may need others as well.
// type of state variable should match htat of enum in header file
static SlicerSMState_t CurrentState;

// with the introduction of Gen2, we need a module level Priority var as well
static uint8_t MyPriority;



/*------------------------------ Module Code ------------------------------*/

/****************************************************************************
InitSlicerSM
****************************************************************************/
bool InitSlicerSM(uint8_t Priority)
{
    ES_Event_t ThisEvent;
    
    MyPriority = Priority;
    
    CurrentState = SlicerInitPState;
    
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
PostToSlicerSM
****************************************************************************/
bool PostToSlicerSM(ES_Event_t ThisEvent)
{
    return ES_PostToService(MyPriority, ThisEvent);
}

/****************************************************************************
RunSlicerSM
****************************************************************************/
ES_Event_t RunSlicerSM(ES_Event_t ThisEvent)
{
    ES_Event_t ReturnEvent;

    ReturnEvent.EventType = ES_NO_EVENT; //assume no errors

    switch (CurrentState)
    {
        case SlicerInitPState: //Initial Pseudo State
        {
            if (ThisEvent.EventType == ES_INIT)
            {
                CurrentState = SlicerIdle; // Replace with the actual next state
            }
        }
        break;

        case SlicerIdle:
        {

        }
        // Handle events for this state
        break;

        case SlicerPrepare:
        {

        }
        break;

        case NoCut:
        {

        }
        break;
        

        case OneCut:
        {

        }
        break;

        case TwoCut:
        {

        }
        break;

        case ThreeCut:
        {

        }
        break;

        case FinalCut:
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
SlicerSMState_t QuerySlicerSM(void)
{
    return CurrentState;
}

/***************************************************************************
 private functions
 ***************************************************************************/


