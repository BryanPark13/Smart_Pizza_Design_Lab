/****************************************************************************
 Module
   TreatServoService.c

 Description
   Drives the treat-dispenser servo (MG90S) on RB5 / pin 14.
   On DISPENSE_TREAT: ramp +150 deg out, hold, ramp -150 deg back home.
   Speed is set by the OUT_/RETURN_STEP_US and _STEP_MS defines.

   Hardware: RB5 -> OC2 (PPS), OC2 time base = Timer2 (PWM_PIC32 default)
   Timer2/3 run at PBCLK/8 = 2.5 MHz -> 0.4 us per tick, 20 ms period.

 Notes
   PWMSetup_BasicConfig() reconfigures BOTH Timer2 and Timer3 and resets
   OC1..OCn. If another service ever needs PWM, call BasicConfig only once
   (with the largest channel number needed) instead of once per service.

 History
 When           Who     What/Why
 -------------- ---     --------
 11/12/26       rs      Servo motion: home <-> +150 deg on DISPENSE_TREAT
****************************************************************************/

/*----------------------------- Include Files -----------------------------*/
#include "ES_Configure.h"
#include "ES_Framework.h"
#include "TreatServoService.h"
#include "PWM_PIC32.h"
#include "dbprintf.h"

/*----------------------------- Module Defines ----------------------------*/
// Uncomment to dispense on key 't' from the terminal (bench testing).
// Keep off in the arcade build: noise on the serial line could dispense.
// #define TREAT_SERVO_TEST_KEYS

#define SERVO_CHANNEL     2           // OC2 (legal OC2 pins: RA1 RB1 RB5 RB8 RB11)

#define TICKS_PER_US_X2   5           // 0.4 us/tick -> ticks = us * 5 / 2

// MG90S: about 11.1 us per degree (1000 us of pulse ~ 90 deg).
// Home and Out are centered on 1500 us so neither end hits the hard stop.
//   Home (back, rest/power-up) = 1500 + 75 deg * 11.1 ~ 2333 us
//   Out  (forward, dispense)   = 1500 - 75 deg * 11.1 ~  667 us -> 150 deg
// Tune these two numbers on the real servo if the swing is not 150 deg.
// Either can be the larger number; the ramp works in both directions.
// Keep both within ~500..2500 us.
#define HOME_PULSE_US     2300
#define OUT_PULSE_US      600

// ---- SPEED: TUNE THESE ----
// The pulse is ramped toward the target STEP_US at a time, one step every
// STEP_MS, instead of jumping there (which runs the servo at full speed).
// Swing time = (OUT - HOME) / STEP_US * STEP_MS:
//   1666 us / 10 us * 10 ms ~ 1.7 s each way.
// Slower: smaller STEP_US or larger STEP_MS. Out and back can differ.
#define OUT_STEP_US       10          // us of pulse change per step, going out
#define OUT_STEP_MS       10          // ms between steps, going out
#define RETURN_STEP_US    10          // us of pulse change per step, coming home
#define RETURN_STEP_MS    10          // ms between steps, coming home

#define HOLD_OUT_MS       500         // pause at the out position before returning

// After reaching home the servo keeps its pulse this long to settle, then
// the pulse is stopped so it goes limp and draws ~no current while idle
// (a stalled, always-holding servo can sag the shared 5 V). DISPENSE_TREAT
// turns the pulse back on.
#define SETTLE_HOME_MS    400

// Power-up stagger: the knife servo parks at ES_INIT; wait this long before
// parking the treat servo so the two inrush currents don't overlap and sag
// the shared 5 V (which can reset the PIC). The strip waits longer still,
// see STRIP_STARTUP_DELAY_MS in NeoPixelStripService.c.
#define STARTUP_DELAY_MS  500
#define LIMP_PULSE_US     0           // 0 = OC output held low, no pulses

/*---------------------------- Module Functions ---------------------------*/
static void SetServoPulseUs(uint16_t PulseUs);
static void StartDispense(void);
static bool StepToward(uint16_t TargetUs, uint16_t StepUs);

/*---------------------------- Module Variables ---------------------------*/
static TreatServoServiceState_t CurrentState;
static uint8_t MyPriority;
static uint16_t CurrentPulseUs;     // where the servo is being driven now

/*------------------------------ Module Code ------------------------------*/

/****************************************************************************
InitTreatServoService
****************************************************************************/
bool InitTreatServoService(uint8_t Priority)
{
  ES_Event_t ThisEvent;

  MyPriority = Priority;


  CurrentState = TreatServo_InitPState;

  ThisEvent.EventType = ES_INIT;
  return ES_PostToService(MyPriority, ThisEvent);
}

/****************************************************************************
PostToTreatServoService
****************************************************************************/
bool PostToTreatServoService(ES_Event_t ThisEvent)
{
  return ES_PostToService(MyPriority, ThisEvent);
}

/****************************************************************************
RunTreatServoService
****************************************************************************/
ES_Event_t RunTreatServoService(ES_Event_t ThisEvent)
{
  ES_Event_t ReturnEvent;
  ReturnEvent.EventType = ES_NO_EVENT;

#ifdef TREAT_SERVO_TEST_KEYS
  if ((ES_NEW_KEY == ThisEvent.EventType) && ('t' == ThisEvent.EventParam))
  {
    ThisEvent.EventType = DISPENSE_TREAT;   // treat 't' like a real request
  }
#endif

  switch (CurrentState)
  {
    case TreatServo_InitPState:
    {
      if (ES_INIT == ThisEvent.EventType)
      {
        // Stay limp for now; park after STARTUP_DELAY_MS (see below)
        ES_Timer_InitTimer(TREAT_SERVO_TIMER, STARTUP_DELAY_MS);
      }
      else if ((ES_TIMEOUT == ThisEvent.EventType) &&
               (TREAT_SERVO_TIMER == ThisEvent.EventParam))
      {
        CurrentPulseUs = HOME_PULSE_US;
        SetServoPulseUs(CurrentPulseUs);   // park at home on power-up
        ES_Timer_InitTimer(TREAT_SERVO_TIMER, SETTLE_HOME_MS); // then go limp
        CurrentState = TreatServoIdle;
      }
    }
    break;

    // at home; holding until the settle timer runs out, then limp
    case TreatServoIdle:
    {
      if (DISPENSE_TREAT == ThisEvent.EventType)
      {
        StartDispense();                   // also restarts the pulses
        CurrentState = TreatServoDispensing;
      }
      else if ((ES_TIMEOUT == ThisEvent.EventType) &&
               (TREAT_SERVO_TIMER == ThisEvent.EventParam))
      {
        SetServoPulseUs(LIMP_PULSE_US);    // stop pulses: servo goes limp
      }
    }
    break;

    // ramping +150 deg out; DISPENSE_TREAT here is ignored (one treat only)
    case TreatServoDispensing:
    {
      if ((ES_TIMEOUT == ThisEvent.EventType) &&
          (TREAT_SERVO_TIMER == ThisEvent.EventParam))
      {
        if (StepToward(OUT_PULSE_US, OUT_STEP_US))
        {
          // reached the out position: hold, then come back
          ES_Timer_InitTimer(TREAT_SERVO_TIMER, HOLD_OUT_MS);
          CurrentState = TreatServoHoldingOut;
        }
        else
        {
          ES_Timer_InitTimer(TREAT_SERVO_TIMER, OUT_STEP_MS);
        }
      }
    }
    break;

    // paused at the out position
    case TreatServoHoldingOut:
    {
      if ((ES_TIMEOUT == ThisEvent.EventType) &&
          (TREAT_SERVO_TIMER == ThisEvent.EventParam))
      {
        ES_Timer_InitTimer(TREAT_SERVO_TIMER, RETURN_STEP_MS);
        CurrentState = TreatServoReturning;
      }
    }
    break;

    // ramping -150 deg back home
    case TreatServoReturning:
    {
      if ((ES_TIMEOUT == ThisEvent.EventType) &&
          (TREAT_SERVO_TIMER == ThisEvent.EventParam))
      {
        if (StepToward(HOME_PULSE_US, RETURN_STEP_US))
        {
          DB_printf("TreatServo: back home\r\n");
          ES_Timer_InitTimer(TREAT_SERVO_TIMER, SETTLE_HOME_MS); // then limp
          CurrentState = TreatServoIdle;
        }
        else
        {
          ES_Timer_InitTimer(TREAT_SERVO_TIMER, RETURN_STEP_MS);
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
TreatServoServiceState_t QueryTreatServoService(void)
{
  return CurrentState;
}

/***************************************************************************
 private functions
 ***************************************************************************/
static void StartDispense(void)
{
  DB_printf("TreatServo: dispensing (+150 deg)\r\n");
  // Pulses may be off (limp): re-drive the home pulse so the servo holds
  // home again before the ramp starts moving it.
  SetServoPulseUs(CurrentPulseUs);
  ES_Timer_InitTimer(TREAT_SERVO_TIMER, OUT_STEP_MS);   // first ramp step
}

/* Move CurrentPulseUs one step toward TargetUs without overshooting, write
   it to the servo, and return true once the target is reached. */
static bool StepToward(uint16_t TargetUs, uint16_t StepUs)
{
  if (CurrentPulseUs < TargetUs)
  {
    CurrentPulseUs = ((TargetUs - CurrentPulseUs) <= StepUs)
                     ? TargetUs : (uint16_t)(CurrentPulseUs + StepUs);
  }
  else if (CurrentPulseUs > TargetUs)
  {
    CurrentPulseUs = ((CurrentPulseUs - TargetUs) <= StepUs)
                     ? TargetUs : (uint16_t)(CurrentPulseUs - StepUs);
  }
  SetServoPulseUs(CurrentPulseUs);
  return (CurrentPulseUs == TargetUs);
}

static void SetServoPulseUs(uint16_t PulseUs)
{
  uint16_t Ticks = (uint16_t)(((uint32_t)PulseUs * TICKS_PER_US_X2) / 2u);
  PWMOperate_SetPulseWidthOnChannel(Ticks, SERVO_CHANNEL);
}
