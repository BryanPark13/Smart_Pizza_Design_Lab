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
#include "dbprintf.h"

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

// Use keypress to simulate events received, for debugging
#define OVEN_SM_TEST_KEYS


#define TICK_PERIOD_MS            100u    /* CookTickTimer period */
#define WAIT_NEW_PIZZA_MS        3000u    /* pause between pizzas */
 
#define MIN_COOK_DURATION_MS     1000u    /* StillRaw -> Cooking */
#define MIN_TARGET_COOK_S           6u    /* TargetCookTime range, whole seconds */
#define MAX_TARGET_COOK_S          10u    
#define BURNT_THRESHOLD_PERCENT    50u    /* burnt at Target + 50% of Target */

#define MAX_COOK_DISPLAY_S           15u    /* max time available on CookDisplay

/* Pizza list: target cook times (whole seconds) come in pairs that each add
   up to 16 s. At GAME_START the pairs are shuffled and each pair's order is
   flipped at random, so every game gets the same pizzas in a different
   order, and after every 2nd pizza every team has had the same total cook
   time. 5 pairs = 10 pizzas, more than a 60 s game can use. */
#define NUM_PIZZA_PAIRS             5u
#define PIZZA_LIST_LEN             (2u * NUM_PIZZA_PAIRS)

/* Scoring */                                                                   //TODO: tune score values
#define MAX_COOK_SCORE           500     /* pulled out exactly on target */
#define SCORE_LOSS_PER_100MS      10     /* lost per 100 ms off target */
#define BURNT_COOK_SCORE           0     /* 0 points for burnt pizza */
 
/* IR beam sensor.  */                                               
#define IR_BEAM_PIN               PORTAbits.RA1
#define IR_BEAM_BROKEN_LEVEL      0                          // TODO: set to level it reads when beam is broken (pan in oven)
 

/*---------------------------- Module Functions ---------------------------*/
/* prototypes for private functions for this machine.They should be functions
   relevant to the behavior of this state machine
*/
static bool IsPanInOven(void);
static void CreateNewPizza(void);
static void GeneratePizzaList(void);
static uint16_t CalculateCookScore(bool IsBurnt);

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
static uint16_t BurntTime;          /* ms,  LED red beyond this point */
static uint16_t CookScore;          /* points for the current pizza */

static bool     RandomSeeded = false;

/* Each pair sums to 16 s */
static const uint8_t PizzaPairs[NUM_PIZZA_PAIRS][2] = 
    {
        { 6, 10 }, { 7, 9 }, { 8, 8 }, { 6, 10 }, { 7, 9 }
    };
static uint8_t PizzaList[PIZZA_LIST_LEN];   /* this game's targets, seconds */
static uint8_t PizzaIndex = 0;                  /* next entry to use */
 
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

    #ifdef OVEN_SM_TEST_KEYS
    DB_printf("OvenSM: Keypress to simulate events received, for debugging\r\n");
    DB_printf("z for GAME_SETUP\r\n");
    DB_printf("x for GAME_START\r\n");
    DB_printf("c for COOK_PAN_OUT\r\n");
    DB_printf("v for GAME_OVER\r\n");
    DB_printf("b for COOK_PAN_IN\r\n\n");
    #endif  // OVEN_SM_TEST_KEYS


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

    #ifdef OVEN_SM_TEST_KEYS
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
        if(ThisEvent.EventParam == 'b')   // b for COOK_PAN_IN
        {   
            NewEventToPost.EventType = COOK_PAN_IN;
            PostToOvenSM(NewEventToPost);
        }
    return ReturnEvent;
    }
    #endif  // OVEN_SM_TEST_KEYS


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
                GeneratePizzaList();   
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
            DB_printf("OvenSM: In ReadyPanOut state\r\n");
            if (ThisEvent.EventType == COOK_PAN_IN)
            {
                CurrCookDuration = 0;
                ES_Timer_InitTimer(COOK_TICK_TIMER, TICK_PERIOD_MS);
                DB_printf("OvenSM: received COOK_PAN_IN, state ReadyPanOut -> Cooking\r\n");
                CurrentState = StillRaw;
            }
        }
        break; // end ReadyPanOut state


        case StillRaw:
        {
            DB_printf("OvenSM: In StillRaw state, CurrCookDuration = %u\r\n", CurrCookDuration);
            if (ThisEvent.EventType == COOK_PAN_OUT)   
            {
                /* Pulled out pan too early: let the player put it back in and
                   start this pizza again. Re-send NEW_PIZZA so the strip
                   clears the fill and lights the same target LED blue. */
                DB_printf("OvenSM: received COOK_PAN_OUT, state StillRaw -> ReadyPanOut\r\n");
                ES_Timer_StopTimer(COOK_TICK_TIMER);
                NewEventToPost.EventType = NEW_PIZZA;
                NewEventToPost.EventParam = TargetCookTime;
                PostToNeoPixelStripService(NewEventToPost);                   
                CurrentState = ReadyPanOut;
            }
            else if ((ThisEvent.EventType == ES_TIMEOUT) &&
                (ThisEvent.EventParam == COOK_TICK_TIMER))
            {
                if (CurrCookDuration < MIN_COOK_DURATION_MS)    // stay in StillRaw state
                {
                    NewEventToPost.EventType = COOK_TICK_RAW;
                    NewEventToPost.EventParam = CurrCookDuration;
                    PostToNeoPixelStripService(NewEventToPost);     

                    CurrCookDuration += TICK_PERIOD_MS;
                    ES_Timer_InitTimer(COOK_TICK_TIMER, TICK_PERIOD_MS);

                }
                else // CurrCookDuration >= MIN_COOK_DURATION_MS: transition to Cooking state
                {
                    NewEventToPost.EventType = COOK_TICK;
                    NewEventToPost.EventParam = CurrCookDuration;
                    PostToNeoPixelStripService(NewEventToPost);
                    PostToSoundService(NewEventToPost);

                    CurrCookDuration += TICK_PERIOD_MS;
                    ES_Timer_InitTimer(COOK_TICK_TIMER, TICK_PERIOD_MS);

                    DB_printf("OvenSM: state StillRaw -> Cooking\r\n");
                    CurrentState = Cooking;
                }
                
            }
            
        }
        break; // end StillRaw state


        case Cooking:
        {
            DB_printf("OvenSM: In Cooking state, CurrCookDuration = %u\r\n", CurrCookDuration);
            if (ThisEvent.EventType == COOK_PAN_OUT)  // transition to IdlePanOut state
            {
                DB_printf("OvenSM: received COOK_PAN_OUT");
                ES_Timer_StopTimer(COOK_TICK_TIMER);
 
                CookScore = CalculateCookScore(/*IsBurnt=*/false);
                DB_printf("OvenSM: Cooked pizza, score = %u\r\n", CookScore);

                NewEventToPost.EventType = NEW_PIZZA_COOKED;
                NewEventToPost.EventParam = (uint16_t)CookScore;

                PostToGameManagerSM(NewEventToPost);    
                /* Only a good pizza goes to the cutting station */
                PostToSlicerSM(NewEventToPost);
              
                NewEventToPost.EventType = NO_PIZZA;
                PostToNeoPixelStripService(NewEventToPost);
                PostToCookSingleLEDService(NewEventToPost);

                ES_Timer_InitTimer(WAIT_NEW_PIZZA_TIMER, WAIT_NEW_PIZZA_MS);

                DB_printf("OvenSM: state Cooking -> IdlePanOut\r\n");
                CurrentState = IdlePanOut;
            }
            else if ((ThisEvent.EventType == ES_TIMEOUT) &&
                (ThisEvent.EventParam == COOK_TICK_TIMER))
            {
                if (CurrCookDuration < BurntTime)  // stay in Cooking state 
                {
                    NewEventToPost.EventType = COOK_TICK;
                    NewEventToPost.EventParam = CurrCookDuration;
                    PostToNeoPixelStripService(NewEventToPost);
                    PostToSoundService(NewEventToPost);

                    CurrCookDuration += TICK_PERIOD_MS;
                    ES_Timer_InitTimer(COOK_TICK_TIMER, TICK_PERIOD_MS);
     
                }
                else // CurrCookDuration >= BurntTime: transition to Burnt state
                {
                    NewEventToPost.EventType = COOK_TICK_BURNT;
                    NewEventToPost.EventParam = CurrCookDuration;
                    PostToNeoPixelStripService(NewEventToPost);
                    PostToSoundService(NewEventToPost);

                    CurrCookDuration += TICK_PERIOD_MS;
                    ES_Timer_InitTimer(COOK_TICK_TIMER, TICK_PERIOD_MS);
                    
                    DB_printf("OvenSM: state Cooking -> Burnt\r\n");
                    CurrentState = Burnt;
                }
                 
            }
            
        }
        break; // end Cooking state

        case Burnt:
        {
            DB_printf("OvenSM: In Burnt state, CurrCookDuration = %u\r\n", CurrCookDuration);
            if (ThisEvent.EventType == COOK_PAN_OUT)  // transition to IdlePanOut state
            {
                DB_printf("OvenSM: received COOK_PAN_OUT");
                ES_Timer_StopTimer(COOK_TICK_TIMER);
 
                CookScore = CalculateCookScore(/*IsBurnt=*/true);
                DB_printf("OvenSM: Burnt pizza, score = %u\r\n", CookScore);

                NewEventToPost.EventType = NEW_PIZZA_COOKED;
                NewEventToPost.EventParam = (uint16_t)CookScore;

                PostToGameManagerSM(NewEventToPost);    
                /* burnt pizza does NOT go to cutting station */
              
                NewEventToPost.EventType = NO_PIZZA;
                PostToNeoPixelStripService(NewEventToPost);
                PostToCookSingleLEDService(NewEventToPost);

                ES_Timer_InitTimer(WAIT_NEW_PIZZA_TIMER, WAIT_NEW_PIZZA_MS);

                DB_printf("OvenSM: state Burnt -> IdlePanOut\r\n");
                CurrentState = IdlePanOut;
            }
            else if ((ThisEvent.EventType == ES_TIMEOUT) &&   // stay in Burnt state
                (ThisEvent.EventParam == COOK_TICK_TIMER)) 
            {
                NewEventToPost.EventType = COOK_TICK_BURNT;
                NewEventToPost.EventParam = CurrCookDuration;
                PostToNeoPixelStripService(NewEventToPost);
                PostToSoundService(NewEventToPost);

                if (CurrCookDuration < MAX_COOK_DISPLAY_S * 1000u)  
                {
                    CurrCookDuration += TICK_PERIOD_MS;
                    ES_Timer_InitTimer(COOK_TICK_TIMER, TICK_PERIOD_MS);
                }
                else{ // CurrCookDuration exceeds MAX_COOK_DISPLAY_S
                    //Stop incrementing CurrCookDuration & dont start new CookTickTimer
                    ES_Timer_StopTimer(COOK_TICK_TIMER);
                }       
            }        
        }   
        break; // end Burnt state

        case IdlePanOut:
        {
            if ((ThisEvent.EventType == ES_TIMEOUT) &&
                (ThisEvent.EventParam == WAIT_NEW_PIZZA_TIMER))
            {
                CreateNewPizza();
                DB_printf("OvenSM: Created new pizza for %u ms\r\n", TargetCookTime);

                NewEventToPost.EventType = NEW_PIZZA;
                NewEventToPost.EventParam = TargetCookTime;
                PostToNeoPixelStripService(NewEventToPost);
                PostToCookSingleLEDService(NewEventToPost);

                DB_printf("OvenSM: state IdlePanOut -> ReadyPanOut\r\n");
                CurrentState = ReadyPanOut;
            }
        }
        break; // end IdlePanOut state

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


/* Build this game's pizza list: shuffle the pairs (Fisher-Yates), then flip
   each pair's order at random. */
static void GeneratePizzaList(void)
{
    uint8_t Order[NUM_PIZZA_PAIRS];
    uint8_t i, j, Temp, First, Second;
 
    for (i = 0; i < NUM_PIZZA_PAIRS; i++)
    {
        Order[i] = i;
    }
    for (i = NUM_PIZZA_PAIRS - 1u; i > 0u; i--)
    {
        j = (uint8_t)(rand() % (i + 1u));
        Temp = Order[i];
        Order[i] = Order[j];
        Order[j] = Temp;
    }
    for (i = 0; i < NUM_PIZZA_PAIRS; i++)
    {
        First  = PizzaPairs[Order[i]][0];
        Second = PizzaPairs[Order[i]][1];
        if (rand() & 1)
        {
            Temp = First;
            First = Second;
            Second = Temp;
        }
        PizzaList[2u * i]      = First;
        PizzaList[2u * i + 1u] = Second;
    }
    PizzaIndex = 0;
}

static void CreateNewPizza(void)
/* Pick a new target cook time (whole seconds, so it lands on one LED) and
   show it: blue goal LED on the strip, cook single LED on. */
{
    if (PizzaIndex >= PIZZA_LIST_LEN)
    {
        GeneratePizzaList();   /* only if a team somehow uses all 10 */
    }
    TargetCookTime = (uint16_t)PizzaList[PizzaIndex] * 1000u;
    PizzaIndex++;
    BurntTime = TargetCookTime + (uint16_t)((uint32_t)TargetCookTime * BURNT_THRESHOLD_PERCENT / 100u);
}

static uint16_t CalculateCookScore(bool IsBurnt)
{
    int32_t  Score;
 
    if (IsBurnt)
    {
        return BURNT_COOK_SCORE;
    }
 
    else
    {
        
    int32_t ErrorMs = (CurrCookDuration > TargetCookTime) ?
              (CurrCookDuration - TargetCookTime) :  // if overcooked, how much over
              (TargetCookTime - CurrCookDuration);   // if undercooked, how much under
 
    Score = (int32_t)MAX_COOK_SCORE - (int32_t)(ErrorMs / 100u) * SCORE_LOSS_PER_100MS;
    DB_printf("OvenSM: CurrCookDuration=%u, TargetCookTime=%u, ErrorMs=%d, Score=%d\r\n",
              CurrCookDuration, TargetCookTime, ErrorMs, Score);
    if (Score < 0)
    {
        Score = 0;
    }
    }
    return (uint16_t)Score;
}
