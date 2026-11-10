/****************************************************************************
 Module
   GameDisplayService.c

 Description
   Copies the DM_Display buffer to the 4-module MAX7219 display one row per
   event, so the framework is never blocked.

   States:
     LEDM_Initializing : steps through DM_TakeInitDisplayStep() at startup
     LEDM_Idle         : waiting for UPDATE_DISPLAY
     LEDM_Updating     : one DM_TakeDisplayUpdateStep() per DM_UPDATE_STEP

   Events in:
     UPDATE_DISPLAY  - posted by GameDisplayService after it changes the buffer
     DM_INIT_STEP    - self-posted, one per init step
     DM_UPDATE_STEP  - self-posted, one per row update

   Events out:
     DISPLAY_UPDATE_COMPLETE -> GameDisplayService when a full pass finishes

   If UPDATE_DISPLAY arrives mid-update (or during init), it is remembered
   with UpdatePending and a fresh full pass runs right after the current one,
   so the newest buffer contents always make it to the display.
 ****************************************************************************/

/*----------------------------- Include Files -----------------------------*/
#include "ES_Configure.h"
#include "ES_Framework.h"
#include "GameManagerSM.h"
#include "GameDisplayService.h"
#include "LEDMatrixService.h"
#include "NeoPixelStripService.h"
#include "DM_Display.h"

/*----------------------------- Module Defines ----------------------------*/

/*---------------------------- Module Functions ---------------------------*/

/*---------------------------- Module Variables ---------------------------*/
static uint8_t          MyPriority;
static GameDisplayServiceState_t CurrentState;

/*------------------------------ Module Code ------------------------------*/

/****************************************************************************
 Function
   InitGameDisplayService
 Description
   Sets up SPI for the display and starts the non-blocking display init.
 ****************************************************************************/
bool InitGameDisplayService(uint8_t Priority)
{
  ES_Event_t ThisEvent;
    
    MyPriority = Priority;
    
    CurrentState = GDS_InitPState;
    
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
 Function
   PostToGameDisplayService
 ****************************************************************************/
bool PostToGameDisplayService(ES_Event_t ThisEvent)
{
  return ES_PostToService(MyPriority, ThisEvent);
}

/****************************************************************************
 Function
   RunGameDisplayService
 ****************************************************************************/
ES_Event_t RunGameDisplayService(ES_Event_t ThisEvent)
{
  ES_Event_t ReturnEvent;

  ReturnEvent.EventType = ES_NO_EVENT; //assume no errors

  switch (CurrentState)
  {
    case GDS_InitPState:
    {
      if (ThisEvent.EventType == ES_INIT)
      {
        CurrentState = GDS_Welcome;
      }
    }
    break;

    case GDS_Welcome:
    {
      if (ThisEvent.EventType == START_BTN_PRESS)
      {
        CurrentState = GDS_SetupGame;
      }
      else if ((ThisEvent.EventType == ES_TIMEOUT) && (ThisEvent.EventParam == SCROLL_TIMER))
      {
        //Scroll next character of WelcomeMessage
      }
    }
    break;
    
    case GDS_SetupGame:
    {
      if (ThisEvent.EventType == OVEN_READY)
      {
        CurrentState = GDS_Countdown;
      }
    }
    break;
    
    case GDS_Countdown:
    {
      if (ThisEvent.EventType == COUNTDOWN)
      {

      }
      else if (ThisEvent.EventType == GAME_START)
      {
        CurrentState = GDS_PlayGame;
      }
    }
    break;

    case GDS_PlayGame:
    {
      if (ThisEvent.EventType == UPDATE_TIME)
      {

      }
      else if (ThisEvent.EventType == UPDATE_SCORE)
      {

      }
    }
    break;

    case GDS_GameOver:
    {
      if ((ThisEvent.EventType == ES_TIMEOUT) && (ThisEvent.EventParam == SCROLL_TIMER))
      {

      }
    }
    break;

    default:
      break;
  }

  return ReturnEvent;
}

/****************************************************************************
 Function
   QueryGameDisplayService
 ****************************************************************************/
GameDisplayServiceState_t QueryGameDisplayService(void)
{
  return CurrentState;
}

/***************************************************************************
 private functions
 ***************************************************************************/