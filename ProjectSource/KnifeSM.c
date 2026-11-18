/****************************************************************************
 Module
   KnifeSM.c

 Revision
   1.0.1

 Description
   KnifeSM

 Notes

 History
 When           Who     What/Why
 -------------- ---     --------
 11/08/26 11:11  bp      Initial commit and base structure of the knife state machine
****************************************************************************/

/*----------------------------- Include Files -----------------------------*/
#include "ES_Configure.h"
#include "ES_Framework.h"

#include "dbprintf.h"

#include "KnifeSM.h"
#include "SlicerSM.h"
#include "SoundService.h"
#include "PWM_PIC32.h"
#include "EventCheckers.h"
#include "CutSingleLEDService.h"
/*----------------------------- Module Defines ----------------------------*/

//Use keypress to simulate events received, for debugging
// #define KNIFE_TEST_KEYS
#define KNIFE_DEBUG

// ---- Servo calibration: pulse widths at the ends of its travel
// ---- (check your servo's datasheet; 500-2500 us for 0-180 deg is common,
// ---- some only do about 90 deg over 1000-2000 us)
#define SERVO_0DEG_PULSE_US      500
#define SERVO_180DEG_PULSE_US    2500
#define DEG_TO_US(deg) ((uint16_t)(SERVO_0DEG_PULSE_US + \
    ((uint32_t)(deg) * (SERVO_180DEG_PULSE_US - SERVO_0DEG_PULSE_US)) / 180))

// ---- Knife positions
#define KNIFE_UP_PULSE_US        DEG_TO_US(30)
#define KNIFE_DOWN_PULSE_US      DEG_TO_US(100)   // TUNE: lower = stops higher (was 120, hit the pan)


// ---- Step sizes and step periods. Rising is faster than dropping so the
// ---- knife is ready for the next CUT_BTN_PRESS sooner.
#define KNIFE_DROP_STEP_US       2     // us of pulse change per drop step
#define KNIFE_DROP_STEP_MS       1     // ms between drop steps
#define KNIFE_RISE_STEP_US       10     // us of pulse change per rise step
#define KNIFE_RISE_STEP_MS       1     // ms between rise steps

#define KNIFE_BOTTOM_DWELL_MS    500

// ---- Abort a drop only if the pan has really turned since the drop
// ---- started. CUT_PAN_MOVED fires on every ~2 deg change (sensor noise or
// ---- the bump from pressing the button), which used to cancel the cut
// ---- right away. 1024 ADC counts = 360 deg, so 28 counts ~ 10 deg.
#define KNIFE_ABORT_COUNTS       28
#define PAN_FULL_TURN_COUNTS     1024

// ---- ...and only if it STAYS turned this long. The knife servo's current
// ---- surge as it starts can spike the analog angle reading by more than
// ---- KNIFE_ABORT_COUNTS for a moment, which cancelled cuts with the pan
// ---- untouched. A real turn lasts far longer; the drop takes ~390 ms.
#define KNIFE_ABORT_CONFIRM_MS   50
 
 
// ---- PWM hardware hookup
#define KNIFE_SERVO_CHANNEL      4      // PWM channel the knife serv
#define TICKS_PER_US_X10         25         // 20 MHz PBCLK / 8 prescale = 2.5 ticks/us

/*---------------------------- Module Functions ---------------------------*/
/* prototypes for private functions for this machine.They should be functions
   relevant to the behavior of this state machine
*/

static bool TakeKnifeDropStep(void);
static bool TakeKnifeRiseStep(void);
static void WriteKnifeServo(uint16_t PulseWidth_us);
static bool StepToward(uint16_t Target_us, uint16_t StepSize_us);
static void StartRising(void);
static void PostCutComplete(uint16_t CutAngle);
static void PostKnifeMotion(ES_EventType_t MotionEvent);
static bool IsPizzaReadyToCut(void);
static int16_t PanMovedSinceDrop(void);



/*---------------------------- Module Variables ---------------------------*/
// everybody needs a state variable, you may need others as well.
// type of state variable should match htat of enum in header file
static KnifeSMState_t CurrentState;

// with the introduction of Gen2, we need a module level Priority var as well
static uint8_t MyPriority;

static uint16_t CurrentPulse_us;   // where the servo is right now
static uint16_t DropStartAngle;    // pan angle (ADC counts) when the drop began
static bool     AbortPending;      // pan is past KNIFE_ABORT_COUNTS right now
static uint16_t AbortStartTime;    // when it first got past (ms)
 

/*------------------------------ Module Code ------------------------------*/

/****************************************************************************
InitKnifeSM
****************************************************************************/
bool InitKnifeSM(uint8_t Priority)
{
    ES_Event_t ThisEvent;
    
    MyPriority = Priority;
    
    CurrentPulse_us = KNIFE_UP_PULSE_US;

    CurrentState = KnifeInitPState;
    
    #ifdef KNIFE_TEST_KEYS
    DB_printf("KnifeSM: Keypress to simulate events received, for debugging\r\n");
    DB_printf("k for CUT_BTN_PRESS \r\n");
    DB_printf("m for CUT_PAN_MOVED \r\n");
    DB_printf("c for GAME_OVER \r\n");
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
PostToKnifeSM
****************************************************************************/
bool PostToKnifeSM(ES_Event_t ThisEvent)
{
    return ES_PostToService(MyPriority, ThisEvent);
}

/****************************************************************************
RunKnifeSM
****************************************************************************/
ES_Event_t RunKnifeSM(ES_Event_t ThisEvent)
{
    ES_Event_t ReturnEvent;

    ReturnEvent.EventType = ES_NO_EVENT; //assume no errors

    #ifdef KNIFE_TEST_KEYS
    ES_Event_t NewEventToPost;
    if (ThisEvent.EventType == ES_NEW_KEY)
    {   
        DB_printf("ES_NEW_KEY received with -> %c <- in KnifeSM\r\n",
            (char)ThisEvent.EventParam);   

        if (ThisEvent.EventParam == 'k')   // k for CUT_BTN_PRESS
        {   
            NewEventToPost.EventType = CUT_BTN_PRESS;
            PostToKnifeSM(NewEventToPost);
        }
        if(ThisEvent.EventParam == 'm')   // m for CUT_PAN_MOVED
        {   
            NewEventToPost.EventType = CUT_PAN_MOVED;
            PostToKnifeSM(NewEventToPost);
        }
        if(ThisEvent.EventParam == 'c')   // c for GAME_OVER
        {   
            NewEventToPost.EventType = GAME_OVER;
            PostToKnifeSM(NewEventToPost);
        }
        return ReturnEvent;
    }
    #endif

    if (((ThisEvent.EventType == GAME_OVER) || (ThisEvent.EventType == SLICER_READY))
        && (CurrentState != KnifeInitPState))
    {
        StartRising();
        return ReturnEvent;
    }

    switch (CurrentState)
    {
        case KnifeInitPState: //Initial Pseudo State
        {
            if (ThisEvent.EventType == ES_INIT)
            {
                #ifdef KNIFE_DEBUG
                DB_printf("KnifeSM: state KnifeInitPState -> KnifeFullyUp\r\n");
                #endif
                // Start with the knife fully up
                WriteKnifeServo(CurrentPulse_us);
                CurrentState = KnifeFullyUp; // Replace with the actual next state
            }
        }
        break;

        /********************************************************************/
        case KnifeFullyUp:
        {
             if ((ThisEvent.EventType == CUT_BTN_PRESS) && !IsPizzaReadyToCut())
            {
                // no cooked pizza on the slicer (welcome screen, between
                // pizzas, final-cut hold, game over): knife stays up
                #ifdef KNIFE_DEBUG
                DB_printf("KnifeSM: CUT_BTN_PRESS ignored, no pizza ready to cut\r\n");
                #endif
            }
            else if (ThisEvent.EventType == CUT_BTN_PRESS)
            {
                #ifdef KNIFE_DEBUG
                DB_printf("KnifeSM: received CUT_BTN_PRESS, state KnifeFullyUp -> KnifeDropping\r\n");
                #endif

                DropStartAngle = QueryPanAngle();
                AbortPending   = false;
                TakeKnifeDropStep();
                ES_Timer_InitTimer(KNIFE_STEP_TIMER, KNIFE_DROP_STEP_MS);
                PostKnifeMotion(KNIFE_MOVING);     // cut LED on
                CurrentState = KnifeDropping;
            }
        }
        break;

        /********************************************************************/
        case KnifeDropping:
        {
            switch (ThisEvent.EventType)
            {
                case ES_TIMEOUT:
                {
                    if (ThisEvent.EventParam == KNIFE_STEP_TIMER)
                    {
                        // Checked every step (~1 ms) against the latest
                        // filtered angle: abort only if the pan has stayed
                        // turned for KNIFE_ABORT_CONFIRM_MS
                        int16_t Moved = PanMovedSinceDrop();
                        if ((Moved > KNIFE_ABORT_COUNTS) || (Moved < -KNIFE_ABORT_COUNTS))
                        {
                            if (!AbortPending)
                            {
                                AbortPending   = true;
                                AbortStartTime = ES_Timer_GetTime();
                            }
                            else if ((uint16_t)(ES_Timer_GetTime() - AbortStartTime) >=
                                     KNIFE_ABORT_CONFIRM_MS)
                            {
                                #ifdef KNIFE_DEBUG
                                DB_printf("KnifeSM: pan moved %d counts, abort KnifeDropping\r\n", Moved);
                                #endif
                                StartRising();
                                break;
                            }
                        }
                        else
                        {
                            AbortPending = false;   // was a spike: keep cutting
                        }

                        if (TakeKnifeDropStep() == false)
                        {
                            // self-loop: keep dropping
                            ES_Timer_InitTimer(KNIFE_STEP_TIMER, KNIFE_DROP_STEP_MS);
                        }
                        else
                        {
                            // KNIFE_REACH_BOTTOM
                            PostCutComplete(QueryPanAngle());

                             // brief pause so the servo finishes the last step
                            ES_Timer_InitTimer(KNIFE_STEP_TIMER, KNIFE_BOTTOM_DWELL_MS);
                            #ifdef KNIFE_DEBUG
                            DB_printf("KnifeSM: state KnifeDropping -> KnifeFullyDown\r\n");
                            #endif
                            CurrentState = KnifeFullyDown;
                        }
                    }
                }
                break;
 
                // CUT_PAN_MOVED is no longer acted on here: one spiky event
                // used to abort the cut. The step handler above checks the
                // angle every step instead and needs the turn to persist.

                default:
                    break;
            }
        }
        break; // end KnifeDropping state

        /********************************************************************/

        case KnifeFullyDown:
        {
             if ((ThisEvent.EventType == ES_TIMEOUT) &&
                (ThisEvent.EventParam == KNIFE_STEP_TIMER))
            {
                #ifdef KNIFE_DEBUG
                DB_printf("KnifeSM: state KnifeFullyDown -> KnifeRising\r\n");
                #endif
                // dwell done: head straight back up, no event needed
                StartRising();
            }
        }
        break;

        /********************************************************************/

        

        case KnifeRising:
        {
            if ((ThisEvent.EventType == ES_TIMEOUT) &&
                (ThisEvent.EventParam == KNIFE_STEP_TIMER))
            {
                if (TakeKnifeRiseStep() == false)
                {
                    // self-loop: keep rising
                    ES_Timer_InitTimer(KNIFE_STEP_TIMER, KNIFE_RISE_STEP_MS);
                }
                else
                {
                    #ifdef KNIFE_DEBUG
                    DB_printf("KnifeSM: state KnifeRising -> KnifeFullyUp\r\n");
                    #endif
                    PostKnifeMotion(KNIFE_STOPPED);   // cut LED off
                    CurrentState = KnifeFullyUp;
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
KnifeSMState_t QueryKnifeSM(void)
{
    return CurrentState;
}

/***************************************************************************
 private functions
 ***************************************************************************/

/* Hardware hook: the only place this module touches the PWM peripheral. */
static void WriteKnifeServo(uint16_t PulseWidth_us)
{
    uint16_t Ticks = (uint16_t)(((uint32_t)PulseWidth_us * TICKS_PER_US_X10) / 10);
    PWMOperate_SetPulseWidthOnChannel(Ticks, KNIFE_SERVO_CHANNEL);
}



/* Kick off the rise sequence from any state and move to KnifeRising. */
static void StartRising(void)
{
    ES_Timer_StopTimer(KNIFE_STEP_TIMER);
    if (TakeKnifeRiseStep() == true)
    {
        #ifdef KNIFE_DEBUG
            DB_printf("KnifeSM: state KnifeRising -> KnifeFullyUp\r\n");
        #endif
        // already at the top (e.g. aborted on the very first drop step)
        PostKnifeMotion(KNIFE_STOPPED);
        CurrentState = KnifeFullyUp;
    }
    else
    {
        #ifdef KNIFE_DEBUG
            DB_printf("KnifeSM: -> KnifeRising\r\n");
        #endif
        ES_Timer_InitTimer(KNIFE_STEP_TIMER, KNIFE_RISE_STEP_MS);
        PostKnifeMotion(KNIFE_MOVING);   // e.g. rising after a GAME_OVER
        CurrentState = KnifeRising;
    }
}

/* True while SlicerSM has a cooked pizza waiting for more cuts: from
   SLICER_READY (state NoCut) until the final cut (state FinalCut). False in
   SlicerIdle (welcome, no cooked pizza yet, after GAME_OVER), SlicerPrepare
   and the FinalCut hold. */
static bool IsPizzaReadyToCut(void)
{
    SlicerSMState_t SlicerState = QuerySlicerSM();
    return ((SlicerState == NoCut)  || (SlicerState == OneCut) ||
            (SlicerState == TwoCut) || (SlicerState == ThreeCut));
}

/* Tell CutSingleLEDService the knife started (KNIFE_MOVING) or finished
   (KNIFE_STOPPED) moving, so the cut LED is lit only while it moves. */
static void PostKnifeMotion(ES_EventType_t MotionEvent)
{
    ES_Event_t MotionEventToPost;
    MotionEventToPost.EventType  = MotionEvent;
    MotionEventToPost.EventParam = 0;
    PostToCutSingleLEDService(MotionEventToPost);
}

/* One step toward fully down. Returns true when the bottom is reached. */
static bool TakeKnifeDropStep(void)
{   
    // DB_printf("KnifeSM: TakeKnifeDropStep, CurrentPulse_us=%u\r\n", CurrentPulse_us);
    return StepToward(KNIFE_DOWN_PULSE_US, KNIFE_DROP_STEP_US);
}
 
/* One step toward fully up. Returns true when the top is reached. */
static bool TakeKnifeRiseStep(void)
{
    return StepToward(KNIFE_UP_PULSE_US, KNIFE_RISE_STEP_US);
}

/* Wrap-aware distance (ADC counts) the pan has turned since the drop
   started, using the latest filtered angle from EventCheckers. */
static int16_t PanMovedSinceDrop(void)
{
    int16_t Moved = (int16_t)QueryPanAngle() - (int16_t)DropStartAngle;
    if (Moved >  PAN_FULL_TURN_COUNTS / 2) { Moved -= PAN_FULL_TURN_COUNTS; }
    if (Moved < -PAN_FULL_TURN_COUNTS / 2) { Moved += PAN_FULL_TURN_COUNTS; }
    return Moved;
}

/* Post CUT_COMPLETE to SlicerSM and SoundService */
static void PostCutComplete(uint16_t CutAngle)
{
    ES_Event_t CutEvent;
    CutEvent.EventType = CUT_COMPLETE;
 
    CutEvent.EventParam = CutAngle;
    PostToSlicerSM(CutEvent);
 
    CutEvent.EventParam = 0;
    PostToSoundService(CutEvent);
}

/* Move CurrentPulse_us one step toward Target_us without overshooting,
   write it to the servo, and report whether the target was reached. */
static bool StepToward(uint16_t Target_us, uint16_t StepSize_us)
{
    if (CurrentPulse_us < Target_us)
    {
        if ((Target_us - CurrentPulse_us) <= StepSize_us)
        {
            CurrentPulse_us = Target_us;
        }
        else
        {
            CurrentPulse_us += StepSize_us;
        }
    }
    else if (CurrentPulse_us > Target_us)
    {
        if ((CurrentPulse_us - Target_us) <= StepSize_us)
        {
            CurrentPulse_us = Target_us;
        }
        else
        {
            CurrentPulse_us -= StepSize_us;
        }
    }
 
    WriteKnifeServo(CurrentPulse_us);
 
    return (CurrentPulse_us == Target_us);
}
