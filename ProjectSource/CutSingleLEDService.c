/****************************************************************************
 Module
   CutSingleLEDService.c

 Description
   Cut LED on RB3. Lit only while the knife servo is moving: on at
   KNIFE_MOVING (knife leaves the top), off at KNIFE_STOPPED (knife is back
   at the top) or GAME_OVER. Both motion events come from KnifeSM.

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

static bool LEDState;    /* current LED level */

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
    DB_printf("q for KNIFE_MOVING\r\n");
    DB_printf("w for KNIFE_STOPPED\r\n");
    DB_printf("r for GAME_OVER\r\n");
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
 
        if (ThisEvent.EventParam == 'q')   // q for KNIFE_MOVING
        {
            NewEventToPost.EventType = KNIFE_MOVING;
            PostToCutSingleLEDService(NewEventToPost);
        }
        if (ThisEvent.EventParam == 'w')   // w for KNIFE_STOPPED
        {
            NewEventToPost.EventType = KNIFE_STOPPED;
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

    /* GAME_OVER: from any state, LED off */
    if ((ThisEvent.EventType == GAME_OVER) && (CurrentState != CutLED_InitPState))
    {
        #ifdef CUT_LED_DEBUG
            DB_printf("CutSingleLEDService: GAME_OVER -> CutLED_Off\r\n");
        #endif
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
                CurrentState = CutLED_Off;
            }
        }
        break;

        case CutLED_Off:
        {
            if (ThisEvent.EventType == KNIFE_MOVING)    // from KnifeSM
            {
                #ifdef CUT_LED_DEBUG
                    DB_printf("CutSingleLEDService: KNIFE_MOVING, state CutLED_Off -> CutLED_On\r\n");
                #endif
                SetCutLED(true);
                CurrentState = CutLED_On;
            }
        }
        break;

        case CutLED_On:
        {
            if (ThisEvent.EventType == KNIFE_STOPPED)   // from KnifeSM
            {
                #ifdef CUT_LED_DEBUG
                    DB_printf("CutSingleLEDService: KNIFE_STOPPED, state CutLED_On -> CutLED_Off\r\n");
                #endif
                SetCutLED(false);
                CurrentState = CutLED_Off;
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

