/****************************************************************************
 Module
   CookSingleLEDService.c

 Notes

 History
 When           Who     What/Why
 -------------- ---     --------
****************************************************************************/

/*----------------------------- Include Files -----------------------------*/
#include "ES_Configure.h"
#include "ES_Framework.h"
#include "CookSingleLEDService.h"



/*----------------------------- Module Defines ----------------------------*/

// Use keypress to simulate events received, for debugging
// #define COOK_LED_TEST_KEYS
// #define COOK_LED_DEBUG


#define COOK_LED_TRIS     TRISAbits.TRISA3    /* 0 = output */
#define COOK_LED_LAT      LATAbits.LATA3

#define LED_ON_LEVEL      1u
#define LED_OFF_LEVEL     (1u - LED_ON_LEVEL)

/*---------------------------- Module Functions ---------------------------*/
/* prototypes for private functions for this machine.They should be functions
   relevant to the behavior of this state machine
*/
static void InitCookLEDPin(void);
static void SetCookLED(bool On);

/*---------------------------- Module Variables ---------------------------*/
// everybody needs a state variable, you may need others as well.
// type of state variable should match htat of enum in header file
static CookSingleLEDServiceState_t CurrentState;

// with the introduction of Gen2, we need a module level Priority var as well
static uint8_t MyPriority;



/*------------------------------ Module Code ------------------------------*/

/****************************************************************************
InitCookSingleLEDService
****************************************************************************/
bool InitCookSingleLEDService(uint8_t Priority)
{
    ES_Event_t ThisEvent;
    
    MyPriority = Priority;
    
    CurrentState = CookLED_InitPState;

    InitCookLEDPin();
    SetCookLED(false);  // start with LED off

     #ifdef COOK_LED_TEST_KEYS
    DB_printf("CookSingleLEDService: Keypress to simulate events received, for debugging\r\n");
    DB_printf("z for NEW_PIZZA \r\n");
    DB_printf("x for NO_PIZZA \r\n");
    DB_printf("c for GAME_OVER \r\n");
    #endif  // COOK_LED_TEST_KEYS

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
PostToCookSingleLEDService
****************************************************************************/
bool PostToCookSingleLEDService(ES_Event_t ThisEvent)
{
    return ES_PostToService(MyPriority, ThisEvent);
}

/****************************************************************************
RunCookSingleLEDService
****************************************************************************/
ES_Event_t RunCookSingleLEDService(ES_Event_t ThisEvent)
{
    ES_Event_t ReturnEvent;

    ReturnEvent.EventType = ES_NO_EVENT; //assume no errors

    ES_Event_t NewEventToPost;

    #ifdef COOK_LED_TEST_KEYS
    /* Keypress check for debugging */
    if (ThisEvent.EventType == ES_NEW_KEY)
    {   
        DB_printf("ES_NEW_KEY received with -> %c <- in CookSingleLEDService \r\n",
            (char)ThisEvent.EventParam);   

        if (ThisEvent.EventParam == 'z')   // z for NEW_PIZZA
        {   
            NewEventToPost.EventType = NEW_PIZZA;
            PostToCookSingleLEDService(NewEventToPost);
        }
        if(ThisEvent.EventParam == 'x')   // x for NO_PIZZA
        {   
            NewEventToPost.EventType = NO_PIZZA;
            PostToCookSingleLEDService(NewEventToPost);
        }
        if(ThisEvent.EventParam == 'c')   // c for GAME_OVER
        {   
            NewEventToPost.EventType = GAME_OVER;
            PostToCookSingleLEDService(NewEventToPost);
        }
    return ReturnEvent;
    }
    #endif  // COOK_LED_TEST_KEYS


    /* GAME_OVER: from any state, stop everything and go back to CookLED_Off */
    if ((ThisEvent.EventType == GAME_OVER) && (CurrentState != CookLED_InitPState))
    {   
        #ifdef COOK_LED_DEBUG
        DB_printf("CookSingleLEDService: GAME_OVER, state unknown -> CookLED_Off\r\n");
        #endif
        SetCookLED(false);
        CurrentState = CookLED_Off;
        return ReturnEvent;
    }


    switch (CurrentState)
    {
        case CookLED_InitPState: //Initial Pseudo State
        {
            if (ThisEvent.EventType == ES_INIT)
            {
                #ifdef COOK_LED_DEBUG
                DB_printf("CookSingleLEDService: state CookLED_InitPState -> CookLED_Off\r\n");
                #endif
                CurrentState = CookLED_Off; // Replace with the actual next state
            }
        }
        break;

        case CookLED_Off:
        {
            if (ThisEvent.EventType == NEW_PIZZA)
            {   
                #ifdef COOK_LED_DEBUG
                DB_printf("CookSingleLEDService: NEW_PIZZA, state CookLED_Off -> CookLED_On\r\n");
                #endif
                SetCookLED(true);
                CurrentState = CookLED_On;
            }
        }
        // Handle events for this state
        break;

        case CookLED_On:
        {
            if ((ThisEvent.EventType == NO_PIZZA))
            {
                #ifdef COOK_LED_DEBUG
                DB_printf("CookSingleLEDService: NO_PIZZA, state CookLED_On -> CookLED_Off\r\n");
                #endif
                SetCookLED(false);
                CurrentState = CookLED_Off;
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
CookSingleLEDServiceState_t QueryCookSingleLEDService(void)
{
    return CurrentState;
}

/***************************************************************************
 private functions
 ***************************************************************************/

 static void InitCookLEDPin(void)
{
    COOK_LED_TRIS = 0;      // output 
}

static void SetCookLED(bool On)
{
    COOK_LED_LAT = On ? LED_ON_LEVEL : LED_OFF_LEVEL; 
}