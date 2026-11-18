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
#include <xc.h>
#include <stdlib.h>

#include "ES_Configure.h"
#include "ES_Framework.h"
#include "SlicerSM.h"

#include "PIC32_AD_Lib.h"
#include "bitdefs.h"
#include "dbprintf.h"

#include "EventCheckers.h"
#include "NeoPixelStripService.h"
#include "CutSingleLEDService.h"
#include "KnifeSM.h"
#include "GameManagerSM.h"


/*----------------------------- Module Defines ----------------------------*/
// Use keypress to simulate events received, for debugging
// #define SLICER_TEST_KEYS
// #define SLICER_DEBUG

// Prints every CUT_PAN_MOVED angle to the terminal
#define PAN_ANGLE_DEBUG

#ifdef PAN_ANGLE_DEBUG
#define PAN_DEBUG_PERIOD_MS 1000
#define PAN_ANGLE_AN_MASK  BIT12HI   
#endif

#define MIN_CUTS            2
#define MAX_CUTS            4
#define NUM_CUT_OPTIONS     (MAX_CUTS - MIN_CUTS + 1)   
#define FINAL_CUT_HOLD_MS   3000      // hold after final cut, no pizza waiting
#define NEXT_CUT_WAIT_MS    1500      // hold after final cut, next pizza waiting
                                      // (matches WAIT_NEW_PIZZA_MS in OvenSM)
 
#define ADC_FULL_SCALE      1024u     // 10-bit ADC
#define FULL_TURN_TENTHS    3600u
#define HALF_TURN_TENTHS    1800u     // a cut line repeats every 180 deg
 
#define MAX_CUT_SCORE       750u      // 8 x (500 cook + 750 cut) = 10000 theoretical max
 
#define GAP_TOLERANCE_TENTHS 60u      // account for error in Mag Angle Sensor


/*---------------------------- Module Functions ---------------------------*/
/* prototypes for private functions for this machine.They should be functions
   relevant to the behavior of this state machine*/

static void     ClearCutAngles(void);
static void     PrepareToCutNewPizza(void);
static void     PostSlicerReady(void);
static void     RefillCutBag(void);
static uint8_t  NextTargetCuts(void);
static void     SaveCutAngle(void);
static uint16_t CountsToTenths(uint16_t Counts);
static uint16_t CalculateCutScore(void);
static void     MakeFinalCut(ES_EventType_t CutCountEvent);
static void     PostEvent(bool (*PostFunc)(ES_Event_t),
                          ES_EventType_t Type, uint16_t Param);


/*---------------------------- Module Variables ---------------------------*/
// everybody needs a state variable, you may need others as well.
// type of state variable should match htat of enum in header file
static SlicerSMState_t CurrentState;

// with the introduction of Gen2, we need a module level Priority var as well
static uint8_t MyPriority;

static uint8_t  CookedNotCutCount;          // pizzas cooked but not yet cut
static uint8_t  TargetCuts;                 // 2, 3 or 4 for current pizza
static uint8_t  CutBag[NUM_CUT_OPTIONS];    // shuffled 2, 3, 4
static uint8_t  CutBagIndex;                // next entry to hand out
static uint8_t  NumCuts;                    // cuts made on current pizza
static uint16_t CutAngleArray[MAX_CUTS];    // tenths of a degree
static uint16_t FinalCutTime;               // ES time of the last final cut


/*------------------------------ Module Code ------------------------------*/

/****************************************************************************
InitSlicerSM
****************************************************************************/
bool InitSlicerSM(uint8_t Priority)
{
    ES_Event_t ThisEvent;
    
    MyPriority = Priority;
    
    CurrentState = SlicerInitPState;

    #ifdef SLICER_TEST_KEYS
    DB_printf("SlicerSM: Keypress to simulate events received, for debugging\r\n");
    DB_printf("c for GAME_START \r\n");
    DB_printf("v for GAME_OVER \r\n");
    DB_printf("n for NEW_PIZZA_COOKED \r\n");
    DB_printf("h for CUT_COMPLETE \r\n");
    #endif 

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

        // Get pan angle from CUT_PAN_MOVED event
        if (ThisEvent.EventType == CUT_PAN_MOVED)
        {
            // counts 0..1023 -> tenths of a degree 0..3596
            static uint16_t LastPrintTime = 0;
            uint16_t Now = ES_Timer_GetTime();
            if ((uint16_t)(Now - LastPrintTime) >= PAN_DEBUG_PERIOD_MS)
            {
                uint16_t Tenths = CountsToTenths(ThisEvent.EventParam);
                DB_printf("slc %u.%u deg\r\n",
                        Tenths / 10, Tenths % 10);
                LastPrintTime = Now;
            }
        }
    #endif

    #ifdef SLICER_TEST_KEYS
    ES_Event_t NewEventToPost;
    if (ThisEvent.EventType == ES_NEW_KEY)
    {   
        DB_printf("ES_NEW_KEY received with -> %c <- in SlicerSM\r\n",
            (char)ThisEvent.EventParam);   

        NewEventToPost.EventType  = ES_NO_EVENT;   // stays this if key unused

        switch (ThisEvent.EventParam)
        {           
            case 'c': NewEventToPost.EventType = GAME_START;   break;
            case 'v': NewEventToPost.EventType = GAME_OVER;    break;
            case 'n': NewEventToPost.EventType = NEW_PIZZA_COOKED; break;
            case 'h': NewEventToPost.EventType = CUT_COMPLETE; break;
            default:                                           break;
        }

        if (NewEventToPost.EventType != ES_NO_EVENT)
        {
            PostToSlicerSM(NewEventToPost);
        }
        return ReturnEvent;
    }
    #endif  // SLICER_SM_TEST_KEYS


    /*---------------- Top-level transitions (from all states) -----------------*/
    if (ThisEvent.EventType == GAME_OVER)       // from GameManagerSM
    {
        #ifdef SLICER_DEBUG 
        DB_printf("SlicerSM: GAME_OVER\r\n");
        #endif
        ES_Timer_StopTimer(FINAL_CUT_HOLD_TIMER);
        CurrentState = SlicerIdle;
        return ReturnEvent;
    }
 
    if (ThisEvent.EventType == NEW_PIZZA_COOKED)
    {
        CookedNotCutCount++;
        #ifdef SLICER_DEBUG
        DB_printf("SlicerSM: NEW_PIZZA_COOKED, CookedNotCutCount = %u\r\n", CookedNotCutCount);
        #endif
        // fall through so SlicerIdle can also react to it
    }

    /*---------------------------- State machine ----------------------------*/
    switch (CurrentState)
    {
        case SlicerInitPState: //Initial Pseudo State
        {
            if (ThisEvent.EventType == ES_INIT)
            {
                #ifdef SLICER_DEBUG
                DB_printf("SlicerSM: state SlicerInitPState -> SlicerIdle\r\n");
                #endif
                CurrentState = SlicerIdle; 
            }
        }
        break;

        case SlicerIdle:
        {
            switch (ThisEvent.EventType)
            {
                case GAME_START:
                {
                    #ifdef SLICER_DEBUG 
                    DB_printf("SlicerSM: GAME_START, state SlicerIdle -> SlicerPrepare\r\n");
                    #endif
                    CookedNotCutCount = 0;
                    srand(ES_Timer_GetTime());  // vary TargetCuts per game
                    CutBagIndex = NUM_CUT_OPTIONS;  
                }
                break;
 
                case NEW_PIZZA_COOKED:          // from OvenSM
                {
                    #ifdef SLICER_DEBUG
                    DB_printf("SlicerSM: NEW_PIZZA_COOKED, state SlicerIdle -> SlicerPrepare\r\n");
                    #endif
                    PostEvent(PostToSlicerSM, NEW_PIZZA_TO_CUT, 0);
                    CurrentState = SlicerPrepare;
                }
                break;
 
                default:
                    break;
            }
        }
        break;

        case SlicerPrepare:
        {
             if (ThisEvent.EventType == NEW_PIZZA_TO_CUT)
            {   
                #ifdef SLICER_DEBUG
                DB_printf("SlicerSM: NEW_PIZZA_TO_CUT, state SlicerPrepare -> NoCut\r\n");
                #endif
                PrepareToCutNewPizza();
                PostSlicerReady();
                CurrentState = NoCut;
            }
        }
        break;

        case NoCut:
        {
             if (ThisEvent.EventType == CUT_COMPLETE)
            {
                #ifdef SLICER_DEBUG
                DB_printf("SlicerSM: CUT_COMPLETE, state NoCut -> OneCut\r\n");
                #endif
                SaveCutAngle();
                PostEvent(PostToNeoPixelStripService, ONE_CUT, 0);
                CurrentState = OneCut;
            }
        }
        break;
        

        case OneCut:
        {
            if (ThisEvent.EventType == CUT_COMPLETE)
            {
                SaveCutAngle();
                if (TargetCuts == 2)
                { 
                    #ifdef SLICER_DEBUG
                    DB_printf("SlicerSM: CUT_COMPLETE, state OneCut -> FinalCut\r\n");
                    #endif
                    MakeFinalCut(TWO_CUT);
                    CurrentState = FinalCut;
                }
                else // TargetCuts == 3 or 4
                {
                    #ifdef SLICER_DEBUG
                    DB_printf("SlicerSM: CUT_COMPLETE, state OneCut -> TwoCut\r\n");
                    #endif
                    PostEvent(PostToNeoPixelStripService, TWO_CUT, 0);
                    CurrentState = TwoCut;
                }
            }
        }
        break;

        case TwoCut:
        {
            if (ThisEvent.EventType == CUT_COMPLETE)
            {
                SaveCutAngle();
                if (TargetCuts == 3)
                {
                    #ifdef SLICER_DEBUG
                    DB_printf("SlicerSM: CUT_COMPLETE, state TwoCut -> FinalCut\r\n");
                    #endif
                    MakeFinalCut(THREE_CUT);
                    CurrentState = FinalCut;
                }
                else // TargetCuts == 4
                {
                    #ifdef SLICER_DEBUG
                    DB_printf("SlicerSM: CUT_COMPLETE, state TwoCut -> ThreeCut\r\n");
                    #endif
                    PostEvent(PostToNeoPixelStripService, THREE_CUT, 0);
                    CurrentState = ThreeCut;
                }
            }
        }
        break;

        case ThreeCut:
        {
            if (ThisEvent.EventType == CUT_COMPLETE)
            {
                SaveCutAngle();
                #ifdef SLICER_DEBUG
                DB_printf("SlicerSM: CUT_COMPLETE, state ThreeCut -> FinalCut\r\n");
                #endif
                MakeFinalCut(FOUR_CUT);
                CurrentState = FinalCut;
            }
        }
        break;

        case FinalCut:
        {
            if ((ThisEvent.EventType == ES_TIMEOUT) &&
                (ThisEvent.EventParam == FINAL_CUT_HOLD_TIMER))
            {
                PostEvent(PostToCutSingleLEDService,  PIZZA_CUT_DONE, 0); // LED off
                PostEvent(PostToNeoPixelStripService, PIZZA_CUT_DONE, 0); // LEDs off
 
                if (CookedNotCutCount > 0)    // Cooked pizzas waiting to be cut, go straight to next pizza
                {
                    #ifdef SLICER_DEBUG
                    DB_printf("SlicerSM: FINAL_CUT_HOLD_TIMER, state FinalCut -> SlicerPrepare\r\n");
                    #endif
                    PostEvent(PostToSlicerSM, NEW_PIZZA_TO_CUT, 0);
                    CurrentState = SlicerPrepare;
                }
                else
                {
                    #ifdef SLICER_DEBUG
                    DB_printf("SlicerSM: FINAL_CUT_HOLD_TIMER, state FinalCut -> SlicerIdle\r\n");
                    #endif
                    CurrentState = SlicerIdle;
                }
            }
            else if ((ThisEvent.EventType == NEW_PIZZA_COOKED) &&
                     (CookedNotCutCount == 1))
            {
                /* First pizza to arrive during a long (no pizza waiting) hold:
                   shorten it so the next pizza is ready NEXT_CUT_WAIT_MS after
                   the final cut, or right away if that time has passed. */
                uint16_t Elapsed = (uint16_t)(ES_Timer_GetTime() - FinalCutTime);
                ES_Timer_InitTimer(FINAL_CUT_HOLD_TIMER,
                                   (Elapsed >= NEXT_CUT_WAIT_MS) ? 1
                                       : (NEXT_CUT_WAIT_MS - Elapsed));
                #ifdef SLICER_DEBUG
                DB_printf("SlicerSM: NEW_PIZZA_COOKED during hold, shortening hold\r\n");
                #endif
            }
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

/* Clear CutAngleArray and NumCuts */
static void ClearCutAngles(void)
{
    uint8_t i;
    for (i = 0; i < MAX_CUTS; i++)
    {
        CutAngleArray[i] = 0;
    }
    NumCuts = 0;
}

/*
 Start a new pizza: clear the old cut angles, take the next target cut
 count (2, 3 or 4) from the bag,
 and take this pizza off the cooked-but-not-cut count.
*/
static void PrepareToCutNewPizza(void)
{
    ClearCutAngles();
    TargetCuts = NextTargetCuts();
 
    if (CookedNotCutCount > 0)
    {
        CookedNotCutCount--;
    }
    #ifdef SLICER_DEBUG
    DB_printf("CookedNotCutCount = %u\r\n", CookedNotCutCount);
    #endif
}


/*
 "Shuffle bag" for TargetCuts: every group of 3 pizzas gets one each of
 2, 3 and 4 cuts in random order. The first entry of a new bag is swapped 
 if it matches the last pizza, so the same count never comes up twice in a row.
*/
static void RefillCutBag(void)
{
    uint8_t i, j, Temp;
 
    for (i = 0; i < NUM_CUT_OPTIONS; i++)
    {
        CutBag[i] = MIN_CUTS + i;
    }
 
    // Fisher-Yates shuffle
    for (i = NUM_CUT_OPTIONS - 1; i > 0; i--)
    {
        j = (uint8_t)(rand() % (i + 1));
        Temp = CutBag[i];
        CutBag[i] = CutBag[j];
        CutBag[j] = Temp;
    }
 
    // no back-to-back repeat across bags
    if (CutBag[0] == TargetCuts)
    {
        Temp = CutBag[0];
        CutBag[0] = CutBag[1];
        CutBag[1] = Temp;
    }
 
    CutBagIndex = 0;
}
 
/* Get the next target cut count from the bag */
static uint8_t NextTargetCuts(void)
{
    if (CutBagIndex >= NUM_CUT_OPTIONS)
    {
        RefillCutBag();
    }
    return CutBag[CutBagIndex++];
}

/* Save the current pan angle (from EventCheckers) in CutAngleArray */
static void SaveCutAngle(void)
{
    if (NumCuts < MAX_CUTS)
    {
        CutAngleArray[NumCuts] = CountsToTenths(QueryPanAngle());
        NumCuts++;
    }
}
 
/* Convert AS5600 counts 0..1023 -> tenths of a degree 0..3596 */
static uint16_t CountsToTenths(uint16_t Counts)
{
    return (uint16_t)(((uint32_t)Counts * FULL_TURN_TENTHS) / ADC_FULL_SCALE);
}


/*
 Common actions on the last cut of a pizza:
   - tell the strip how many cuts were made
   - blink the cut LED
   - score the cuts and send FINAL_CUT_MADE + score to GameManagerSM
   - start the hold timer: 1.5 s if another cooked pizza is waiting to be
     cut, otherwise 3 s
*/
static void MakeFinalCut(ES_EventType_t CutCountEvent)
{
    uint16_t CutScore;
 
    PostEvent(PostToNeoPixelStripService, CutCountEvent, 0);
    PostEvent(PostToCutSingleLEDService,  FINAL_CUT_MADE, 0); // blink LED
 
    CutScore = CalculateCutScore();
    #ifdef SLICER_DEBUG
    DB_printf("SlicerSM: Posting CutScore = %u to GameManagerSM\r\n", CutScore);
    #endif

#ifdef PAN_ANGLE_DEBUG
    DB_printf("slc score %u\r\n", CutScore);
#endif
    PostEvent(PostToGameManagerSM, FINAL_CUT_MADE, CutScore);
 
    FinalCutTime = ES_Timer_GetTime();
    ES_Timer_InitTimer(FINAL_CUT_HOLD_TIMER,
                       (CookedNotCutCount > 0) ? NEXT_CUT_WAIT_MS : FINAL_CUT_HOLD_MS);
}



/*
 Score 0..MAX_CUT_SCORE for how evenly the cuts divide the pizza.
 
 Each cut is a line through the center, so fold angles into 0..180 deg,
 sort them, and look at the N gaps between neighbouring lines (the last
 gap wraps around 180). Perfect spacing is 180/N deg per gap.
 
 Each gap's error has GAP_TOLERANCE_TENTHS taken off (floored at 0) to
 absorb sensor noise. The score drops linearly with the total remaining
 error; the worst case (all cuts on the same line) scores 0.
*/
static uint16_t CalculateCutScore(void)
{
    uint16_t Lines[MAX_CUTS];
    uint16_t Key;
    uint16_t Ideal;
    uint16_t Gap;
    uint16_t GapError;
    uint32_t TotalError = 0;
    uint32_t MaxError;
    uint8_t  i, j;
 
    if (NumCuts < 2)
    {
        return 0;
    }
 
    for (i = 0; i < NumCuts; i++)
    {
        Lines[i] = CutAngleArray[i] % HALF_TURN_TENTHS;
    }
 
    // insertion sort (at most 4 entries)
    for (i = 1; i < NumCuts; i++)
    {
        Key = Lines[i];
        j = i;
        while ((j > 0) && (Lines[j - 1] > Key))
        {
            Lines[j] = Lines[j - 1];
            j--;
        }
        Lines[j] = Key;
    }
 
    Ideal = HALF_TURN_TENTHS / NumCuts;
 
    for (i = 0; i < NumCuts; i++)
    {
        if (i < (NumCuts - 1))
        {
            Gap = Lines[i + 1] - Lines[i];
        }
        else
        {
            Gap = HALF_TURN_TENTHS - Lines[i] + Lines[0]; // wrap-around gap
        }
        GapError = (Gap > Ideal) ? (Gap - Ideal) : (Ideal - Gap);
        if (GapError > GAP_TOLERANCE_TENTHS)
        {
            TotalError += GapError - GAP_TOLERANCE_TENTHS;
        }
    }
 
    // worst case error with the tolerance band removed from every gap
    MaxError = 2u * (HALF_TURN_TENTHS - Ideal) -
               (uint32_t)NumCuts * GAP_TOLERANCE_TENTHS;
    if (TotalError >= MaxError)
    {
        return 0;
    }
    return (uint16_t)(MAX_CUT_SCORE - (TotalError * MAX_CUT_SCORE) / MaxError);
}

/* Post SLICER_READY event to NeoPixelStripService, 
   CutSingleLEDService  and KnifeSM */
static void PostSlicerReady(void)
{
    PostEvent(PostToNeoPixelStripService, SLICER_READY, TargetCuts);
    PostEvent(PostToCutSingleLEDService,  SLICER_READY, 0);
    PostEvent(PostToKnifeSM,              SLICER_READY, 0);
}

 
/* Build and post event in one line */
static void PostEvent(bool (*PostFunc)(ES_Event_t),
                      ES_EventType_t Type, uint16_t Param)
{
    ES_Event_t NewEvent;
    NewEvent.EventType  = Type;
    NewEvent.EventParam = Param;
    PostFunc(NewEvent);
}
