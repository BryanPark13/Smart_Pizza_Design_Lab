/****************************************************************************
 Module
   LEDMatrixService.c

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
#include "LEDMatrixService.h"
#include "DM_Display.h"
#include "PIC32_SPI_HAL.h"
#include "GameDisplayService.h"

/*----------------------------- Module Defines ----------------------------*/

/*---------------------------- Module Functions ---------------------------*/
static void InitDisplaySPI(void);
static void PostSelf(ES_EventType_t EventType);
static void StartUpdatePass(void);
static void FinishUpdatePass(void);

/*---------------------------- Module Variables ---------------------------*/
static uint8_t          MyPriority;
static LEDMatrixState_t CurrentState;
static bool             UpdatePending;

/*------------------------------ Module Code ------------------------------*/

/****************************************************************************
 Function
   InitLEDMatrixService
 Description
   Sets up SPI for the display and starts the non-blocking display init.
 ****************************************************************************/
bool InitLEDMatrixService(uint8_t Priority)
{
  ES_Event_t ThisEvent;

  MyPriority    = Priority;
  UpdatePending = false;

  InitDisplaySPI();

  CurrentState        = LEDM_Initializing;
  ThisEvent.EventType = ES_INIT;
  ThisEvent.EventParam = 0;
  return ES_PostToService(MyPriority, ThisEvent);
}

/****************************************************************************
 Function
   PostToLEDMatrixService
 ****************************************************************************/
bool PostToLEDMatrixService(ES_Event_t ThisEvent)
{
  return ES_PostToService(MyPriority, ThisEvent);
}

/****************************************************************************
 Function
   RunLEDMatrixService
 ****************************************************************************/
ES_Event_t RunLEDMatrixService(ES_Event_t ThisEvent)
{
  ES_Event_t ReturnEvent;
  ReturnEvent.EventType  = ES_NO_EVENT;
  ReturnEvent.EventParam = 0;

  switch (CurrentState)
  {
    case LEDM_Initializing:
    {
      if ((ThisEvent.EventType == ES_INIT) ||
          (ThisEvent.EventType == DM_INIT_STEP))
      {
        if (true == DM_TakeInitDisplayStep())
        {
          // Init finished; display is blank and out of shutdown
          CurrentState = LEDM_Idle;
          if (UpdatePending)
          {
            UpdatePending = false;
            StartUpdatePass();
          }
        }
        else
        {
          PostSelf(DM_INIT_STEP);   // more init steps to take
        }
      }
      else if (ThisEvent.EventType == UPDATE_DISPLAY)
      {
        // Someone wrote to the buffer before init finished; do it after
        UpdatePending = true;
      }
    }
    break;

    case LEDM_Idle:
    {
      if (ThisEvent.EventType == UPDATE_DISPLAY)
      {
        StartUpdatePass();
      }
    }
    break;

    case LEDM_Updating:
    {
      if (ThisEvent.EventType == DM_UPDATE_STEP)
      {
        if (true == DM_TakeDisplayUpdateStep())
        {
          FinishUpdatePass();       // all 8 rows sent
        }
        else
        {
          PostSelf(DM_UPDATE_STEP); // more rows to send
        }
      }
      else if (ThisEvent.EventType == UPDATE_DISPLAY)
      {
        // Buffer changed mid-pass; run another full pass when this one ends
        UpdatePending = true;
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
   QueryLEDMatrixService
 ****************************************************************************/
LEDMatrixState_t QueryLEDMatrixService(void)
{
  return CurrentState;
}

/***************************************************************************
 private functions
 ***************************************************************************/

static void StartUpdatePass(void)
{
  CurrentState = LEDM_Updating;
  PostSelf(DM_UPDATE_STEP);
}

static void FinishUpdatePass(void)
{
  if (UpdatePending)
  {
    // Newer buffer contents are waiting: send a fresh full pass
    UpdatePending = false;
    PostSelf(DM_UPDATE_STEP);     // stay in LEDM_Updating
  }
  else
  {
    ES_Event_t DoneEvent;

    CurrentState         = LEDM_Idle;
    DoneEvent.EventType  = DISPLAY_UPDATE_COMPLETE;
    DoneEvent.EventParam = 0;
    PostToGameDisplayService(DoneEvent);
  }
}

static void PostSelf(ES_EventType_t EventType)
{
  ES_Event_t NewEvent;
  NewEvent.EventType  = EventType;
  NewEvent.EventParam = 0;
  ES_PostToService(MyPriority, NewEvent);
}

static void InitDisplaySPI(void)
{
  /* TODO: Paste the same PIC32_SPI_HAL setup calls you used in Lab 3
     Part 1.3 / Part 2 here (SPI1, leader mode, 16-bit transfers, the bit
     time you validated on the logic analyzer, clock idle state / active edge
     for the MAX7219, SS and SDO mapped to your display pins, then enable).
     The DM_Display HAL assumes SPI is already running before the first
     DM_TakeInitDisplayStep() call, which happens right after this. */
}