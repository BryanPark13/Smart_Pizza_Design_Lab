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


#define PBCLK_HZ          20000000UL   /* check your framework's PBCLK! */
#define SOUND_BAUD        9600UL


/*---------------------------- Module Functions ---------------------------*/
/* prototypes for private functions for this machine.They should be functions
   relevant to the behavior of this state machine
*/

static void InitSoundHardware(void);
static void SendSoundCmd(const char *cmd);

/*---------------------------- Module Variables ---------------------------*/
// everybody needs a state variable, you may need others as well.
// type of state variable should match htat of enum in header file
static SoundServiceState_t CurrentState;

// with the introduction of Gen2, we need a module level Priority var as well
static uint8_t MyPriority;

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
            #ifdef SOUND_TEST_KEYS
            if (ThisEvent.EventType == ES_NEW_KEY)
            {
                char key = (char)ThisEvent.EventParam;
 
                if (key == 'p')
                    {
                        DB_printf("SoundService: play #1\r\n");
                        SendSoundCmd("#1\n");
                        CurrentState = SpeakerBusy;
                    }
            }
            #endif  // SOUND_TEST_KEYS
        }
        // Handle events for this state
        break;

        case SpeakerBusy:
        {
            #ifdef SOUND_DEBUG
            if (ThisEvent.EventType == SOUND_COMPLETE)
            {
                DB_printf("Sound: done\r\n");
                CurrentState = SpeakerIdle;
            }
            #endif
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

    if (!VolumeSet)
    {
        for (int i = 0; i < 15; i++)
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