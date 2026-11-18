/****************************************************************************
 Module
   SoundService.c

 Revision
   1.0.1

 Description
   SoundService

 Notes

 History
 When           Who     What/Why
 -------------- ---     --------
****************************************************************************/

/*----------------------------- Include Files -----------------------------*/
#include <xc.h>

#include "ES_Configure.h"
#include "ES_Framework.h"
#include "SoundService.h"

#include "dbprintf.h"
#include "GameManagerSM.h"
#include "SlicerSM.h"
#include "KnifeSM.h"
#include "OvenSM.h"



/*----------------------------- Module Defines ----------------------------*/
// Use keypress to simulate events received, for debugging
// #define SOUND_TEST_KEYS
// #define SOUND_DEBUG


#define PBCLK_HZ          20000000UL  
#define SOUND_BAUD        9600UL


#define NUM_TICK_SOUNDS         12  // 12 different ascending tones for tick
 
#define SOUND_IS_PLAYING() (PORTBbits.RB4 == 0)
 
typedef enum
{
    SND_WELCOME = 0,
    SND_CD3,
    SND_CD2,
    SND_CD1,
    SND_CDGO,
    SND_TICK,
    SND_BURNT,
    SND_CUT,
    SND_GAMEOVER,
    SND_SCORE,
    NUM_SOUNDS,
    SND_NONE = 0xFF
} SoundID_t;
 
/* 8.3 base names (no extension). Tick names are built from TickNum. */
static const char *const SoundFile[NUM_SOUNDS] =
{
    "WELCOME",   /* SND_WELCOME  */
    "CD3S",      /* SND_CD3      */
    "CD2S",      /* SND_CD2      */
    "CD1S",      /* SND_CD1      */
    "CDGO",      /* SND_CDGO     */
    "TICK01",    /* SND_TICK (digits replaced) */
    "BURNT",     /* SND_BURNT    */
    "CUT",       /* SND_CUT      */
    "GAMEOVER",  /* SND_GAMEOVER */
    "SCORE"      /* SND_SCORE    */
};
 
/* Higher number wins. New sound plays if its priority >= current. */
static const uint8_t SoundPriority[NUM_SOUNDS] =
{
    0,   /* SND_WELCOME  - lowest, but always interrupts (see SpeakerBusy) */
    5,   /* SND_CD3      */
    5,   /* SND_CD2      */
    5,   /* SND_CD1      */
    5,   /* SND_CDGO     */
    1,   /* SND_TICK     - lowest */
    2,   /* SND_BURNT    - 2nd lowest */
    3,   /* SND_CUT      - overrides tick*/
    6,   /* SND_GAMEOVER - highest */
    4    /* SND_SCORE    - overrides tick and cut */
};

/*---------------------------- Module Functions ---------------------------*/
/* prototypes for private functions for this machine.They should be functions
   relevant to the behavior of this state machine
*/

static void InitSoundHardware(void);
static void SendSoundCmd(const char *cmd);
static void StartSound(SoundID_t Sound, uint8_t TickNum);
static SoundID_t EventToSound(ES_Event_t EventReceived);

#ifdef SOUND_TEST_KEYS
static bool KeyToEvent(char Key, ES_Event_t *Event);
#endif

/*---------------------------- Module Variables ---------------------------*/
// everybody needs a state variable, you may need others as well.
// type of state variable should match htat of enum in header file
static SoundServiceState_t CurrentState;

// with the introduction of Gen2, we need a module level Priority var as well
static uint8_t MyPriority;


static SoundServiceState_t CurrentState;
static uint8_t MyPriority;
 
static SoundID_t CurrentSound = SND_NONE;
static SoundID_t PendingSound = SND_NONE;   /* waiting for stop to finish */
static uint8_t   PendingTickNum;
static bool StopRequested = false;   /* stop came from STOP_SOUND */

/*------------------------------ Module Code ------------------------------*/

/****************************************************************************
InitSoundService
****************************************************************************/
bool InitSoundService(uint8_t Priority)
{
    ES_Event_t ThisEvent;
    
    MyPriority = Priority;
    
    CurrentState = SoundServiceInitPState;
    
    //Initialize Sound hardware
    InitSoundHardware();
    
    #ifdef SOUND_TEST_KEYS
    DB_printf("SoundService: Keypress to simulate events received, for debugging\r\n");
    DB_printf("w for WELCOME\r\n");
    DB_printf("3 for COUNTDOWN 3\r\n");
    DB_printf("2 for COUNTDOWN 2\r\n");
    DB_printf("1 for COUNTDOWN 1\r\n");
    DB_printf("g for COUNTDOWN GO\r\n");
    DB_printf("t for COOK_TICK (next tick each press)\r\n");
    DB_printf("n for COOK_TICK_BURNT\r\n");
    DB_printf("u for CUT_COMPLETE\r\n");
    DB_printf("p for UPDATE_SCORE\r\n");
    DB_printf("e for GAME_OVER\r\n");
    DB_printf("q for STOP_SOUND\r\n\n");
    #endif  // SOUND_TEST_KEYS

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
PostToSoundService
****************************************************************************/
bool PostToSoundService(ES_Event_t ThisEvent)
{
    return ES_PostToService(MyPriority, ThisEvent);
}

/****************************************************************************
RunSoundService
****************************************************************************/
ES_Event_t RunSoundService(ES_Event_t ThisEvent)
{
    ES_Event_t ReturnEvent;

    ReturnEvent.EventType = ES_NO_EVENT; //assume no errors

    #ifdef SOUND_TEST_KEYS
    if (ThisEvent.EventType == ES_NEW_KEY)
    {
        if (!KeyToEvent((char)ThisEvent.EventParam, &ThisEvent))
        {
            return ReturnEvent;   /* not a sound test key */
        }
    }
#endif

    /* GAME_OVER with param 0 = inactivity timeout: end quietly. Treat it
       as STOP_SOUND so whatever is playing stops and nothing new starts. */
    if ((ThisEvent.EventType == GAME_OVER) && (ThisEvent.EventParam == 0))
    {
        ThisEvent.EventType = STOP_SOUND;
    }

    /* Which sound (if any) does this event ask for? */
    SoundID_t Requested = EventToSound(ThisEvent);
    uint8_t   TickNum = 0;
 
    /* OvenSM sends the tick step (0..11) in EventParam */
    if (Requested == SND_TICK)
    {
        TickNum = ThisEvent.EventParam % NUM_TICK_SOUNDS;
    }

    if (ThisEvent.EventType == STOP_SOUND)
    {
        SendSoundCmd("q\n");
    }

    switch (CurrentState)
    {
        case SoundServiceInitPState: //Initial Pseudo State
        {
            if (ThisEvent.EventType == ES_INIT)
            {
                #ifdef SOUND_DEBUG
                DB_printf("SoundService: state InitPState -> SpeakerIdle\r\n");
                #endif
                CurrentState = SpeakerIdle; 

            }
        }
        break;

        case SpeakerIdle:
        {
             if (Requested != SND_NONE)
            {
                StartSound(Requested, TickNum);
                CurrentState = SpeakerBusy;
            }
        }
        break;

        case SpeakerBusy:
        {
           switch (ThisEvent.EventType)
            {
              
                case SOUND_COMPLETE:
                {
                    if (PendingSound != SND_NONE)
                    {
                        /* we interrupted it: start the new sound, tell nobody */
                        StartSound(PendingSound, PendingTickNum);
                        PendingSound = SND_NONE;
                        /* the stop is done; the new sound must still report
                           SOUND_COMPLETE (keeps the welcome loop going) */
                        StopRequested = false;
                    }
                    else
                    {
                        DB_printf("SoundService: done\r\n");
                        if (!StopRequested)
                        {
                            /* finished on its own: let GameManagerSM know */
                            ES_Event_t DoneEvent;
                            DoneEvent.EventType  = SOUND_COMPLETE;
                            DoneEvent.EventParam = CurrentSound;
                            PostToGameManagerSM(DoneEvent);
                        }
                        StopRequested = false;
                        CurrentSound = SND_NONE;
                        CurrentState = SpeakerIdle;
                    }
                }
                break;

                case STOP_SOUND:
                {
                    SendSoundCmd("q\n");
                    PendingSound = SND_NONE;
                    StopRequested = true;
                }
                break;
 
                default:
                {
                    if (Requested == SND_NONE)
                    {
                        break;   /* not a sound event */
                    }
 
                    if ((PendingSound == SND_NONE) && !SOUND_IS_PLAYING())
                    {
                        /* We think we're busy but the board isn't playing
                           (e.g. a file was missing). Recover by playing. */
                        StartSound(Requested, TickNum);
                        break;
                    }
 
                    /*  Compare priority of new sound against active sound
                    If priority of new sound is higher, 
                    stop active sound and play new sound  */
                    SoundID_t Active = (PendingSound != SND_NONE) ?
                                       PendingSound : CurrentSound;
 
                    /* WELCOME only arrives when GameManagerSM enters
                       Welcome, so it always wins: the sound must match the
                       state (e.g. start pressed during the game-over sound) */
                    if ((SoundPriority[Requested] >= SoundPriority[Active]) ||
                        (Requested == SND_WELCOME))
                    {
                        if (PendingSound == SND_NONE)
                        {
                            SendSoundCmd("q\n");   /* stop current sound */
                        }
                        PendingSound   = Requested;
                        PendingTickNum = TickNum;
                        #ifdef SOUND_DEBUG
                        DB_printf("SoundService: interrupt with %d, higher priority\r\n", Requested);
                        #endif
                    }
                    else
                    {   
                        #ifdef SOUND_DEBUG
                        DB_printf("SoundService: ignored %d, lower priority\r\n", Requested);   
                        #endif
                    }
                }
                break;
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
SoundServiceState_t QuerySoundService(void)
{
    return CurrentState;
}

/***************************************************************************
 private functions
 ***************************************************************************/

/* Map framework events to sounds */
static SoundID_t EventToSound(ES_Event_t EventReceived)
{
    switch (EventReceived.EventType)
    {
        case COUNTDOWN:
            switch (EventReceived.EventParam)
            {
                case 3:  return SND_CD3;
                case 2:  return SND_CD2;
                case 1:  return SND_CD1;
                case 0:  return SND_CDGO;
                default: return SND_NONE;
            }
            break;
        case WELCOME:          return SND_WELCOME;
        case COOK_TICK:        return SND_TICK;
        case COOK_TICK_BURNT:  return SND_BURNT;
        case CUT_COMPLETE:     return SND_CUT;
        case GAME_OVER:        return SND_GAMEOVER;
        case UPDATE_SCORE:     return SND_SCORE;
        default:               return SND_NONE;
    }
}
 
#ifdef SOUND_TEST_KEYS
/* Keyboard test keys */
static bool KeyToEvent(char Key, ES_Event_t *Event)
{
    static uint8_t TestTickStep = 0;   /* fakes OvenSM's tick step */

    Event->EventParam = 0;

    switch (Key)
    {
        case 'w': Event->EventType = WELCOME;                              break;
        case '3': Event->EventType = COUNTDOWN; Event->EventParam = 3;     break;
        case '2': Event->EventType = COUNTDOWN; Event->EventParam = 2;     break;
        case '1': Event->EventType = COUNTDOWN; Event->EventParam = 1;     break;
        case 'g': Event->EventType = COUNTDOWN; Event->EventParam = 0;     break;
        case 't':
            Event->EventType  = COOK_TICK;
            Event->EventParam = TestTickStep;
            TestTickStep = (TestTickStep + 1) % NUM_TICK_SOUNDS;
            break;
        case 'n': Event->EventType = COOK_TICK_BURNT;                      break;
        case 'u': Event->EventType = CUT_COMPLETE;                         break;
        case 'p': Event->EventType = UPDATE_SCORE;                         break;
        case 'e': Event->EventType = GAME_OVER;                            break;
        case 'q': Event->EventType = STOP_SOUND;                           break;
        default:  return false;
    }
    return true;
}
#endif
 
/* Send "P" + 8-char padded name + "WAV\n" */
static void StartSound(SoundID_t Sound, uint8_t TickNum)
{
    char Cmd[14];           /* 'P' + 8 + 3 + '\n' + '\0' */
    const char *Name = SoundFile[Sound];
    uint8_t i = 0;
 
    Cmd[0] = 'P';
    while ((i < 8) && (Name[i] != '\0'))
    {
        Cmd[1 + i] = Name[i];
        i++;
    }
    while (i < 8)
    {
        Cmd[1 + i] = ' ';
        i++;
    }
 
    if (Sound == SND_TICK)  /* TickNum 0..11 -> TICK01..TICK12 */
    {
        Cmd[5] = '0' + (TickNum + 1) / 10;
        Cmd[6] = '0' + (TickNum + 1) % 10;
    }
 
    Cmd[9]  = 'W';
    Cmd[10] = 'A';
    Cmd[11] = 'V';
    Cmd[12] = '\n';
    Cmd[13] = '\0';
 
    SendSoundCmd(Cmd);
    CurrentSound = Sound;
 
    #ifdef SOUND_DEBUG
    if (Sound == SND_TICK)
    {
        DB_printf("SoundService: play TICK%d%d.WAV\r\n",
                  (TickNum + 1) / 10, (TickNum + 1) % 10);
    }
    else
    {
        DB_printf("SoundService: play %s.WAV\r\n", SoundFile[Sound]);
    }
    #endif
}

/* UART1 TX on RB4, Act input on RB10 */
static void InitSoundHardware(void)
{
     /* Act input with pull-up */
    TRISBbits.TRISB4 = 1;
    CNPUBbits.CNPUB4 = 1;

    /* TX pin idles high */
    LATBbits.LATB10 = 1;
    TRISBbits.TRISB10 = 0;
    RPB10R = 0b0010;                                /* U2TX -> RB10 */

    U2MODE = 0;                                     /* 8N1, BRGH = 0 */
    U2STA  = 0;
    U2BRG  = (PBCLK_HZ / (16UL * SOUND_BAUD)) - 1;
    U2STAbits.UTXEN = 1;
    U2MODEbits.ON   = 1;

    static bool VolumeSet = false;

    // Increase volume first on setup
    if (!VolumeSet)
    {
        for (int i = 0; i < 1; i++)                //increase volume
        {
            SendSoundCmd("+\n");
        }
        VolumeSet = true;
    }
}

/* Short commands fit in the 8-byte TX FIFO, so this barely blocks */
static void SendSoundCmd(const char *cmd)
{
    
   while (*cmd)
    {
        while (U2STAbits.UTXBF) { }
        U2TXREG = *cmd++;
    }
}