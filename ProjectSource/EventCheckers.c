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
#include <xc.h>             // PORT / TRIS / CNPU for the buttons
#include <stdint.h>
#include "dbprintf.h"

/*----------------------------- Module Defines ----------------------------*/

// Prints every press/release to the terminal. Comment out once they work.
#define BTN_DEBUG

// Prints every beam change to the terminal. Comment out once it works.
// #define IR_DEBUG



#define PAN_ANGLE_DEADBAND  6       // ADC counts (~2 deg) before it counts as a move
#define ADC_FULL_TURN       1024    // 10-bit ADC = 360 deg

// Buttons: each wired pin -> button -> GND with a pull-up (1 = up, 0 = pressed)
#define START_BTN_PIN       PORTAbits.RA4   // pin 12 -> GameManagerSM
#define CUT_BTN_PIN         PORTBbits.RB9   // pin 18 -> KnifeSM
#define BTN_PRESSED         0
#define BTN_DEBOUNCE_MS     20      // level must be stable this long to count


#define IR_BEAM_PIN         PORTAbits.RA1   // pin 3 -> CookSM
#define IR_PRESENT_LEVEL    1               // pin reads 1 when beam is seen
#define IR_DEBOUNCE_MS      50      // new beam state must hold this long (ms).
                                    // Was 3 consecutive samples, only a few us
                                    // at event-checker speed, so knife servo
                                    // noise passed as a fake COOK_PAN_OUT and
                                    // stopped the cook timer mid-cook.



/*---------------------------- Module Types -------------------------------*/
// Debounce state for one button (see DebouncedPress)
typedef struct
{
  const char *Name;         // for debug prints
  bool        Initialized;
  uint8_t     StableLevel;  // last debounced level
  uint8_t     LastRawLevel; // last raw reading
  uint16_t    RawChangeTime;// when the raw level last changed (ms)
} Button_t;


typedef enum 
  { BEAM_PRESENT, BEAM_BROKEN } 
BeamState_t;

/*---------------------------- Module Variables ---------------------------*/

static BeamState_t LastBeamState = BEAM_PRESENT;  // debounced, shared w/ query
static bool        IRBeamReady   = false;         // true once seeded
static uint16_t    CurrentPanAngle = 0;   // latest filtered pan angle, in counts

/*----------------------- Module Function Prototypes ----------------------*/
bool Check4Keystroke(void);
bool Check4SoundComplete(void);
bool Check4PanAngle(void);      // AS5600 analog OUT on RB12/AN12 -> SlicerSM & GameManagerSM
bool Check4StartButton(void);   // start button on RA4 -> GameManagerSM
bool Check4CutButton(void);     // cut button on RB9 -> KnifeSM & GameManagerSM
static bool DebouncedPress(Button_t *pBtn, uint8_t RawLevel);
bool Check4IRBeam(void);        // IR beam on RA1 -> OvenSM & GameManagerSM



/*---------------------------- Module Functions ---------------------------*/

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

/*----------------------------- Filter Settings ---------------------------*/
// Each pass moves the filtered value 1/(2^PAN_FILTER_SHIFT) of the way toward
// the new reading. 2 -> 1/4 weight. Raise to 3 or 4 for more smoothing
// (at the cost of a little more lag).
#define PAN_FILTER_SLOW   4    // still: heavy smoothing (1/16 weight)
#define PAN_FILTER_FAST   1    // moving: light smoothing (1/2 weight)
#define PAN_FAST_THRESH   12   // counts; jumps bigger than this are real motion
#define PAN_FIX_SHIFT     6
 
#define PAN_FULL_FIX      ((int32_t)ADC_FULL_TURN << PAN_FIX_SHIFT)


/*------------------------------ Function -------------------------------*/


bool Check4PanAngle(void)
{
  static bool     FirstRead = true;
  static int32_t  FilteredFix;          // filtered angle, counts << PAN_FIX_SHIFT
  static uint16_t LastAngle;            // last angle posted to SlicerSM
  uint32_t        Result[1];
  uint16_t        Raw;
  uint16_t        Filtered;
  int32_t         Diff;
  int16_t         Delta;
  static bool     AdcConfigured = false;

  // Configure the ADC once for AN12 (RB12). Without this, numChanInSet is 0,
  // ADC_MultiRead writes nothing, and Result[0] is uninitialized garbage.
  if (!AdcConfigured)
  {
    TRISBbits.TRISB12 = 1;              // input
    ANSELBbits.ANSB12 = 1;              // analog
    ADC_ConfigAutoScan(BIT12HI);
    AdcConfigured = true;
    return false;                       // let a conversion finish first
  }

  ADC_MultiRead(Result);
  Raw = (uint16_t)Result[0];
 
  if (FirstRead)
  {
    // Start the filter at the first reading so it doesn't ramp up from 0
    FilteredFix = (int32_t)Raw << PAN_FIX_SHIFT;
  }
  else
  {
    // Step toward the new reading the short way around, so crossing
    // 1023 -> 0 doesn't drag the filter backwards through the middle
    Diff = ((int32_t)Raw << PAN_FIX_SHIFT) - FilteredFix;
    if (Diff >  PAN_FULL_FIX / 2) { Diff -= PAN_FULL_FIX; }
    if (Diff < -PAN_FULL_FIX / 2) { Diff += PAN_FULL_FIX; }
 
    int32_t AbsDiff = (Diff < 0) ? -Diff : Diff;
    uint8_t Shift = (AbsDiff > ((int32_t)PAN_FAST_THRESH << PAN_FIX_SHIFT))
                    ? PAN_FILTER_FAST : PAN_FILTER_SLOW;
    FilteredFix += Diff / (1 << Shift); 

    if (FilteredFix < 0)             { FilteredFix += PAN_FULL_FIX; }
    if (FilteredFix >= PAN_FULL_FIX) { FilteredFix -= PAN_FULL_FIX; }
  }
 
  // Back to whole counts, rounded
  Filtered = (uint16_t)((FilteredFix + (1 << (PAN_FIX_SHIFT - 1))) >> PAN_FIX_SHIFT);
  if (Filtered >= ADC_FULL_TURN) { Filtered -= ADC_FULL_TURN; }
 
  CurrentPanAngle = Filtered;   // for QueryPanAngle(), even if not posted

  // Wrap-aware distance from the last posted angle
  Delta = (int16_t)Filtered - (int16_t)LastAngle;
  if (Delta >  ADC_FULL_TURN / 2) { Delta -= ADC_FULL_TURN; }
  if (Delta < -ADC_FULL_TURN / 2) { Delta += ADC_FULL_TURN; }
 
  if (FirstRead ||
      (Delta > PAN_ANGLE_DEADBAND) || (Delta < -PAN_ANGLE_DEADBAND))
  {
    ES_Event_t ThisEvent;
    ThisEvent.EventType  = CUT_PAN_MOVED;
    ThisEvent.EventParam = Filtered;
    PostToSlicerSM(ThisEvent);
    PostToKnifeSM(ThisEvent);
    PostToGameManagerSM(ThisEvent);
    LastAngle = Filtered;
    FirstRead = false;
    return true;
  }
  return false;
}

/****************************************************************************
 Function
   QueryPanAngle
 Returns
   uint16_t: the most recent filtered pan angle, in ADC counts (0 to ADC_FULL_TURN-1)
 Description
   Returns the value Check4PanAngle() computed on its last pass. Does not
   touch the ADC, so it is cheap and safe to call from any state machine.
****************************************************************************/

uint16_t QueryPanAngle(void)
{
  return CurrentPanAngle;
}

/****************************************************************************
 Function
   Check4StartButton
 Returns
   bool: true if a debounced press was detected and posted
 Description
   Start button on RA4 (pin 12). Posts START_BTN_PRESS to GameManagerSM on
   each debounced press (not on release).
 Notes
   Sets up RA4 itself the first time it runs, so no other init is needed.
****************************************************************************/
bool Check4StartButton(void)
{
  static Button_t StartBtn = { "StartBtn", false, 0, 0, 0 };

  if (!StartBtn.Initialized)
  {
    TRISAbits.TRISA4 = 1;               // input (RA4 has no analog function)
    CNPUAbits.CNPUA4 = 1;               // internal pull-up as a backup
  }

  if (DebouncedPress(&StartBtn, START_BTN_PIN))
  {
    ES_Event_t ThisEvent;
    ThisEvent.EventType  = START_BTN_PRESS;
    ThisEvent.EventParam = 0;
    PostToGameManagerSM(ThisEvent);
#ifdef BTN_DEBUG
    DB_printf("StartBtn: -> START_BTN_PRESS to GameManagerSM\r\n");
#endif
    return true;
  }
  return false;
}

/****************************************************************************
 Function
   Check4CutButton
 Returns
   bool: true if a debounced press was detected and posted
 Description
   Cut button on RB9 (pin 18). Posts CUT_BTN_PRESS to KnifeSM on each
   debounced press (not on release).
 Notes
   Sets up RB9 itself the first time it runs, so no other init is needed.
****************************************************************************/
bool Check4CutButton(void)
{
  static Button_t CutBtn = { "CutBtn", false, 0, 0, 0 };

  if (!CutBtn.Initialized)
  {
    TRISBbits.TRISB9 = 1;               // input (RB9 has no analog function)
    CNPUBbits.CNPUB9 = 1;               // internal pull-up as a backup
  }

  if (DebouncedPress(&CutBtn, CUT_BTN_PIN))
  {
    ES_Event_t ThisEvent;
    ThisEvent.EventType  = CUT_BTN_PRESS;
    ThisEvent.EventParam = 0;
    PostToKnifeSM(ThisEvent);
    PostToGameManagerSM(ThisEvent);
#ifdef BTN_DEBUG
    DB_printf("CutBtn: -> CUT_BTN_PRESS to KnifeSM\r\n");
#endif
    return true;
  }
  return false;
}

/****************************************************************************
 Function
   DebouncedPress
 Parameters
   Button_t *pBtn : this button's debounce state
   uint8_t RawLevel : the pin's current reading
 Returns
   bool: true exactly once per debounced press (stable change to BTN_PRESSED)
 Description
   A new level only counts once it has been stable for BTN_DEBOUNCE_MS, so
   contact bounce doesn't produce extra presses. The first call just records
   the starting level.
****************************************************************************/
static bool DebouncedPress(Button_t *pBtn, uint8_t RawLevel)
{
  uint16_t Now = ES_Timer_GetTime();

  if (!pBtn->Initialized)
  {
    pBtn->StableLevel   = RawLevel;
    pBtn->LastRawLevel  = RawLevel;
    pBtn->RawChangeTime = Now;
    pBtn->Initialized   = true;
#ifdef BTN_DEBUG
    DB_printf("%s: init, reads %u (%s)\r\n", pBtn->Name, RawLevel,
              (RawLevel == BTN_PRESSED) ? "PRESSED?! check wiring" : "up");
#endif
    return false;
  }

  if (RawLevel != pBtn->LastRawLevel)   // still bouncing: restart the clock
  {
    pBtn->LastRawLevel  = RawLevel;
    pBtn->RawChangeTime = Now;
    return false;
  }

  if ((RawLevel != pBtn->StableLevel) &&
      ((uint16_t)(Now - pBtn->RawChangeTime) >= BTN_DEBOUNCE_MS))
  {
    pBtn->StableLevel = RawLevel;       // new level held long enough
#ifdef BTN_DEBUG
    DB_printf("%s: %s\r\n", pBtn->Name,
              (RawLevel == BTN_PRESSED) ? "PRESSED" : "released");
#endif
    return (RawLevel == BTN_PRESSED);
  }
  return false;
}



/****************************************************************************
 Function
   Check4SoundComplete
 Returns
   bool: true if sound is complete
 Description
   Checks if the sound has completed.
****************************************************************************/


bool Check4SoundComplete(void)
{
    static uint8_t LastAct = 1;          // Act idles HIGH
    bool ReturnVal = false;
    uint8_t CurrentAct = PORTBbits.RB4;
    
    if (CurrentAct != LastAct)
    {
        if (CurrentAct == 1)             // LOW -> HIGH = sound finished
        {
            ES_Event_t ThisEvent;
            ThisEvent.EventType = SOUND_COMPLETE;
            PostToSoundService(ThisEvent);
            // PostToGameManagerSM(ThisEvent);
            ReturnVal = true;
        }
        LastAct = CurrentAct;
    }
    return ReturnVal;
}


/****************************************************************************
 Function
   CheckIRBeam
 Parameters
   None
 Returns
   bool: true if a debounced beam transition was detected and posted
 Description
   Reads the IR receiver OUT on RA1. The receiver is open-collector with
   the internal pull-up:
     HIGH = beam present
     LOW  = beam broken
   On a debounced transition, posts to CookService:
     COOK_PAN_IN  : beam present -> beam broken  (pan inserted)
     COOK_PAN_OUT : beam broken  -> beam present (pan removed)
 Notes
   A new state only counts after it has held for IR_DEBOUNCE_MS, which
   filters chatter as the pan edge passes through the beam and electrical
   noise (e.g. the knife servo moving during a cut).
   Requires InitIRBeamChecker to have been called first.
****************************************************************************/

bool Check4IRBeam(void)
{
  static uint8_t     SetupStep = 0;     // 0 = config pin, 1 = seed, 2 = run
  static bool        ChangePending = false;  // reading differs from LastBeamState
  static uint16_t    ChangeStartTime;        // when it started differing (ms)
  BeamState_t        CurrentState;

  if (SetupStep == 0)
  {
    ANSELAbits.ANSA1 = 0;               // digital
    TRISAbits.TRISA1 = 1;               // input
    CNPUAbits.CNPUA1 = 1;               // internal pull-up
    SetupStep = 1;
    return false;
  }

  CurrentState = (IR_BEAM_PIN == IR_PRESENT_LEVEL) ? BEAM_PRESENT
                                                   : BEAM_BROKEN;

  if (SetupStep == 1)                   // pull-up has settled; record start
  {
    LastBeamState = CurrentState;
    IRBeamReady   = true;         
    SetupStep = 2;
    #ifdef IR_DEBUG
        DB_printf("IRBeam: init, %s\r\n",
                  (CurrentState == BEAM_BROKEN) ? "BROKEN (pan in)" : "NOT BROKEN (pan out)");
    #endif
    return false;
  }

  if (CurrentState == LastBeamState)
  {
    ChangePending = false;              // no change, or a glitch ended
    return false;
  }

  // Reading differs from the debounced state: it must stay different for
  // IR_DEBOUNCE_MS before it counts (a glitch resets via the branch above)
  if (!ChangePending)
  {
    ChangePending   = true;
    ChangeStartTime = ES_Timer_GetTime();
    return false;
  }
  if ((uint16_t)(ES_Timer_GetTime() - ChangeStartTime) < IR_DEBOUNCE_MS)
  {
    return false;                       // not stable long enough yet
  }

  ES_Event_t ThisEvent;
  ThisEvent.EventType  = (CurrentState == BEAM_BROKEN) ? COOK_PAN_IN
                                                       : COOK_PAN_OUT;
  ThisEvent.EventParam = 0;
  PostToOvenSM(ThisEvent);
  PostToGameManagerSM(ThisEvent);
#ifdef IR_DEBUG
  DB_printf("IRBeam: %s\r\n", (CurrentState == BEAM_BROKEN)
            ? "BROKEN -> COOK_PAN_IN" : "present -> COOK_PAN_OUT");
#endif

  LastBeamState = CurrentState;
  ChangePending = false;
  return true;
}

/****************************************************************************
 Function
   IsIRBeamBroken
 Parameters
   None
 Returns
   bool: true if the debounced IR beam is broken (pan in oven)
 Description
   Query for other modules. Returns the same debounced state Check4IRBeam
   uses to post COOK_PAN_IN / COOK_PAN_OUT, so a module that sees "broken"
   here is guaranteed to get COOK_PAN_OUT when the beam comes back.
 Notes
   Before Check4IRBeam has seeded its state (first two calls after reset),
   falls back to a raw pin read.
****************************************************************************/
bool IsIRBeamBroken(void)
{
  if (!IRBeamReady)
  {
    return (IR_BEAM_PIN != IR_PRESENT_LEVEL);
  }
  return (LastBeamState == BEAM_BROKEN);
}