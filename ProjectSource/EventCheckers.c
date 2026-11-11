/****************************************************************************
 Module
   EventCheckers.c

 Revision
   1.0.1

 Description
   This is the sample for writing event checkers along with the event
   checkers used in the basic framework test harness.

 Notes
   Note the use of static variables in sample event checker to detect
   ONLY transitions.

 History
 When           Who     What/Why
 -------------- ---     --------
 08/06/13 13:36 jec     initial version
****************************************************************************/

// this will pull in the symbolic definitions for events, which we will want
// to post in response to detecting events
#include "ES_Configure.h"
// This gets us the prototype for ES_PostAll
#include "ES_Framework.h"
// this will get us the structure definition for events, which we will need
// in order to post events in response to detecting events
#include "ES_Events.h"
// if you want to use distribution lists then you need those function
// definitions too.
#include "ES_PostList.h"
// This include will pull in all of the headers from the service modules
// providing the prototypes for all of the post functions
#include "ES_ServiceHeaders.h"
// this test harness for the framework references the serial routines that
// are defined in ES_Port.c
#include "ES_Port.h"
// include our own prototypes to insure consistency between header &
// actual functionsdefinition
#include "EventCheckers.h"
#include "PIC32_AD_Lib.h"   // AS5600 analog angle (ADC set up in InitSlicerSM)

/*----------------------------- Module Defines ----------------------------*/
#define PAN_ANGLE_DEADBAND  6       // ADC counts (~2 deg) before it counts as a move
#define ADC_FULL_TURN       1024    // 10-bit ADC = 360 deg

// This is the event checking function sample. It is not intended to be
// included in the module. It is only here as a sample to guide you in writing
// your own event checkers
#if 0
/****************************************************************************
 Function
   Check4Lock
 Parameters
   None
 Returns
   bool: true if a new event was detected
 Description
   Sample event checker grabbed from the simple lock state machine example
 Notes
   will not compile, sample only
 Author
   J. Edward Carryer, 08/06/13, 13:48
****************************************************************************/
bool Check4Lock(void)
{
  static uint8_t  LastPinState = 0;
  uint8_t         CurrentPinState;
  bool            ReturnVal = false;

  CurrentPinState = LOCK_PIN;
  // check for pin high AND different from last time
  // do the check for difference first so that you don't bother with a test
  // of a port/variable that is not going to matter, since it hasn't changed
  if ((CurrentPinState != LastPinState) &&
      (CurrentPinState == LOCK_PIN_HI)) // event detected, so post detected event
  {
    ES_Event ThisEvent;
    ThisEvent.EventType   = ES_LOCK;
    ThisEvent.EventParam  = 1;
    // this could be any of the service post functions, ES_PostListx or
    // ES_PostAll functions
    ES_PostAll(ThisEvent);
    ReturnVal = true;
  }
  LastPinState = CurrentPinState; // update the state for next time

  return ReturnVal;
}

#endif

/****************************************************************************
 Function
   Check4Keystroke
 Parameters
   None
 Returns
   bool: true if a new key was detected & posted
 Description
   checks to see if a new key from the keyboard is detected and, if so,
   retrieves the key and posts an ES_NewKey event to TestHarnessService0
 Notes
   The functions that actually check the serial hardware for characters
   and retrieve them are assumed to be in ES_Port.c
   Since we always retrieve the keystroke when we detect it, thus clearing the
   hardware flag that indicates that a new key is ready this event checker
   will only generate events on the arrival of new characters, even though we
   do not internally keep track of the last keystroke that we retrieved.
 Author
   J. Edward Carryer, 08/06/13, 13:48
****************************************************************************/
bool Check4Keystroke(void)
{
  if (IsNewKeyReady())   // new key waiting?
  {
    ES_Event_t ThisEvent;
    ThisEvent.EventType   = ES_NEW_KEY;
    ThisEvent.EventParam  = GetNewKey();
    ES_PostAll(ThisEvent);
    return true;
  }
  return false;
}


/****************************************************************************
 Function
   Check4PanAngle
 Parameters
   None
 Returns
   bool: true if the pan moved more than the deadband and an event was posted
 Description
   Reads the AS5600 analog OUT (RB12 / AN12, 0..3.3 V = 0..360 deg) and posts
   CUT_PAN_MOVED [angle in ADC counts, 0..1023] to SlicerSM when the pan has
   turned more than PAN_ANGLE_DEADBAND since the last POSTED angle.
   Handles the 359 -> 0 deg wrap by using the shortest signed distance.
 Notes
   Compares against the last posted angle (not the last reading) so slow
   turns still produce events. Requires ADC_ConfigAutoScan(BIT12HI), done in
   InitSlicerSM.
****************************************************************************/
bool Check4PanAngle(void)
{
  static uint16_t LastAngle = 0xFFFF;     // forces one post on the first read
  uint32_t        Result[1];
  uint16_t        Angle;
  int16_t         Delta;

  ADC_MultiRead(Result);
  Angle = (uint16_t)Result[0];

  Delta = (int16_t)Angle - (int16_t)LastAngle;
  if (Delta >  ADC_FULL_TURN / 2) { Delta -= ADC_FULL_TURN; }
  if (Delta < -ADC_FULL_TURN / 2) { Delta += ADC_FULL_TURN; }

  if ((LastAngle == 0xFFFF) ||
      (Delta > PAN_ANGLE_DEADBAND) || (Delta < -PAN_ANGLE_DEADBAND))
  {
    ES_Event_t ThisEvent;
    ThisEvent.EventType  = CUT_PAN_MOVED;
    ThisEvent.EventParam = Angle;
    PostToSlicerSM(ThisEvent);
    LastAngle = Angle;
    return true;
  }
  return false;
}
