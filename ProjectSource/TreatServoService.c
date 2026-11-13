/****************************************************************************
 Module
   TreatServoService.c

 Description
   Drives the treat-dispenser servo (MG90S) on RB5 / pin 14.
   On DISPENSE_TREAT: swing +150 deg, wait, swing -150 deg back home.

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
// Uncomment to dispense on key 't' from the terminal (bench testing)
// #define TREAT_SERVO_TEST_KEYS

#define SERVO_CHANNEL     2           // OC2 (legal OC2 pins: RA1 RB1 RB5 RB8 RB11)
#define SERVO_PIN         PWM_RPB5    // pin 14

#define TICKS_PER_US_X2   5           // 0.4 us/tick -> ticks = us * 5 / 2

// MG90S: about 11.1 us per degree (1000 us of pulse ~ 90 deg).
// Home and Out are centered on 1500 us so neither end hits the hard stop.
//   Home = 1500 - 75 deg * 11.1 ~  667 us
//   Out  = 1500 + 75 deg * 11.1 ~ 2333 us   -> 150 deg of travel
// Tune these two numbers on the real servo if the swing is not 150 deg.
#define HOME_PULSE_US     667
#define OUT_PULSE_US      2333

// MG90S is ~0.1 s / 60 deg, so 150 deg takes ~0.25 s. Leave margin.
#define MOVE_TIME_MS      600         // time allowed for each 150 deg swing

/*---------------------------- Module Functions ---------------------------*/
static void SetServoPulseUs(uint16_t PulseUs);
static void StartDispense(void);

/*---------------------------- Module Variables ---------------------------*/
static TreatServoServiceState_t CurrentState;
static uint8_t MyPriority;

/*------------------------------ Module Code ------------------------------*/

/****************************************************************************
InitTreatServoService
****************************************************************************/
bool InitTreatServoService(uint8_t Priority)
{
  ES_Event_t ThisEvent;

  MyPriority = Priority;

  // PWM hardware: Timer2/3 at 50 Hz, OC1..OC2 in PWM mode, OC2 -> RB5
  PWMSetup_BasicConfig(SERVO_CHANNEL);
  PWMSetup_AssignChannelToTimer(SERVO_CHANNEL, _Timer2_);
  PWMSetup_MapChannelToOutputPin(SERVO_CHANNEL, SERVO_PIN);
  SetServoPulseUs(HOME_PULSE_US);    // park at home on power-up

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
        CurrentState = TreatServoIdle;
      }
    }
    break;

    case TreatServoIdle:
    {
      if (DISPENSE_TREAT == ThisEvent.EventType)
      {
        StartDispense();
        CurrentState = TreatServoDispensing;
      }
    }
    break;

    // swinging +150 deg out; DISPENSE_TREAT here is ignored (one treat only)
    case TreatServoDispensing:
    {
      if ((ES_TIMEOUT == ThisEvent.EventType) &&
          (TREAT_SERVO_TIMER == ThisEvent.EventParam))
      {
        SetServoPulseUs(HOME_PULSE_US);              // swing -150 deg back
        ES_Timer_InitTimer(TREAT_SERVO_TIMER, MOVE_TIME_MS);
        CurrentState = TreatServoReturning;
      }
    }
    break;

    // swinging back home
    case TreatServoReturning:
    {
      if ((ES_TIMEOUT == ThisEvent.EventType) &&
          (TREAT_SERVO_TIMER == ThisEvent.EventParam))
      {
        DB_printf("TreatServo: back home\r\n");
        CurrentState = TreatServoIdle;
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
  SetServoPulseUs(OUT_PULSE_US);
  ES_Timer_InitTimer(TREAT_SERVO_TIMER, MOVE_TIME_MS);
}

static void SetServoPulseUs(uint16_t PulseUs)
{
  uint16_t Ticks = (uint16_t)(((uint32_t)PulseUs * TICKS_PER_US_X2) / 2u);
  PWMOperate_SetPulseWidthOnChannel(Ticks, SERVO_CHANNEL);
}
