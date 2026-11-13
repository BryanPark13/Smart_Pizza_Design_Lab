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
#include <xc.h>
#include "PIC32_AD_Lib.h"
#include "bitdefs.h"
#include "dbprintf.h"



/*----------------------------- Module Defines ----------------------------*/
// Prints every CUT_PAN_MOVED angle to the terminal. Comment out once the
// AS5600 is confirmed working.
// #define PAN_ANGLE_DEBUG

#ifdef PAN_ANGLE_DEBUG
#define PAN_DEBUG_PERIOD_MS 100
#endif



#define PAN_ANGLE_AN_MASK  BIT12HI    // AS5600 OUT -> RB12 / AN12 (pin 23)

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

    // AS5600 analog OUT on RB12/AN12. Check4PanAngle reads it every pass.
    ANSELBbits.ANSB12 = 1;           // analog
    TRISBbits.TRISB12 = 1;           // input
    ADC_ConfigAutoScan(PAN_ANGLE_AN_MASK);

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

#ifdef PAN_ANGLE_DEBUG
    if (ThisEvent.EventType == ES_INIT)
    {
        ES_Timer_InitTimer(PAN_DEBUG_TIMER, PAN_DEBUG_PERIOD_MS);
    }
    // else if ((ThisEvent.EventType == ES_TIMEOUT) &&
    //          (ThisEvent.EventParam == PAN_DEBUG_TIMER))
    // {
    //     uint32_t Result[1];
    //     ADC_MultiRead(Result);
    //     uint16_t Counts = (uint16_t)Result[0];
    //     uint16_t Tenths = (uint16_t)(((uint32_t)Counts * 3600u) / 1024u);
    //     DB_printf("Pan: %u counts = %u.%u deg\r\n",
    //               Counts, Tenths / 10, Tenths % 10);
    //     ES_Timer_InitTimer(PAN_DEBUG_TIMER, PAN_DEBUG_PERIOD_MS);
    // }

    else if (ThisEvent.EventType == CUT_PAN_MOVED)
    {
        // counts 0..1023 -> tenths of a degree 0..3596
        uint16_t Tenths = (uint16_t)(((uint32_t)ThisEvent.EventParam * 3600u) / 1024u);
        DB_printf("slc %u.%u deg\r\n",
                   Tenths / 10, Tenths % 10);
    }
#endif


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


