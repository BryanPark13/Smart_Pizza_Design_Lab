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
#include "EventCheckers.h"

/*----------------------------- Module Defines ----------------------------*/

// Use keypress to simulate events received, for debugging
// #define OVEN_SM_TEST_KEYS
// #define OVEN_SM_DEBUG


#define TICK_PERIOD_MS            100u    /* CookTickTimer period */
#define WAIT_NEW_PIZZA_MS        1500u    /* pause between pizzas */
#define SOUND_TICK_PERIOD_MS     1000u    /* one tick sound per second */
#define NUM_TICK_SOUNDS            12u    /* TICK01..TICK12 on sound board */

 
#define MIN_COOK_DURATION_MS     1000u    /* StillRaw -> Cooking */
#define BURNT_THRESHOLD_PERCENT    50u    /* burnt at Target + 50% of Target */

#define MAX_COOK_DISPLAY_MS      10500u   /* full cook bar on the strip. Ends at
                                             the latest burn point (7 s target
                                             -> burnt at 10.5 s), and puts a 7 s
                                             target on the same pixel a 10 s one
                                             had on the old 15 s bar (7/10 * 15).
                                             Must match MAX_COOK_DISPLAY_MS in
                                             NeoPixelStripService.c */

/* Pizza list: target cook times (whole seconds) come in pairs that each add
   up to 10 s, so the average target is 5 s. At GAME_START the pairs are shuffled and each pair's order is
   flipped at random, so every game gets the same pizzas in a different
   order, and after every 2nd pizza every team has had the same total cook
   time. 5 pairs = 10 pizzas, more than a 60 s game can use. */
#define NUM_PIZZA_PAIRS             5u
#define PIZZA_LIST_LEN             (2u * NUM_PIZZA_PAIRS)

/* Scoring */                                                                   //TODO: tune score values
#define MAX_COOK_SCORE           500     /* pulled out exactly on target */
#define SCORE_LOSS_PER_100MS      10     /* lost per 100 ms off target */
#define BURNT_COOK_SCORE           0     /* 0 points for burnt pizza */
 

/*---------------------------- Module Functions ---------------------------*/
// prototypes for private functions for this machine.They should be functions
// relevant to the behavior of this state machine

static bool IsPanInOven(void);
static void CreateNewPizza(void);
static void GeneratePizzaList(void);
static void StartCooking(void);
static void EnterReadyPanOut(void);
static uint16_t CalculateCookScore(bool IsBurnt);


static void PostCookTick(ES_EventType_t TickType);
static void AdvanceCookTick(void);
static void PostNewPizza(void);
static void PostNoPizza(void);
static void SetCookLight(bool On);
static void PostEvent(bool (*PostFunc)(ES_Event_t), ES_EventType_t Type,
                      uint16_t Param);


/*---------------------------- Module Variables ---------------------------*/
// everybody needs a state variable, you may need others as well.
// type of state variable should match htat of enum in header file
static OvenSMState_t CurrentState;

// with the introduction of Gen2, we need a module level Priority var as well
static uint8_t MyPriority;

static uint16_t CurrCookDuration;   /* ms since the pan went in */
static uint16_t CookStartTime;      /* ES time (ms) when cooking started */
static uint16_t NextSoundMs;        /* cook time of the next tick sound */
static uint16_t TargetCookTime;     /* ms, the blue goal LED */
static uint16_t BurntTime;          /* ms,  LED red beyond this point */
static uint16_t CookScore;          /* points for the current pizza */

static bool     RandomSeeded = false;

/* Each pair sums to 16 s */
static const uint8_t PizzaPairs[NUM_PIZZA_PAIRS][2] = 
    {
        { 3, 7 }, { 4, 6 }, { 5, 5 }, { 3, 7 }, { 4, 6 }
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
    DB_printf("x for COOK_PAN_OUT\r\n");
    DB_printf("c for GAME_START\r\n");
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


    #ifdef OVEN_SM_TEST_KEYS

    ES_Event_t NewEventToPost;
    if (ThisEvent.EventType == ES_NEW_KEY)
    {   
        DB_printf("ES_NEW_KEY received with -> %c <- in OvenSM\r\n",
            (char)ThisEvent.EventParam);   

        NewEventToPost.EventType  = ES_NO_EVENT;   // stays this if key unused

        switch (ThisEvent.EventParam)
        {
            case 'z': NewEventToPost.EventType = GAME_SETUP;   break;
            case 'x': NewEventToPost.EventType = COOK_PAN_OUT; break;
            case 'c': NewEventToPost.EventType = GAME_START;   break;
            case 'v': NewEventToPost.EventType = GAME_OVER;    break;
            case 'b': NewEventToPost.EventType = COOK_PAN_IN;  break;
            default:                                           break;
        }

        if (NewEventToPost.EventType != ES_NO_EVENT)
        {
            PostToOvenSM(NewEventToPost);
        }
        return ReturnEvent;
    }
    #endif  // OVEN_SM_TEST_KEYS


    /* GAME_OVER: from any state, stop everything and go back to OvenOff */
    if ((ThisEvent.EventType == GAME_OVER) && (CurrentState != OvenInitPState))
    {
        ES_Timer_StopTimer(COOK_TICK_TIMER);
        ES_Timer_StopTimer(WAIT_NEW_PIZZA_TIMER);
        #ifdef OVEN_SM_DEBUG
        DB_printf("OvenSM: GAME_OVER, state unknown -> OvenOff\r\n");
        #endif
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
                #ifdef OVEN_SM_DEBUG
                DB_printf("OvenSM: state OvenInitPState -> OvenOff\r\n");
                #endif
                CurrentState = OvenOff; 
            }
        }
        break;

        case OvenOff:
        {   
            if (ThisEvent.EventType == GAME_SETUP)
            {
                if (IsPanInOven())
                {   
                    #ifdef OVEN_SM_DEBUG
                    DB_printf("OvenSM: received GAME_SETUP, pan in oven. state OvenOff -> OvenSetup\r\n");
                    #endif
                    CurrentState = OvenSetup;
                }
                else // pan not in oven
                {   
                    #ifdef OVEN_SM_DEBUG
                    DB_printf("OvenSM: received GAME_SETUP, pan NOT in oven. state OvenOff -> OvenOn\r\n");
                    #endif
                    PostEvent(PostToGameManagerSM, OVEN_READY, 0);
                    CurrentState = OvenOn;
                }
            }
        }
        break; // end OvenOff state

        case OvenSetup:
        {
            if (ThisEvent.EventType == COOK_PAN_OUT)
            {
                #ifdef OVEN_SM_DEBUG
                DB_printf("OvenSM: received COOK_PAN_OUT, state OvenSetup -> OvenOn\r\n");
                #endif
                PostEvent(PostToGameManagerSM, OVEN_READY, 0);
                CurrentState = OvenOn;
            }
        }
        break; // end OvenSetup state

        case OvenOn:
        {
            if (ThisEvent.EventType == GAME_START)
            {   
                
                /* Seed once, from the time the player pressed start, so the
                   target sequence differs from game to game. */
                if (!RandomSeeded)
                {
                    srand((unsigned int)ES_Timer_GetTime());
                    RandomSeeded = true;
                }
                GeneratePizzaList();   
                CreateNewPizza();

                PostNewPizza();

                #ifdef OVEN_SM_DEBUG
                DB_printf("OvenSM: received GAME_START \r\n");
                DB_printf("OvenSM: Created new pizza for %u ms\r\n", TargetCookTime);
                #endif
                EnterReadyPanOut();
            }
        }
        break; // end OvenOn state
        

        case ReadyPanOut:
        {
            if (ThisEvent.EventType == COOK_PAN_IN)
            {
                 #ifdef OVEN_SM_DEBUG
                    DB_printf("OvenSM: received COOK_PAN_IN, state ReadyPanOut -> StillRaw\r\n");
                #endif
                StartCooking();
            }
        }
        break; // end ReadyPanOut state


        case StillRaw:
        {
            #ifdef OVEN_SM_DEBUG
            DB_printf("OvenSM: In StillRaw state, CurrCookDuration = %u\r\n", CurrCookDuration);
            #endif
            if (ThisEvent.EventType == COOK_PAN_OUT)   
            {
                /* Pulled out pan too early: let the player put it back in and
                   start this pizza again. Re-send NEW_PIZZA so the strip
                   clears the fill and lights the same target LED blue. */
                
                ES_Timer_StopTimer(COOK_TICK_TIMER);
                PostNewPizza();
                SetCookLight(false);    // pan out, pizza no longer in oven
                
                #ifdef OVEN_SM_DEBUG
                DB_printf("OvenSM: received COOK_PAN_OUT, state StillRaw -> ReadyPanOut\r\n");
                #endif
                CurrentState = ReadyPanOut;
            }
            else if ((ThisEvent.EventType == ES_TIMEOUT) &&
                (ThisEvent.EventParam == COOK_TICK_TIMER))
            {
                if (CurrCookDuration < MIN_COOK_DURATION_MS)    // stay in StillRaw state
                {
                    PostCookTick(COOK_TICK_RAW);
                    AdvanceCookTick();
                }
                else // CurrCookDuration >= MIN_COOK_DURATION_MS: transition to Cooking state
                {
                    PostCookTick(COOK_TICK);
                    AdvanceCookTick();

                    #ifdef OVEN_SM_DEBUG
                    DB_printf("OvenSM: state StillRaw -> Cooking\r\n");
                    #endif
                    CurrentState = Cooking;
                }
                
            }
            
        }
        break; // end StillRaw state


        case Cooking:
        {
            #ifdef OVEN_SM_DEBUG
            DB_printf("OvenSM: In Cooking state, CurrCookDuration = %u\r\n", CurrCookDuration);
            #endif
            if (ThisEvent.EventType == COOK_PAN_OUT)  // transition to IdlePanOut state
            {
                ES_Timer_StopTimer(COOK_TICK_TIMER);

                // Score the exact time the pan came out, not the last tick
                CurrCookDuration = (uint16_t)(ES_Timer_GetTime() - CookStartTime);
                CookScore = CalculateCookScore(/*IsBurnt=*/false);

                PostEvent(PostToGameManagerSM, NEW_PIZZA_COOKED, CookScore);
                PostEvent(PostToSlicerSM,      NEW_PIZZA_COOKED, CookScore); // Only good pizza goes to SlicerSM
                PostNoPizza();
                SetCookLight(false);
                
                ES_Timer_InitTimer(WAIT_NEW_PIZZA_TIMER, WAIT_NEW_PIZZA_MS);

                #ifdef OVEN_SM_DEBUG
                DB_printf("OvenSM: received COOK_PAN_OUT, state Cooking -> IdlePanOut\r\n");
                #endif

                CurrentState = IdlePanOut;
            }
            else if ((ThisEvent.EventType == ES_TIMEOUT) &&
                (ThisEvent.EventParam == COOK_TICK_TIMER))
            {
                if (CurrCookDuration < BurntTime)  // stay in Cooking state 
                {
                    PostCookTick(COOK_TICK);
                    AdvanceCookTick();
     
                }
                else // CurrCookDuration >= BurntTime: transition to Burnt state
                {
                    PostCookTick(COOK_TICK_BURNT);
                    AdvanceCookTick();

                    #ifdef OVEN_SM_DEBUG
                    DB_printf("OvenSM: state Cooking -> Burnt\r\n");
                    #endif
                    CurrentState = Burnt;
                }
                 
            }
            
        }
        break; // end Cooking state

        case Burnt:
        {
            #ifdef OVEN_SM_DEBUG
            DB_printf("OvenSM: In Burnt state, CurrCookDuration = %u\r\n", CurrCookDuration);
            #endif

            if (ThisEvent.EventType == COOK_PAN_OUT)  // transition to IdlePanOut state
            {
                ES_Timer_StopTimer(COOK_TICK_TIMER);
 
                CookScore = CalculateCookScore(/*IsBurnt=*/true);

                PostEvent(PostToGameManagerSM, NEW_PIZZA_COOKED, CookScore);
                // Burnt pizza does NOT go to SlicerSM
                PostNoPizza();
                SetCookLight(false);

                ES_Timer_InitTimer(WAIT_NEW_PIZZA_TIMER, WAIT_NEW_PIZZA_MS);

                 #ifdef OVEN_SM_DEBUG
                DB_printf("OvenSM: received COOK_PAN_OUT, state Burnt -> IdlePanOut\r\n");
                #endif

                CurrentState = IdlePanOut;
            }
            else if ((ThisEvent.EventType == ES_TIMEOUT) &&   // stay in Burnt state
                (ThisEvent.EventParam == COOK_TICK_TIMER)) 
            {
                PostCookTick(COOK_TICK_BURNT);

                if (CurrCookDuration < MAX_COOK_DISPLAY_MS)  
                {
                    AdvanceCookTick();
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
                PostNewPizza();

                #ifdef OVEN_SM_DEBUG
                DB_printf("OvenSM: Created new pizza for %u ms\r\n", TargetCookTime);
                #endif

                EnterReadyPanOut();            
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

/* True when the debounced IR beam is broken, i.e. pan is in oven. */
static bool IsPanInOven(void)
{
    return IsIRBeamBroken(); //from EventCheckers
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
   show it: blue goal LED on the strip. (Cook single LED waits until the
   pizza is actually in the oven, see StartCooking.) */
{
    if (PizzaIndex >= PIZZA_LIST_LEN)
    {
        GeneratePizzaList();   /* only if a team somehow uses all 10 */
    }
    TargetCookTime = (uint16_t)PizzaList[PizzaIndex] * 1000u;
    PizzaIndex++;
    BurntTime = TargetCookTime + (uint16_t)((uint32_t)TargetCookTime * BURNT_THRESHOLD_PERCENT / 100u);
}


/* Start cooking the current pizza: reset the cook clock, start ticking,
   and go to StillRaw. Used when the pan goes in, or is already in when a
   new pizza is created. */
static void StartCooking(void)
{
    CurrCookDuration = 0;
    CookStartTime    = ES_Timer_GetTime();
    NextSoundMs      = SOUND_TICK_PERIOD_MS;
    ES_Timer_InitTimer(COOK_TICK_TIMER, TICK_PERIOD_MS);
    SetCookLight(true);     // pizza is in the oven
    CurrentState = StillRaw;
}


/* Called whenever a new pizza is ready. If the player already pushed the
   pan in (while OvenOn or IdlePanOut ignored COOK_PAN_IN), start cooking
   now; otherwise wait in ReadyPanOut for COOK_PAN_IN. */
static void EnterReadyPanOut(void)
{
    if (IsPanInOven())
    {
        #ifdef OVEN_SM_DEBUG
        DB_printf("OvenSM: pan already in, -> StillRaw\r\n");
        #endif
        StartCooking();
    }
    else
    {
        #ifdef OVEN_SM_DEBUG
        DB_printf("OvenSM: -> ReadyPanOut\r\n");
        #endif
        CurrentState = ReadyPanOut;
    }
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
        
        #ifdef OVEN_SM_DEBUG
        DB_printf("OvenSM: CurrCookDuration=%u, TargetCookTime=%u, ErrorMs=%d, Score=%d\r\n",
                CurrCookDuration, TargetCookTime, ErrorMs, Score);
        #endif

        if (Score < 0)
        {
            Score = 0;
        }
    }
    return (uint16_t)Score;
}


/* Post one cook tick at the current duration. Raw ticks go to the strip
   only; COOK_TICK and COOK_TICK_BURNT also go to SoundService. */
static void PostCookTick(ES_EventType_t TickType)
{
    ES_Event_t TickEvent;
    TickEvent.EventType  = TickType;
    TickEvent.EventParam = CurrCookDuration;
    PostToNeoPixelStripService(TickEvent);

    if (TickType != COOK_TICK_RAW)
    {   
        /* One sound per second, on the first tick at or past each whole
           second (the clock is real time, so it rarely lands exactly on
           one). Cooking starts at MIN_COOK_DURATION_MS (1000 ms), so the
           first sound is step 0 and the step never goes negative. */
        if (CurrCookDuration >= NextSoundMs)
        {
            ES_Event_t SoundEvent;
            SoundEvent.EventType  = TickType;
            SoundEvent.EventParam =
                (CurrCookDuration / SOUND_TICK_PERIOD_MS - 1) % NUM_TICK_SOUNDS;   /* 0..11 */
            PostToSoundService(SoundEvent);
            NextSoundMs = (CurrCookDuration / SOUND_TICK_PERIOD_MS + 1u) *
                          SOUND_TICK_PERIOD_MS;
        }
    }
}


/* Read the cook clock from real elapsed time and restart the tick timer.
   The clock used to add TICK_PERIOD_MS per tick, so any delay in handling a
   tick (e.g. while a cut was being made) was lost: the strip paused and the
   pizza silently cooked longer than shown. Measuring from CookStartTime
   means a late tick just catches the clock up. */
static void AdvanceCookTick(void)
{
    CurrCookDuration = (uint16_t)(ES_Timer_GetTime() - CookStartTime);
    ES_Timer_InitTimer(COOK_TICK_TIMER, TICK_PERIOD_MS);
}

/* Post NEW_PIZZA event to NeoPixelStripService (pizza ready to cook). */
static void PostNewPizza(void)
{
    ES_Event_t PizzaEvent;
    PizzaEvent.EventType  = NEW_PIZZA;
    PizzaEvent.EventParam = TargetCookTime;
    PostToNeoPixelStripService(PizzaEvent);
}


/* Post NO_PIZZA event to NeoPixelStripService. */
static void PostNoPizza(void)
{
    ES_Event_t PizzaEvent;
    PizzaEvent.EventType  = NO_PIZZA;
    PizzaEvent.EventParam = 0;
    PostToNeoPixelStripService(PizzaEvent);
}


/* Cook single LED follows the pizza actually being in the oven:
   NEW_PIZZA turns it on, NO_PIZZA turns it off. */
static void SetCookLight(bool On)
{
    ES_Event_t LightEvent;
    LightEvent.EventType  = On ? NEW_PIZZA : NO_PIZZA;
    LightEvent.EventParam = 0;
    PostToCookSingleLEDService(LightEvent);
}


/* Build and post a single event to one service. */
static void PostEvent(bool (*PostFunc)(ES_Event_t), ES_EventType_t Type,
                      uint16_t Param)
{
    ES_Event_t NewEvent;
    NewEvent.EventType  = Type;
    NewEvent.EventParam = Param;
    PostFunc(NewEvent);
}