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
#include "TreatServoService.h"

#include "ServoPWM.h"
#include "EventCheckers.h"      // QueryPanAngle

/*----------------------------- Module Defines ----------------------------*/
// Use keypress to simulate events received, for debugging
// #define GM_TEST_KEYS

// Print lines for debugging to Serial Monitor
// #define GM_DEBUG


// Time-related defines
#define ONE_SEC            1000            // ms
#define GAME_LENGTH_SEC    60              // s
#define COUNTDOWN_SEC      3               // s
#define INACTIVITY_TIME    (20 * ONE_SEC)  // ms
#define GAMEOVER_HOLD_TIME (20 * ONE_SEC)  // ms

// A pan turn only counts as activity once it moves this far from where it
// last counted. 1024 ADC counts = 360 deg, so 43 counts ~ 15 deg.
#define PAN_ACTIVITY_COUNTS   43
#define PAN_FULL_TURN_COUNTS  1024

// Score limits (4-digit display, no minus sign)
#define MIN_SCORE          0
#define MAX_SCORE          9999
 
/*---------------------------- Module Functions ---------------------------*/
/* prototypes for private functions for this machine.They should be functions
   relevant to the behavior of this state machine
*/
static void PostEvent(bool (*PostFunc)(ES_Event_t), ES_EventType_t Type,
                      uint16_t Param);
static void PostToAll(ES_EventType_t Type, uint16_t Param);
static void PostToGDSNewState(GameManagerSMState_t NewState);
static void AddToTotalScore(uint16_t Points);
static bool IsPlayerActivity(ES_Event_t ThisEvent);
static void InitServoPWM(void);

#ifdef GM_TEST_KEYS
static void HandleTestKey(char Key);
#endif
 
// transition functions (entry actions for each state)
static void EnterWelcome(void);
static void EnterSetupGame(void);
static void EnterCountdown(void);
static void EnterPlayGame(void);
static void EnterGameOver(bool DispenseTreat);

#ifdef GM_DEBUG
static const char *ActivityName(ES_EventType_t Type);
#endif

/*---------------------------- Module Variables ---------------------------*/
static GameManagerSMState_t CurrentState;
static uint8_t MyPriority;

static uint8_t  CountdownTime;      // 3, 2, 1, 0
static uint8_t  TimeLeft;           // seconds left in the game
static uint16_t TotalScore;
static uint8_t  NumPizzasCooked;
static uint8_t  NumPizzasCut;
static uint16_t ActivityPanAngle;   // pan angle (counts) when a turn last counted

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

    #ifdef GM_TEST_KEYS
    DB_printf("GameManagerSM: Keypress to simulate events received, for debugging\r\n");
    DB_printf("s for START_BTN_PRESS \r\n");
    DB_printf("o for OVEN_READY \r\n");
    DB_printf("k for NEW_PIZZA_COOKED (500 pts) \r\n");
    DB_printf("f for FINAL_CUT_MADE (300 pts) \r\n");
    DB_printf("b for COOK_PAN_IN\r\n");
    #endif  // GM_TEST_KEYS

    InitServoPWM();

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

    #ifdef GM_TEST_KEYS
    if (ThisEvent.EventType == ES_NEW_KEY) // keypress for debugging
    {
        DB_printf("ES_NEW_KEY received with -> %c <- in GameManagerSM\r\n",
            (char)ThisEvent.EventParam);
        HandleTestKey((char)ThisEvent.EventParam);
        return ReturnEvent;
    }
    #endif  // GM_TEST_KEYS

    switch (CurrentState)
    {
        case InitPState: //Initial Pseudo State
        {
            if (ThisEvent.EventType == ES_INIT)
            {
                EnterWelcome();            
            }
        }
        break;

        case Welcome: // Wait for Start Button press
        {
            if (ThisEvent.EventType == START_BTN_PRESS)
            {
                EnterSetupGame();
                CurrentState = SetupGame;
            }
            else if (ThisEvent.EventType == SOUND_COMPLETE)
            {
                PostEvent(PostToSoundService, WELCOME, 0);   // loop welcome
            }
        }
        break;

        case SetupGame: // Make sure oven is ready (pan is out)
        {
            if (ThisEvent.EventType == OVEN_READY) // Transition condition after oven is ready (Pan is pulled out)
            {
                EnterCountdown();
            }
            else if ((ThisEvent.EventType == ES_TIMEOUT) && (ThisEvent.EventParam == INACTIVITY_TIMER)) // Timeout condition after Start Button was pressed
            {
                // Nobody pulled the pan out: reset everyone (OvenSM is
                // waiting in OvenSetup) and go back to Welcome, no treat
                #ifdef GM_DEBUG
                    DB_printf("GameManagerSM: inactivity timeout, SetupGame -> Welcome\r\n");
                #endif
                PostToAll(GAME_OVER, 0);    // 0 = quiet, no game-over sound
                EnterWelcome();
            }
        }
        break;

        case Countdown: // 3 - 2 - 1 Start
        {
            if ((ThisEvent.EventType == ES_TIMEOUT) && 
                (ThisEvent.EventParam == COUNTDOWN_TIMER))
            {
                if (CountdownTime > 0)
                {
                    CountdownTime-=1;
                    // Shows 2, then 1, then "GO!", one per second
                    PostEvent(PostToGameDisplayService, COUNTDOWN, CountdownTime);
                    PostEvent(PostToSoundService, COUNTDOWN, CountdownTime);   // 2, 1, then 0 = GO
                    ES_Timer_InitTimer(COUNTDOWN_TIMER, ONE_SEC);
                }
                else
                {
                    EnterPlayGame(); 
                }
            }
        }
        break;

        case PlayGame: 
        {
            if ((ThisEvent.EventType == ES_TIMEOUT) && 
                (ThisEvent.EventParam == GAME_TICK_TIMER))
            {
                TimeLeft -= 1;
                PostEvent(PostToGameDisplayService, UPDATE_TIME, TimeLeft);
                if (TimeLeft == 0) { 
                    EnterGameOver(/*DispenseTreat=*/true); 
                }
                else 
                { 
                    ES_Timer_InitTimer(GAME_TICK_TIMER, ONE_SEC);
                }
            }
            else if (ThisEvent.EventType == NEW_PIZZA_COOKED) // from OvenSM
            {
                NumPizzasCooked++;
                AddToTotalScore(ThisEvent.EventParam);
                PostEvent(PostToGameDisplayService, UPDATE_SCORE, TotalScore);
                PostEvent(PostToSoundService, UPDATE_SCORE, 0);
                #ifdef GM_DEBUG
                    DB_printf("GameManagerSM: pizza cooked (%u pts), total %u\r\n",
                          ThisEvent.EventParam, TotalScore);
                #endif
            }
            else if (ThisEvent.EventType == FINAL_CUT_MADE) // from SlicerSM
            {
                NumPizzasCut++;
                AddToTotalScore(ThisEvent.EventParam);
                PostEvent(PostToGameDisplayService, UPDATE_SCORE, TotalScore);
                PostEvent(PostToSoundService, UPDATE_SCORE, 0);
                #ifdef GM_DEBUG
                    DB_printf("GameManagerSM: pizza cut (%u pts), total %u\r\n",
                          ThisEvent.EventParam, TotalScore);
                #endif
            }
            else if ((ThisEvent.EventType == ES_TIMEOUT) &&
                     (ThisEvent.EventParam == INACTIVITY_TIMER))  //Inactivity timeout
            {
                EnterGameOver(false);      
            }
            else if (IsPlayerActivity(ThisEvent))  //User input resets inactivity timer
            {
                #ifdef GM_DEBUG
                DB_printf("GameManagerSM: %s, reset inactivity timer\r\n", ActivityName(ThisEvent.EventType));
                #endif
                ES_Timer_InitTimer(INACTIVITY_TIMER, INACTIVITY_TIME);
            }
        }
        break;

        case GameOver: 
        {
            if ((ThisEvent.EventType == ES_TIMEOUT) &&
                (ThisEvent.EventParam == GAMEOVER_HOLD_TIMER))
            {
                EnterWelcome();
            }
            else if (ThisEvent.EventType == START_BTN_PRESS)
            {
                // Player skips the game-over screen: back to Welcome now.
                // A treat already dispensing still finishes (TreatServo
                // ignores WELCOME).
                #ifdef GM_DEBUG
                    DB_printf("GameManagerSM: START_BTN_PRESS, GameOver -> Welcome\r\n");
                #endif
                EnterWelcome();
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

#ifdef GM_TEST_KEYS
/* Stand-in for the event checkers and the other SMs. */
static void HandleTestKey(char Key)
{
    ES_Event_t NewEvent;
    NewEvent.EventParam = 0;
 
    switch (Key)
    {
        case 's': NewEvent.EventType = START_BTN_PRESS;                          break;
        case 'o': NewEvent.EventType = OVEN_READY;                               break;
        case 'k': NewEvent.EventType = NEW_PIZZA_COOKED; NewEvent.EventParam = 500; break;
        case 'f': NewEvent.EventType = FINAL_CUT_MADE;   NewEvent.EventParam = 300; break;
        case 'b': NewEvent.EventType = COOK_PAN_IN;                              break;
        default:  return;   // not one of ours
    }
    PostToGameManagerSM(NewEvent);
}
#endif  // GM_TEST_KEYS

 
/* Build and post an event in one line. */
static void PostEvent(bool (*PostFunc)(ES_Event_t), ES_EventType_t Type,
                      uint16_t Param)
{
    ES_Event_t NewEvent;
    NewEvent.EventType = Type;
    NewEvent.EventParam = Param;
    PostFunc(NewEvent);
}

/* Post to every service */
static void PostToAll(ES_EventType_t Type, uint16_t Param)
{
    ES_Event_t NewEvent;
    NewEvent.EventType = Type;
    NewEvent.EventParam = Param;
    ES_PostAll(NewEvent);
}


static void PostToGDSNewState(GameManagerSMState_t NewState)
{
    PostEvent(PostToGameDisplayService, GDS_NEW_STATE, (uint16_t)NewState);
}


/* Events that are considered player activity to reset inactivity timer.
   CUT_PAN_MOVED fires on every ~2 deg change, which sensor jitter (servo /
   strip noise on the analog line) can cause with nobody touching the pan.
   So a pan turn only counts once it is PAN_ACTIVITY_COUNTS away from where
   it was the last time it counted. */
static bool IsPlayerActivity(ES_Event_t ThisEvent)
{
    ES_EventType_t Type = ThisEvent.EventType;

    if (Type == CUT_PAN_MOVED)      // param = pan angle, ADC counts
    {
        int16_t Delta = (int16_t)ThisEvent.EventParam - (int16_t)ActivityPanAngle;
        if (Delta >  PAN_FULL_TURN_COUNTS / 2) { Delta -= PAN_FULL_TURN_COUNTS; }
        if (Delta < -PAN_FULL_TURN_COUNTS / 2) { Delta += PAN_FULL_TURN_COUNTS; }

        if ((Delta >= PAN_ACTIVITY_COUNTS) || (Delta <= -PAN_ACTIVITY_COUNTS))
        {
            ActivityPanAngle = ThisEvent.EventParam;
            return true;
        }
        return false;
    }

    return ((Type == COOK_PAN_IN)   || (Type == COOK_PAN_OUT) ||
            (Type == CUT_BTN_PRESS));
}

static const char *ActivityName(ES_EventType_t Type)
{
    switch (Type)
    {
        case COOK_PAN_IN:   return "COOK_PAN_IN";
        case COOK_PAN_OUT:  return "COOK_PAN_OUT";
        case CUT_BTN_PRESS: return "CUT_BTN_PRESS";
        case CUT_PAN_MOVED: return "CUT_PAN_MOVED";
        default:            return "?";
    }
}

static void AddToTotalScore(uint16_t Points)
{
    uint32_t NewScore = (uint32_t)TotalScore + Points;
 
    if (NewScore > MAX_SCORE)
    {
        #ifdef GM_DEBUG
        DB_printf("GameManagerSM: score %u + %u exceeds max %u\r\n",
                  TotalScore, Points, MAX_SCORE);
        #endif
        NewScore = MAX_SCORE;
    }
    TotalScore = (uint16_t)NewScore;
}

/***************************************************************************
 private functions (transition functions)
 ***************************************************************************/

 /* Idle screen. Reset the score and tell every service to reset its
   hardware (knife up, treat servo reset, LEDs and strip off). */
static void EnterWelcome(void)
{   
    #ifdef GM_DEBUG
    DB_printf("GameManagerSM: -> Welcome\r\n");
    #endif
    CurrentState = Welcome;
 
    ES_Timer_StopTimer(INACTIVITY_TIMER);
    ES_Timer_StopTimer(COUNTDOWN_TIMER);
    ES_Timer_StopTimer(GAME_TICK_TIMER);
    ES_Timer_StopTimer(GAMEOVER_HOLD_TIMER);
 
    TotalScore      = 0;
    NumPizzasCooked = 0;
    NumPizzasCut    = 0;
 
    PostToAll(WELCOME, 0);
    PostToGDSNewState(Welcome);
}



/* Start btn pressed: ask the oven to check the pan is out. */
static void EnterSetupGame(void)
{
    #ifdef GM_DEBUG
        DB_printf("GameManagerSM: -> SetupGame\r\n");
    #endif
    CurrentState = SetupGame;
    PostEvent(PostToSoundService, STOP_SOUND, 0);
    ES_Timer_InitTimer(INACTIVITY_TIMER, INACTIVITY_TIME);
    PostEvent(PostToOvenSM, GAME_SETUP, 0);
    PostToGDSNewState(SetupGame);
}


/* Pan is out: 3, 2, 1, START! one second apart. */
static void EnterCountdown(void)
{
    #ifdef GM_DEBUG
        DB_printf("GameManagerSM: -> Countdown\r\n");
    #endif
    CurrentState = Countdown;
 
    ES_Timer_InitTimer(INACTIVITY_TIMER, INACTIVITY_TIME);  // 20s inactivity timer
    CountdownTime = COUNTDOWN_SEC;          // reset every game
    PostToGDSNewState(Countdown);         // display shows 3 on entry
    // PostEvent(PostToGameDisplayService, COUNTDOWN, CountdownTime); // redundant 

    PostEvent(PostToSoundService, COUNTDOWN, CountdownTime);   // plays "3" sound
    ES_Timer_InitTimer(COUNTDOWN_TIMER, ONE_SEC);
}

static void EnterPlayGame(void)
{
    #ifdef GM_DEBUG
        DB_printf("GameManagerSM: -> PlayGame\r\n");
    #endif
    CurrentState = PlayGame;
 
    TimeLeft        = GAME_LENGTH_SEC;
    TotalScore      = 0;
    NumPizzasCooked = 0;
    NumPizzasCut    = 0;
 
    PostToGDSNewState(PlayGame);
    PostEvent(PostToGameDisplayService, UPDATE_TIME, TimeLeft);
    PostEvent(PostToGameDisplayService, UPDATE_SCORE, TotalScore);
 
    PostEvent(PostToOvenSM, GAME_START, 0);
    PostEvent(PostToSlicerSM, GAME_START, 0);
 
    ES_Timer_InitTimer(GAME_TICK_TIMER, ONE_SEC);
    ES_Timer_InitTimer(INACTIVITY_TIMER, INACTIVITY_TIME);
    ActivityPanAngle = QueryPanAngle();     // measure pan turns from here
}

static void EnterGameOver(bool DispenseTreat)
{
    #ifdef GM_DEBUG
        DB_printf("GameManagerSM: -> GameOver (%s), score %u, cooked %u, cut %u\r\n",
              DispenseTreat ? "60s up" : "20s inactive",
              TotalScore, NumPizzasCooked, NumPizzasCut);
    #endif
    CurrentState = GameOver;
 
    ES_Timer_StopTimer(GAME_TICK_TIMER);
    ES_Timer_StopTimer(INACTIVITY_TIMER);
 
    // Stop whatever is happening everywhere: LEDs off, servos safe, sound.
    // Param: 1 = game played to the end (game-over sound + sparkle),
    //        0 = inactivity timeout (end quietly, strip dark)
    PostToAll(GAME_OVER, DispenseTreat ? 1 : 0);
 
    // Final score must reach the display before its GameOver screen,
    // because that screen draws the last UPDATE_SCORE it received
    PostEvent(PostToGameDisplayService, UPDATE_SCORE, TotalScore);
    PostToGDSNewState(GameOver);
 
    if (DispenseTreat)
    {
        // Separate event, so an inactivity GAME_OVER never dispenses a treat
        PostEvent(PostToTreatServoService, DISPENSE_TREAT, 0);
    }
 
    ES_Timer_InitTimer(GAMEOVER_HOLD_TIMER, GAMEOVER_HOLD_TIME);
}

static void InitServoPWM(void)
{
    PWMSetup_BasicConfig(NUM_PWM_CHANNELS);
    PWMSetup_SetPeriodOnTimer(SERVO_PERIOD_TICKS, SERVO_TIMER);

    PWMSetup_AssignChannelToTimer(CUTTER_SERVO_CHANNEL, SERVO_TIMER);
    PWMSetup_MapChannelToOutputPin(CUTTER_SERVO_CHANNEL, CUTTER_SERVO_PIN);

    PWMSetup_AssignChannelToTimer(TREAT_SERVO_CHANNEL, SERVO_TIMER);
    PWMSetup_MapChannelToOutputPin(TREAT_SERVO_CHANNEL, TREAT_SERVO_PIN);
}