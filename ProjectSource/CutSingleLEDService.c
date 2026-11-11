/****************************************************************************
 Module
   CutSingleLEDService.c

 Notes

 History
 When           Who     What/Why
 -------------- ---     --------
****************************************************************************/

/*----------------------------- Include Files -----------------------------*/
#include "ES_Configure.h"
#include "ES_Framework.h"
#include "CutSingleLEDService.h"



/*----------------------------- Module Defines ----------------------------*/

// Use keypress to simulate events received, for debugging
// #define CUT_LED_TEST_KEYS

// Turn on debug prints for this service
// #define CUT_LED_DEBUG
 
#define CUT_LED_TRIS      TRISBbits.TRISB3    /* 0 = output */
#define CUT_LED_LAT       LATBbits.LATB3
#define CUT_LED_ANSEL     ANSELBbits.ANSB3    /* 0 = digital */
 
#define LED_ON_LEVEL      1u
#define LED_OFF_LEVEL     (1u - LED_ON_LEVEL)
 
#define BLINK_HALF_PERIOD_MS  250u    /* on 250 ms, off 250 ms = 2 Hz blink */

/*---------------------------- Module Functions ---------------------------*/
/* prototypes for private functions for this machine.They should be functions
   relevant to the behavior of this state machine
*/

static void InitCutLEDPin(void);
static void SetCutLED(bool On);


/*---------------------------- Module Variables ---------------------------*/
// everybody needs a state variable, you may need others as well.
// type of state variable should match htat of enum in header file
static CutSingleLEDServiceState_t CurrentState;

// with the introduction of Gen2, we need a module level Priority var as well
static uint8_t MyPriority;

static bool LEDState;    /* current LED level, so the blink can toggle it */

/*------------------------------ Module Code ------------------------------*/

/****************************************************************************
InitCutSingleLEDService
****************************************************************************/
bool InitCutSingleLEDService(uint8_t Priority)
{
    ES_Event_t ThisEvent;
    
    MyPriority = Priority;
    
    InitCutLEDPin();
    SetCutLED(false);           /* initial transition: switch off LED */
    
    CurrentState = CutLED_InitPState;
    
    #ifdef CUT_LED_TEST_KEYS
    DB_printf("CutSingleLEDService: Keypress to simulate events received, for debugging\r\n");
    DB_printf("q for SLICER_READY \r\n");
    DB_printf("w for FINAL_CUT_MADE \r\n");
    DB_printf("e for PIZZA_CUT_DONE \r\n");
    DB_printf("r for GAME_OVER \r\n");
    #endif  // CUT_LED_TEST_KEYS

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
PostToCutSingleLEDService
****************************************************************************/
bool PostToCutSingleLEDService(ES_Event_t ThisEvent)
{
    return ES_PostToService(MyPriority, ThisEvent);
}

/****************************************************************************
RunCutSingleLEDService
****************************************************************************/
ES_Event_t RunCutSingleLEDService(ES_Event_t ThisEvent)
{
    ES_Event_t ReturnEvent;

    ReturnEvent.EventType = ES_NO_EVENT; //assume no errors
    
    #ifdef CUT_LED_TEST_KEYS
    /* Keypress check for debugging */
    if (ThisEvent.EventType == ES_NEW_KEY)
    {
        ES_Event_t NewEventToPost;
        NewEventToPost.EventParam = 0;
 
        DB_printf("ES_NEW_KEY received with -> %c <- in CutSingleLEDService \r\n",
            (char)ThisEvent.EventParam);
 
        if (ThisEvent.EventParam == 'q')   // q for SLICER_READY
        {
            NewEventToPost.EventType = SLICER_READY;
            PostToCutSingleLEDService(NewEventToPost);
        }
        if (ThisEvent.EventParam == 'w')   // w for FINAL_CUT_MADE
        {
            NewEventToPost.EventType = FINAL_CUT_MADE;
            PostToCutSingleLEDService(NewEventToPost);
        }
        if (ThisEvent.EventParam == 'e')   // e for PIZZA_CUT_DONE
        {
            NewEventToPost.EventType = PIZZA_CUT_DONE;
            PostToCutSingleLEDService(NewEventToPost);
        }
        if (ThisEvent.EventParam == 'r')   // r for GAME_OVER
        {
            NewEventToPost.EventType = GAME_OVER;
            PostToCutSingleLEDService(NewEventToPost);
        }
        return ReturnEvent;
    }
    #endif  // CUT_LED_TEST_KEYS

    /* GAME_OVER: from any state, stop blinking and go back to CutLED_Off */
    if ((ThisEvent.EventType == GAME_OVER) && (CurrentState != CutLED_InitPState))
    {
        #ifdef CUT_LED_DEBUG
            DB_printf("CutSingleLEDService: GAME_OVER -> CutLED_Off\r\n");
        #endif
        ES_Timer_StopTimer(CUT_LED_BLINK_TIMER);
        SetCutLED(false);
        CurrentState = CutLED_Off;
        return ReturnEvent;
    }


    switch (CurrentState)
    {
        case CutLED_InitPState: //Initial Pseudo State
        {
            if (ThisEvent.EventType == ES_INIT)
            {
                #ifdef CUT_LED_DEBUG
                    DB_printf("CutSingleLEDService: state CutLED_InitPState -> CutLED_Off\r\n");
                #endif
                CurrentState = CutLED_Off; // Replace with the actual next state
            }
        }
        break;

        case CutLED_Off:
        {
            if (ThisEvent.EventType == SLICER_READY)
            {
                #ifdef CUT_LED_DEBUG
                    DB_printf("CutSingleLEDService: SLICER_READY, state CutLED_Off -> CutLED_On\r\n");
                #endif
                SetCutLED(true);
                CurrentState = CutLED_On;
            }
        }
        // Handle events for this state
        break;

        case CutLED_On:
        {
             if (ThisEvent.EventType == FINAL_CUT_MADE)
            {   
                #ifdef CUT_LED_DEBUG
                    DB_printf("CutSingleLEDService: FINAL_CUT_MADE, state CutLED_On -> CutLED_Blink\r\n");
                #endif
                SetCutLED(true);
                ES_Timer_InitTimer(CUT_LED_BLINK_TIMER, BLINK_HALF_PERIOD_MS);
                CurrentState = CutLED_Blink;
            }
        }
        break;

        case CutLED_Blink:
        {
            if (ThisEvent.EventType == PIZZA_CUT_DONE)
            {
                #ifdef CUT_LED_DEBUG
                    DB_printf("CutSingleLEDService: PIZZA_CUT_DONE, state CutLED_Blink -> CutLED_Off\r\n");
                #endif
                ES_Timer_StopTimer(CUT_LED_BLINK_TIMER);
                SetCutLED(false);
                CurrentState = CutLED_Off;
            }
            else if ((ThisEvent.EventType == ES_TIMEOUT) &&
                (ThisEvent.EventParam == CUT_LED_BLINK_TIMER))
            {
                #ifdef CUT_LED_DEBUG
                    DB_printf("CutSingleLEDService: Blinking %d to %d\r\n", LEDState, !LEDState);
                #endif
                SetCutLED(!LEDState);
                ES_Timer_InitTimer(CUT_LED_BLINK_TIMER, BLINK_HALF_PERIOD_MS);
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
CutSingleLEDServiceState_t QueryCutSingleLEDService(void)
{
    return CurrentState;
}

/***************************************************************************
 private functions
 ***************************************************************************/
static void InitCutLEDPin(void)
{
    CUT_LED_ANSEL = 0;      // digital, not analog
    CUT_LED_TRIS  = 0;      // output
}
 
static void SetCutLED(bool NewLEDState)
{
    CUT_LED_LAT = NewLEDState ? LED_ON_LEVEL : LED_OFF_LEVEL;
    LEDState = NewLEDState;
}

