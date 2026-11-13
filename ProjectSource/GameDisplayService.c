/****************************************************************************
 Module
   GameDisplayService.c

 Description
   Decides WHAT the 32 x 8 LED matrix shows, draws it into the DM_Display
   buffer, then asks LEDMatrixService to send it (UPDATE_DISPLAY).

   GDS never decides the game flow. Its state only changes on GDS_NEW_STATE
   from GameManagerSM (param = GameManagerSMState_t), and that event is
   accepted in EVERY state, so GDS always ends up on GameManagerSM's state.

   Events in:
     GDS_NEW_STATE  [GameManagerSMState_t]  change screen (from GameManagerSM)
     COUNTDOWN      [3, 2, 1, 0]            countdown number (0 = "GO!")
     UPDATE_TIME    [seconds left]          stored any time, drawn in PlayGame
     UPDATE_SCORE   [points]                stored any time, drawn in PlayGame
     ES_TIMEOUT     [SCROLL_TIMER]          scroll text one column
   Events out:
     UPDATE_DISPLAY -> LEDMatrixService after every change to the buffer
 ****************************************************************************/

/*----------------------------- Include Files -----------------------------*/
#include "ES_Configure.h"
#include "ES_Framework.h"
#include "GameManagerSM.h"
#include "GameDisplayService.h"
#include "GameManagerSM.h"      // GameManagerSMState_t (GDS_NEW_STATE param)
#include "LEDMatrixService.h"
#include "DM_Display.h"
#include "Font5x7.h"
#include "dbprintf.h"           // DB_printf -> serial terminal (115200)

/*----------------------------- Module Defines ----------------------------*/
// Lets you drive every screen from the keyboard while GameManagerSM isn't
// written yet. Comment out once GameManagerSM sends the real events.
// #define GDS_TEST_KEYS
// #define GDS_DEBUG

#define NUM_COLS          32
#define NUM_ROWS          8
#define TIME_BAR_ROW      7      // Font5x7 capitals/digits leave row 7 empty

#define GAME_LENGTH_SEC   60     // keep in sync with GameManagerSM.c
#define COUNTDOWN_START   3
#define SCROLL_STEP_MS    60     // ms per 1-column scroll step

#define WELCOME_MSG       "WELCOME! PRESS START"
#define SETUP_MSG         "PULL PAN OUT"
#define GO_MSG            "GO!"
#define FINAL_PREFIX      "SCORE: "
#define MSG_LEN           24

/*---------------------------- Module Functions ---------------------------*/
static GameDisplayServiceState_t MapManagerState(uint16_t ManagerState);
static void EnterScreen(GameDisplayServiceState_t NewState);
static void ShowMessage(const char *pText);
static void ScrollStep(void);
static void DrawMessage(void);
static void DrawPlayScreen(void);
static void DrawText(uint32_t Rows[], const char *pText, int16_t StartCol);
static void WriteRowsAndUpdate(const uint32_t Rows[]);
static uint8_t UIntToString(uint16_t Value, char *pOut);
static const char *StateName(GameDisplayServiceState_t State);
#ifdef GDS_TEST_KEYS
static void HandleTestKey(char Key);
#endif

/*---------------------------- Module Variables ---------------------------*/
static uint8_t                   MyPriority;
static GameDisplayServiceState_t CurrentState;

static char     Msg[MSG_LEN];   // text currently shown (non-PlayGame screens)
static int16_t  MsgCol;         // display column where Msg starts
static int16_t  MsgWidth;       // width of Msg in columns
static bool     IsScrolling;    // Msg is wider than the display

static uint16_t TimeLeft;       // seconds
static uint16_t Score;          // points

/*------------------------------ Module Code ------------------------------*/

/****************************************************************************
 Function
   InitGameDisplayService
 ****************************************************************************/
bool InitGameDisplayService(uint8_t Priority)
{
  ES_Event_t ThisEvent;

  MyPriority   = Priority;
  CurrentState = GDS_InitPState;
  TimeLeft     = GAME_LENGTH_SEC;
  Score        = 0;
  IsScrolling  = false;

  ThisEvent.EventType  = ES_INIT;
  ThisEvent.EventParam = 0;
  return ES_PostToService(MyPriority, ThisEvent);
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
  ReturnEvent.EventType  = ES_NO_EVENT;
  ReturnEvent.EventParam = 0;

  /* --- Handled in EVERY state ------------------------------------------ */

  // Only GameManagerSM changes the screen. Accepting this in every state
  // means GDS can never get stuck on a different state than GameManagerSM.
  if (ThisEvent.EventType == GDS_NEW_STATE)
  {
    EnterScreen(MapManagerState(ThisEvent.EventParam));
    return ReturnEvent;
  }

  // Always store the latest values, so they're right whenever PlayGame shows
  if (ThisEvent.EventType == UPDATE_TIME)
  {
    TimeLeft = ThisEvent.EventParam;
  }
  else if (ThisEvent.EventType == UPDATE_SCORE)
  {
    Score = ThisEvent.EventParam;
  }

#ifdef GDS_TEST_KEYS
  if (ThisEvent.EventType == ES_NEW_KEY)
  {
    HandleTestKey((char)ThisEvent.EventParam);
    return ReturnEvent;
  }
#endif

  /* --- State-specific (drawing / animation only, never transitions) ---- */
  switch (CurrentState)
  {
    case GDS_InitPState:
    {
      if (ThisEvent.EventType == ES_INIT)
      {
#ifdef GDS_TEST_KEYS
        DB_printf("\r\nGDS test keys:\r\n");
        DB_printf("  w=Welcome e=SetupGame c=Countdown p=PlayGame g=GameOver\r\n");
        DB_printf("  3/2/1/0=countdown number (in Countdown)\r\n");
        DB_printf("  t=time-1  s=score+1 (shown in PlayGame)\r\n\r\n");
#endif
        // GameManagerSM also starts in Welcome; show it on power-up
        EnterScreen(GDS_Welcome);
      }
    }
    break;

    case GDS_Welcome:
    case GDS_SetupGame:
    case GDS_GameOver:
    {
      if ((ThisEvent.EventType == ES_TIMEOUT) &&
          (ThisEvent.EventParam == SCROLL_TIMER))
      {
        ScrollStep();
      }
    }
    break;

    case GDS_Countdown:
    {
      if (ThisEvent.EventType == COUNTDOWN)
      {
        char Buf[6];
        #ifdef GDS_DEBUG
        DB_printf("GDS [Countdown]: showing %u\r\n", ThisEvent.EventParam);
        #endif
        if (ThisEvent.EventParam == 0)
        {
          ShowMessage(GO_MSG);
        }
        else
        {
          UIntToString(ThisEvent.EventParam, Buf);
          ShowMessage(Buf);
        }
      }
    }
    break;

    case GDS_PlayGame:
    {
      if ((ThisEvent.EventType == UPDATE_TIME) ||
          (ThisEvent.EventType == UPDATE_SCORE))
      {
        #ifdef GDS_DEBUG
        DB_printf("GDS [PlayGame]: time=%u score=%u\r\n", TimeLeft, Score);
        #endif
        DrawPlayScreen();   // values were stored above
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

/****************************************************************************
 MapManagerState
   Explicit mapping so the two enums can't silently drift if one is
   reordered. Unknown values keep the current screen.
 ****************************************************************************/
static GameDisplayServiceState_t MapManagerState(uint16_t ManagerState)
{
  switch ((GameManagerSMState_t)ManagerState)
  {
    case Welcome:   return GDS_Welcome;
    case SetupGame: return GDS_SetupGame;
    case Countdown: return GDS_Countdown;
    case PlayGame:  return GDS_PlayGame;
    case GameOver:  return GDS_GameOver;
    default:        return CurrentState;
  }
}

/****************************************************************************
 EnterScreen
   Entry actions for each screen. The ONLY place CurrentState changes.
 ****************************************************************************/
static void EnterScreen(GameDisplayServiceState_t NewState)
{
  char Buf[MSG_LEN];
  uint8_t Len = 0;

  #ifdef GDS_DEBUG
  DB_printf("GDS: state %s -> %s\r\n", StateName(CurrentState),
            StateName(NewState));
  #endif
  CurrentState = NewState;

  // Leaving whatever we were on: stop any scrolling
  ES_Timer_StopTimer(SCROLL_TIMER);
  IsScrolling = false;

  switch (NewState)
  {
    case GDS_Welcome:
      ShowMessage(WELCOME_MSG);
      break;

    case GDS_SetupGame:
      ShowMessage(SETUP_MSG);
      break;

    case GDS_Countdown:
      UIntToString(COUNTDOWN_START, Buf);
      ShowMessage(Buf);
      break;

    case GDS_PlayGame:
      // Fresh game: full time, zero points (GameManagerSM's updates follow)
      TimeLeft = GAME_LENGTH_SEC;
      Score    = 0;
      DrawPlayScreen();
      break;

    case GDS_GameOver:
      // Build "SCORE <n>"
      for (const char *p = FINAL_PREFIX; *p != '\0'; p++)
      {
        Buf[Len++] = *p;
      }
      UIntToString(Score, &Buf[Len]);
      ShowMessage(Buf);
      break;

    default:
      break;
  }
}

/****************************************************************************
 ShowMessage
   Shows text centered if it fits, otherwise scrolls it in from the right.
 ****************************************************************************/
static void ShowMessage(const char *pText)
{
  uint8_t i;

  for (i = 0; (i < (MSG_LEN - 1)) && (pText[i] != '\0'); i++)
  {
    Msg[i] = pText[i];
  }
  Msg[i] = '\0';

  MsgWidth = (int16_t)Font_TextWidth(Msg);

  if (MsgWidth > NUM_COLS)
  {
    MsgCol = NUM_COLS;                       // start just off the right edge
    if (!IsScrolling)
    {
      ES_Timer_InitTimer(SCROLL_TIMER, SCROLL_STEP_MS);
    }
    IsScrolling = true;
  }
  else
  {
    MsgCol = (NUM_COLS - MsgWidth) / 2;      // centered, static
    if (IsScrolling)
    {
      ES_Timer_StopTimer(SCROLL_TIMER);
    }
    IsScrolling = false;
  }

  DrawMessage();
}

/****************************************************************************
 ScrollStep
   Moves the message one column left; wraps once it has fully left.
 ****************************************************************************/
static void ScrollStep(void)
{
  if (!IsScrolling)
  {
    return;   // stale timeout after the scroll was stopped
  }
  MsgCol--;
  if (MsgCol < -MsgWidth)
  {
    MsgCol = NUM_COLS;
  }
  DrawMessage();
  ES_Timer_InitTimer(SCROLL_TIMER, SCROLL_STEP_MS);
}

/****************************************************************************
 DrawMessage
 ****************************************************************************/
static void DrawMessage(void)
{
  uint32_t Rows[NUM_ROWS] = {0};
  DrawText(Rows, Msg, MsgCol);
  WriteRowsAndUpdate(Rows);
}

/****************************************************************************
 DrawPlayScreen
   Time left-aligned, score right-aligned, time bar on the bottom row.
 ****************************************************************************/
static void DrawPlayScreen(void)
{
  uint32_t Rows[NUM_ROWS] = {0};
  char Buf[6];
  uint16_t Lit;

  UIntToString(TimeLeft, Buf);
  DrawText(Rows, Buf, 0);

  UIntToString(Score, Buf);
  DrawText(Rows, Buf, NUM_COLS - (int16_t)Font_TextWidth(Buf));

  // Bar: full at GAME_LENGTH_SEC, empty at 0 (rounded up)
  if (TimeLeft >= GAME_LENGTH_SEC)
  {
    Lit = NUM_COLS;
  }
  else
  {
    Lit = (uint16_t)(((uint32_t)TimeLeft * NUM_COLS + GAME_LENGTH_SEC - 1)
                     / GAME_LENGTH_SEC);
  }
  if (Lit >= NUM_COLS)
  {
    Rows[TIME_BAR_ROW] |= 0xFFFFFFFFul;
  }
  else if (Lit > 0)
  {
    Rows[TIME_BAR_ROW] |= ~(0xFFFFFFFFul >> Lit);   // Lit leftmost columns
  }

  WriteRowsAndUpdate(Rows);
}

/****************************************************************************
 DrawText
   ORs pText into Rows[] with its first column at StartCol (may be negative
   or past the right edge, for scrolling).
   Column 0 (leftmost) = bit 31 of a row, based on how DM_Display scrolls.
   Font5x7 column bit 0 = top row = Rows[0].
 ****************************************************************************/
static void DrawText(uint32_t Rows[], const char *pText, int16_t StartCol)
{
  int16_t col;
  uint8_t row;
  uint8_t ColBits;

  for (col = 0; col < NUM_COLS; col++)
  {
    ColBits = Font_TextColumn(pText, col - StartCol);
    for (row = 0; (row < NUM_ROWS) && (ColBits != 0); row++)
    {
      if (ColBits & (1u << row))
      {
        Rows[row] |= (1ul << (NUM_COLS - 1 - col));
      }
    }
  }
}

/****************************************************************************
 WriteRowsAndUpdate
   Copies the frame into the DM buffer and tells LEDMatrixService to send it.
 ****************************************************************************/
static void WriteRowsAndUpdate(const uint32_t Rows[])
{
  ES_Event_t UpdateEvent;
  uint8_t row;

  for (row = 0; row < NUM_ROWS; row++)
  {
    DM_PutDataIntoBufferRow(Rows[row], row);
  }

  UpdateEvent.EventType  = UPDATE_DISPLAY;
  UpdateEvent.EventParam = 0;
  PostToLEDMatrixService(UpdateEvent);
}

/****************************************************************************
 UIntToString
   Value as decimal into pOut (needs 6 chars). Returns number of digits.
 ****************************************************************************/
static uint8_t UIntToString(uint16_t Value, char *pOut)
{
  char Tmp[5];
  uint8_t n = 0;
  uint8_t i;

  do
  {
    Tmp[n++] = (char)('0' + (Value % 10));
    Value /= 10;
  } while (Value > 0);

  for (i = 0; i < n; i++)
  {
    pOut[i] = Tmp[n - 1 - i];
  }
  pOut[n] = '\0';
  return n;
}

/****************************************************************************
 StateName
   Printable name of a GDS state, for the serial debug prints.
 ****************************************************************************/
static const char *StateName(GameDisplayServiceState_t State)
{
  switch (State)
  {
    case GDS_InitPState: return "InitPState";
    case GDS_Welcome:    return "Welcome";
    case GDS_SetupGame:  return "SetupGame";
    case GDS_Countdown:  return "Countdown";
    case GDS_PlayGame:   return "PlayGame";
    case GDS_GameOver:   return "GameOver";
    default:             return "Unknown";
  }
}

#ifdef GDS_TEST_KEYS
/****************************************************************************
 HandleTestKey
   Stand-in for GameManagerSM: posts the same events it will post.
     w/e/c/p/g = Welcome/SetupGame/Countdown/PlayGame/GameOver
     3/2/1/0   = countdown number,  t = time -1,  s = score +1
 ****************************************************************************/
static void HandleTestKey(char Key)
{
  ES_Event_t E;
  E.EventParam = 0;

  DB_printf("\r\nKey '%c' (in %s): ", Key, StateName(CurrentState));

  switch (Key)
  {
    case 'w': E.EventType = GDS_NEW_STATE; E.EventParam = Welcome;
              DB_printf("go to Welcome\r\n");   break;
    case 'e': E.EventType = GDS_NEW_STATE; E.EventParam = SetupGame;
              DB_printf("go to SetupGame\r\n"); break;
    case 'c': E.EventType = GDS_NEW_STATE; E.EventParam = Countdown;
              DB_printf("go to Countdown\r\n"); break;
    case 'p': E.EventType = GDS_NEW_STATE; E.EventParam = PlayGame;
              DB_printf("go to PlayGame\r\n");  break;
    case 'g': E.EventType = GDS_NEW_STATE; E.EventParam = GameOver;
              DB_printf("go to GameOver\r\n");  break;
    case '3': case '2': case '1': case '0':
      E.EventType = COUNTDOWN; E.EventParam = (uint16_t)(Key - '0');
      DB_printf("countdown %c", Key);
      DB_printf((CurrentState == GDS_Countdown) ? "\r\n"
                : "  (ignored: press c for Countdown first)\r\n");
      break;
    case 't':
      E.EventType = UPDATE_TIME; E.EventParam = (TimeLeft > 0) ? (TimeLeft - 1) : 0;
      DB_printf("time -> %u", E.EventParam);
      DB_printf((CurrentState == GDS_PlayGame) ? "\r\n"
                : "  (stored; shown once you press p)\r\n");
      break;
    case 's':
      E.EventType = UPDATE_SCORE; E.EventParam = Score + 1;
      DB_printf("score -> %u", E.EventParam);
      DB_printf((CurrentState == GDS_PlayGame) ? "\r\n"
                : "  (stored; shown once you press p)\r\n");
      break;
    default:
      DB_printf("not a test key\r\n");
      return;
  }
  PostToGameDisplayService(E);
}
#endif
