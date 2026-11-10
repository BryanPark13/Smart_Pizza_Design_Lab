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
#include <stdlib.h>     /* rand, srand */
#include <xc.h>         /* for the IR sensor pin read in IsPanInOven() */

#include "ES_Configure.h"
#include "ES_Framework.h"
#include "OvenSM.h"

#include "GameManagerSM.h"
#include "SlicerSM.h"
#include "NeoPixelStripService.h"
// #include "CookSingleLEDService.h"
#include "SoundService.h"
#include "GameDisplayService.h"

/*----------------------------- Module Defines ----------------------------*/

#define TICK_PERIOD_MS            100u    /* CookTickTimer period */
#define WAIT_NEW_PIZZA_MS        3000u    /* pause between pizzas */
 
#define MIN_COOK_DURATION_MS     1000u    /* StillRaw -> Cooking */
#define MIN_TARGET_COOK_S           6u    /* TargetCookTime range, whole seconds */
#define MAX_TARGET_COOK_S          10u    
#define BURNT_THRESHOLD_PERCENT    50u    /* burnt at Target + 50% of Target */
 
/* Scoring */                                               //TODO: tune score values
#define MAX_COOK_SCORE           500     /* pulled out exactly on target */
#define SCORE_LOSS_PER_100MS       10     /* lost per 100 ms off target */
#define BURNT_COOK_SCORE         (-0)   /* "minus points" for a burnt pizza */
 
/* IR beam sensor.  */                                               
#define IR_BEAM_PIN               PORTAbits.RA1
#define IR_BEAM_BROKEN_LEVEL      0                         // TODO: set to level it reads when beam is broken (pan in oven)
 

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


