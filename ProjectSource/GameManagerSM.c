/****************************************************************************
 Module
   GameManagerSM.c

 Revision
   1.0.1

 Description
   GameManagerSM is the top-level state machine that runs the overall game flow.

 Notes

 History
 When           Who     What/Why
 -------------- ---     --------
 11/08/26 10:20  bp      Initial commit and base structure of the game manager state machine
****************************************************************************/

/*----------------------------- Include Files -----------------------------*/
#include "ES_Configure.h"
#include "ES_Framework.h"
#include "GameManagerSM.h"

// Modules (FSM) that GameManagerSM posts events to
#include "OvenSM.h"
#include "SlicerSM.h"
#include "KnifeSM.h"

// Modules (Services) that GameMangerSM posts events to 
#include "NeoPixelStripService.h"
#include "GameDisplayService.h"
#include "SoundService.h"

/*----------------------------- Module Defines ----------------------------*/
// Time-related defines
#define ONE_SEC            1000            // ms
#define GAME_LENGTH_SEC    60              // s
#define COUNTDOWN_SEC      3               // s
#define INACTIVITY_TIME    (20 * ONE_SEC)  // ms
#define GAMEOVER_HOLD_TIME (10 * ONE_SEC)  // ms
 
/*---------------------------- Module Functions ---------------------------*/
/* prototypes for private functions for this machine.They should be functions
   relevant to the behavior of this state machine
*/


/*---------------------------- Module Variables ---------------------------*/
static GameManagerSMState_t CurrentState;
static uint8_t MyPriority;
static uint8_t CountdownTime = COUNTDOWN_SEC;

/*------------------------------ Module Code ------------------------------*/

/****************************************************************************
InitGameManagerSM
****************************************************************************/
bool InitGameManagerSM(uint8_t Priority)
{
    ES_Event_t ThisEvent;
    
    MyPriority = Priority;
    
    CurrentState = InitPState;
    
    clrScrn();
    puts("\rStarting ME218a-CHEF-Project \r");
    DB_printf( "compiled at %s on %s\n", __TIME__, __DATE__);
    DB_printf( "This debug line is in GameManagerSM\r\n\n");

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
PostToGameManagerSM
****************************************************************************/
bool PostToGameManagerSM(ES_Event_t ThisEvent)
{
    return ES_PostToService(MyPriority, ThisEvent);
}

/****************************************************************************
RunGameManagerSM
****************************************************************************/
ES_Event_t RunGameManagerSM(ES_Event_t ThisEvent)
{
    ES_Event_t ReturnEvent;

    ReturnEvent.EventType = ES_NO_EVENT; //assume no errors

    if (ThisEvent.EventType == ES_NEW_KEY) // keypress for debugging
    {   
        DB_printf("ES_NEW_KEY received with -> %c <- in GameManagerSM\r\n",
            (char)ThisEvent.EventParam);   
    }

    switch (CurrentState)
    {
        case InitPState: //Initial Pseudo State
        {
            if (ThisEvent.EventType == ES_INIT)
            {
                CurrentState = Welcome; 
            }
        }
        break;

        case Welcome: // Wait for Start Button press
        {
            if (ThisEvent.EventType == START_BTN_PRESS)
            {
                CurrentState = SetupGame;
            }
        }
        break;

        case SetupGame: // Make sure oven is ready (pan is out)
        {
            if (ThisEvent.EventType == OVEN_READY) // Transition condition after oven is ready (Pan is pulled out)
            {
                CurrentState = Countdown;
            }
            else if ((ThisEvent.EventType == ES_TIMEOUT) && (ThisEvent.EventParam == INACTIVITY_TIMER)) // Timeout condition after Start Button was pressed
            {
                
                CurrentState = Welcome;
            }
        }
        break;

        case Countdown: // 3 - 2 - 1 Start
        {
            if ((ThisEvent.EventType == ES_TIMEOUT) && (ThisEvent.EventParam == COUNTDOWN_TIMER))
            {
                CountdownTime-=1;
                if (CountdownTime > 0)
                {
                    //Post to Display the message + countdown number
                }
                else
                {
                    CurrentState = PlayGame;
                }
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
GameManagerSMState_t QueryGameManagerSM(void)
{
    return CurrentState;
}

/***************************************************************************
 private functions (helper functions)
 ***************************************************************************/


/***************************************************************************
 private functions (transition functions)
 ***************************************************************************/
    