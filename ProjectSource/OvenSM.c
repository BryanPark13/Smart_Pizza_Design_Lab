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
#include "CookSingleLEDService.h"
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
static bool IsPanInOven(void);
static void CreateNewPizza(void);
static void FinishPizza(bool IsBurnt);
static int16_t CalculateCookScore(bool IsBurnt);

// static void PostEvent(bool (*PostFunc)(ES_Event_t), ES_EventType_t Type,
//                       uint16_t Param);
// static void PostCookTick(ES_EventType_t TickType);


/*---------------------------- Module Variables ---------------------------*/
// everybody needs a state variable, you may need others as well.
// type of state variable should match htat of enum in header file
static OvenSMState_t CurrentState;

// with the introduction of Gen2, we need a module level Priority var as well
static uint8_t MyPriority;

static uint16_t CurrCookDuration;   /* ms since the pan went in */
static uint16_t TargetCookTime;     /* ms, the blue goal LED */
static bool     RandomSeeded = false;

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

    ES_Event_t NewEventToPost;

    /* Keypress check for debugging */
    if (ThisEvent.EventType == ES_NEW_KEY)
    {   
        DB_printf("ES_NEW_KEY received with -> %c <- in OvenSM\r\n",
            (char)ThisEvent.EventParam);   

        if (ThisEvent.EventParam == 'z')   // z for GAME_SETUP
        {   
            NewEventToPost.EventType = GAME_SETUP;
            PostToOvenSM(NewEventToPost);
        }
        if(ThisEvent.EventParam == 'x')   // x for COOK_PAN_OUT
        {   
            NewEventToPost.EventType = COOK_PAN_OUT;
            PostToOvenSM(NewEventToPost);
        }
        if(ThisEvent.EventParam == 'c')   // c for GAME_START
        {   
            NewEventToPost.EventType = GAME_START;
            PostToOvenSM(NewEventToPost);
        }
        if(ThisEvent.EventParam == 'v')   // v for GAME_OVER
        {   
            NewEventToPost.EventType = GAME_OVER;
            PostToOvenSM(NewEventToPost);
        }

    }


    /* GAME_OVER: from any state, stop everything and go back to OvenOff */
    if ((ThisEvent.EventType == GAME_OVER) && (CurrentState != InitPState))
    {
        ES_Timer_StopTimer(COOK_TICK_TIMER);
        ES_Timer_StopTimer(WAIT_NEW_PIZZA_TIMER);
        DB_printf("OvenSM: GAME_OVER, state unknown -> OvenOff\r\n");
        CurrentState = OvenOff;
        return ReturnEvent;
    }


    // Normal Switch for CurrenState
    switch (CurrentState)
    {
        case OvenInitPState: //Initial Pseudo State
        {
            if (ThisEvent.EventType == ES_INIT)
            {
                DB_printf("OvenSM: state OvenInitPState -> OvenOff\r\n");
                CurrentState = OvenOff; 
            }
        }
        break;

        case OvenOff:
        {   
            DB_printf("OvenSM: In OvenOff state\r\n");
            if (ThisEvent.EventType == GAME_SETUP)
            {
                if (IsPanInOven())
                {   
                    DB_printf("OvenSM: received GAME_SETUP, pan in oven. state OvenOff -> OvenSetup\r\n");
                    CurrentState = OvenSetup;
                }
                else // pan not in oven
                {   
                    DB_printf("OvenSM: received GAME_SETUP, pan NOT in oven. state OvenOff -> OvenOn\r\n");
                    NewEventToPost.EventType = OVEN_READY;
                    PostToGameManagerSM(NewEventToPost);
                    CurrentState = OvenOn;
                }
            }
        }
        break; // end OvenOff state

        case OvenSetup:
        {
            DB_printf("OvenSM: In OvenSetup state\r\n");
            if (ThisEvent.EventType == COOK_PAN_OUT)
            {
                NewEventToPost.EventType = OVEN_READY;
                PostToGameManagerSM(NewEventToPost);
                DB_printf("OvenSM: received COOK_PAN_OUT, state OvenSetup -> OvenOn\r\n");
                CurrentState = OvenOn;
            }
        }
        break; // end OvenSetup state

        case OvenOn:
        {
            DB_printf("OvenSM: In OvenOn state\r\n");
            if (ThisEvent.EventType == GAME_START)
            {   
                DB_printf("OvenSM: received GAME_START");

                /* Seed once, from the time the player pressed start, so the
                   target sequence differs from game to game. */
                if (!RandomSeeded)
                {
                    srand((unsigned int)ES_Timer_GetTime());
                    RandomSeeded = true;
                }
                CreateNewPizza();
                DB_printf("OvenSM: Created new pizza for %u ms\r\n", TargetCookTime);

                NewEventToPost.EventType = NEW_PIZZA;
                NewEventToPost.EventParam = TargetCookTime;
                PostToNeoPixelStripService(NewEventToPost);
                PostToCookSingleLEDService(NewEventToPost);

                DB_printf("OvenSM: state OvenOn -> ReadyPanOut\r\n");
                CurrentState = ReadyPanOut;
            }
        }
        break; // end OvenOn state
        

        case ReadyPanOut:
        {

        }
        break; // end ReadyPanOut state

        case IdlePanOut:
        {

        }
        break; // end IdlePanOut state

        case StillRaw:
        {

        }
        break; // end StillRaw state

        case Cooking:
        {

        }
        break; // end Cooking state

        case Burnt:
        {

        }
        break; // end Burnt state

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

 static bool IsPanInOven(void)
/* True when IR beam is broken, i.e. pan is in oven. */
{
    return (IR_BEAM_PIN == IR_BEAM_BROKEN_LEVEL);
}



static void CreateNewPizza(void)
/* Pick a new target cook time (whole seconds, so it lands on one LED) and
   show it: blue goal LED on the strip, cook single LED on. */
{
    uint16_t Seconds = MIN_TARGET_COOK_S +
        (uint16_t)(rand() % (MAX_TARGET_COOK_S - MIN_TARGET_COOK_S + 1u));
    TargetCookTime = Seconds * 1000u;
}