/****************************************************************************
 Module
   NeoPixelStripService.c

 Revision
   1.2.0

 Description
   Drives the WS2812 (NeoPixel) chain on a single data wire from SDO2.
   The chain is 90 LEDs over 0.5 m (LED 0 = end wired to the PIC), split
   by LENGTH into three zones:
     COOK : first COOK_LENGTH_MM (20 cm = 36 LEDs)    LEDs  0..35
     GAP  : unused middle        (15 cm = 27 LEDs)    LEDs 36..62
     CUT  : last  CUT_LENGTH_MM  (15 cm = 27 LEDs)    LEDs 63..89

   NPSS decides what to show by itself from game / oven / slicer events.
   It does NOT talk to GameDisplayService (that is only the LED matrix).

   States
     NPSS_Idle    : rainbow "attract" animation over the whole chain
     NPSS_Playing : COOK and CUT zones are goal gauges, GAP is dark

   Events in (any state)
     WELCOME, GAME_SETUP, GAME_OVER  -> Idle      (from GameManagerSM)
     GAME_START                      -> Playing   (from GameManagerSM)
   Events in (Playing)
     NEW_PIZZA        [target cook time, ms]  cook goal, fill cleared
     COOK_TICK_RAW    [cook time so far, ms]  cook fill
     COOK_TICK        [cook time so far, ms]  cook fill
     COOK_TICK_BURNT  [cook time so far, ms]  cook fill, forced red
     NO_PIZZA                                 cook zone cleared
     NEW_PIZZA_TO_CUT [goal number of cuts]   cut goal, fill cleared
     ONE_CUT..FOUR_CUT                        cut fill = 1..4 cuts
     PIZZA_CUT_DONE                           cut zone cleared
   Events in (Idle)
     ES_TIMEOUT [NEOPIXEL_TIMER]              next animation frame

 Gauge (COOK and CUT zones)
   Goal and fill use the SAME value -> LED mapping, so the LEDs always
   agree with the numbers OvenSM / SlicerSM score with:
     fill <  goal        : green from the start of the zone, goal LED blue
     fill on goal LED    : goal LED turns white ("pull now!")
     fill >  goal        : every lit LED (including the goal) turns red
   Cook scale: 0 .. COOK_FULL_SCALE_MS across the 36 LEDs.
   Cut scale : 0 .. MAX_CUTS across the 27 LEDs.

 How the SPI makes NeoPixel timing
   SPI2 runs at 400 ns/bit (2.5 MHz) and each NeoPixel bit is sent as
   3 SPI bits: 0 -> 100 (0.4 us high), 1 -> 110 (0.8 us high).
   1 LED (G,R,B) = 9 SPI bytes = 28.8 us; 90 LEDs = 2.6 ms (blocking).
   Only SDO2 is used. SCK2 is fixed on RB15 and WILL toggle during a frame,
   so don't use RB15 for anything else. The line idles low between frames,
   which is the WS2812 latch.

 History
 When           Who     What/Why
 -------------- ---     --------
 11/10/26        bp      Standalone: driven by GameManagerSM/OvenSM/SlicerSM
 11/10/26        bp      SPI2 driver, zones by length, goal gauges
 11/09/26 11:11  bp      Initial commit and base structure
****************************************************************************/

/*----------------------------- Include Files -----------------------------*/
#include <xc.h>
#include "ES_Configure.h"
#include "ES_Framework.h"
#include "NeoPixelStripService.h"
#include "PIC32_SPI_HAL.h"
#include "dbprintf.h"

/*----------------------------- Module Defines ----------------------------*/
// Lets you drive the strip from the keyboard (upper-case keys).
// Comment out once GameManagerSM / SlicerSM post the real events.
#define NPSS_TEST_KEYS

// ---- Hardware ----
#define NUM_LEDS          90          // total LEDs in the chain
#define STRIP_LENGTH_MM   500         // physical length of those LEDs
#define COOK_LENGTH_MM    200         // first 20 cm -> cooking gauge
#define CUT_LENGTH_MM     150         // last 15 cm  -> cutting gauge
#define NPS_DATA_PIN      SPI_RPB8    // SDO2 pin -> first LED's DIN
#define BRIGHTNESS        40          // 0-255 global scale (limits current!)
// Gauges fill starting at the zone's LED nearest the PIC. Set to 1 to make
// that zone fill from its other end instead.
#define REVERSE_COOK      0
#define REVERSE_CUT       0

// ---- Game scales (keep in sync with OvenSM.c / SlicerSM.c) ----
#define COOK_FULL_SCALE_MS  15000u    // = MAX_COOK_DISPLAY_S in OvenSM.c
#define MAX_CUTS            4u        // ONE_CUT .. FOUR_CUT

// ---- Derived zone layout (90 LEDs / 500 mm = 5.56 mm per LED) ----
#define MM_TO_LEDS(mm)    (((mm) * NUM_LEDS + STRIP_LENGTH_MM / 2) / \
                           STRIP_LENGTH_MM)
#define COOK_FIRST        0
#define COOK_COUNT        MM_TO_LEDS(COOK_LENGTH_MM)           // 36
#define CUT_COUNT         MM_TO_LEDS(CUT_LENGTH_MM)            // 27
#define CUT_FIRST         (NUM_LEDS - CUT_COUNT)               // 63
#if (COOK_COUNT + CUT_COUNT) > NUM_LEDS
#error "Cook + cut zones are longer than the strip"
#endif

// ---- Timing ----
#define FRAME_MS          30          // idle animation tick
#define RAINBOW_STEP      3           // hue advance per tick
#define SPI_BIT_NS        400         // 2.5 MHz SPI -> 3 SPI bits per NP bit
#define SPI_STUCK_SPINS   40000u      // ~1 ms of polling at 40 MHz

/*---------------------------- Module Types -------------------------------*/
typedef struct
{
  uint8_t R, G, B;
} RGB_t;

typedef struct
{
  uint16_t First;      // first LED of the zone in the chain
  uint16_t Count;      // LEDs in the zone
  bool     Reverse;    // fill from the far end
  uint16_t FullScale;  // value that maps to the last LED
  bool     Active;     // false = zone dark (no pizza)
  uint16_t Goal;       // same units as FullScale
  uint16_t Fill;       // same units as FullScale (0 = nothing lit)
  bool     ForceRed;   // e.g. OvenSM says burnt
} Gauge_t;

/*---------------------------- Module Functions ---------------------------*/
static void EnterIdle(void);
static void EnterPlaying(void);
static bool HandlePlayEvent(ES_Event_t ThisEvent);
static void GaugeNewGoal(Gauge_t *pG, uint16_t Goal);
static void GaugeClear(Gauge_t *pG);
static void RenderIdle(void);
static void RenderPlaying(void);
static void RenderGauge(const Gauge_t *pG);
static uint16_t ToLedIndex(const Gauge_t *pG, uint16_t Value);
static RGB_t Wheel(uint8_t Hue);
static void InitNeoPixelSPI(void);
static void SendFrame(void);
static void SendColorByte(uint8_t Value);
static bool WaitForRoom(void);
#ifdef NPSS_TEST_KEYS
static void HandleTestKey(char Key);
#endif

/*---------------------------- Module Variables ---------------------------*/
static NeoPixelStripServiceState_t CurrentState;
static uint8_t MyPriority;

static Gauge_t CookGauge =
  { COOK_FIRST, COOK_COUNT, REVERSE_COOK, COOK_FULL_SCALE_MS, false, 0, 0, false };
static Gauge_t CutGauge =
  { CUT_FIRST,  CUT_COUNT,  REVERSE_CUT,  MAX_CUTS,           false, 0, 0, false };

static RGB_t    Pixels[NUM_LEDS];   // frame buffer, full-brightness colors
static uint16_t TickCount;          // idle animation counter
static bool     SpiStuck = false;   // SPI2 never drained -> stop sending

static const RGB_t OFF   = {   0,   0,   0 };
static const RGB_t RED   = { 255,   0,   0 };
static const RGB_t GREEN = {   0, 255,   0 };
static const RGB_t BLUE  = {   0,   0, 255 };
static const RGB_t WHITE = { 255, 255, 255 };

/*------------------------------ Module Code ------------------------------*/

/****************************************************************************
InitNeoPixelStripService
****************************************************************************/
bool InitNeoPixelStripService(uint8_t Priority)
{
  ES_Event_t ThisEvent;

  MyPriority   = Priority;
  CurrentState = NPSS_InitPState;

  InitNeoPixelSPI();

  ThisEvent.EventType  = ES_INIT;
  ThisEvent.EventParam = 0;
  return ES_PostToService(MyPriority, ThisEvent);
}

/****************************************************************************
PostToNeoPixelStripService
****************************************************************************/
bool PostToNeoPixelStripService(ES_Event_t ThisEvent)
{
  return ES_PostToService(MyPriority, ThisEvent);
}

/****************************************************************************
RunNeoPixelStripService
****************************************************************************/
ES_Event_t RunNeoPixelStripService(ES_Event_t ThisEvent)
{
  ES_Event_t ReturnEvent;
  ReturnEvent.EventType  = ES_NO_EVENT;
  ReturnEvent.EventParam = 0;

#ifdef NPSS_TEST_KEYS
  if (ThisEvent.EventType == ES_NEW_KEY)
  {
    HandleTestKey((char)ThisEvent.EventParam);
    return ReturnEvent;
  }
#endif

  /* --- Game flow from GameManagerSM, accepted in every state ----------- */
  switch (ThisEvent.EventType)
  {
    case WELCOME:
    case GAME_SETUP:
    case GAME_OVER:
      if (CurrentState != NPSS_Idle)
      {
        EnterIdle();
      }
      return ReturnEvent;

    case GAME_START:
      EnterPlaying();
      return ReturnEvent;

    default:
      break;
  }

  /* --- State-specific ------------------------------------------------- */
  switch (CurrentState)
  {
    case NPSS_InitPState:
    {
      if (ThisEvent.EventType == ES_INIT)
      {
        DB_printf("NPSS: running, %u LEDs on SDO2\r\n", NUM_LEDS);
#ifdef NPSS_TEST_KEYS
        DB_printf("\r\nNPSS test keys: W=idle G=game start\r\n");
        DB_printf("  P=new pizza (8 s)  C=cook +500 ms  N=no pizza\r\n");
        DB_printf("  X=new pizza to cut (goal 3)  K=one more cut  D=cut done\r\n\r\n");
#endif
        EnterIdle();     // GameManagerSM starts in Welcome
      }
    }
    break;

    case NPSS_Idle:
    {
      if ((ThisEvent.EventType == ES_TIMEOUT) &&
          (ThisEvent.EventParam == NEOPIXEL_TIMER))
      {
        TickCount++;
        RenderIdle();
        SendFrame();
        ES_Timer_InitTimer(NEOPIXEL_TIMER, FRAME_MS);
      }
    }
    break;

    case NPSS_Playing:
    {
      if (HandlePlayEvent(ThisEvent))
      {
        RenderPlaying();
        SendFrame();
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
NeoPixelStripServiceState_t QueryNeoPixelStripService(void)
{
  return CurrentState;
}

/***************************************************************************
 private functions
 ***************************************************************************/

/****************************************************************************
 EnterIdle / EnterPlaying
   Entry actions. The only places CurrentState changes (after init).
 ****************************************************************************/
static void EnterIdle(void)
{
  CurrentState = NPSS_Idle;
  TickCount    = 0;
  RenderIdle();
  SendFrame();
  ES_Timer_InitTimer(NEOPIXEL_TIMER, FRAME_MS);
}

static void EnterPlaying(void)
{
  CurrentState = NPSS_Playing;
  ES_Timer_StopTimer(NEOPIXEL_TIMER);
  GaugeClear(&CookGauge);     // gauges appear on NEW_PIZZA / NEW_PIZZA_TO_CUT
  GaugeClear(&CutGauge);
  RenderPlaying();
  SendFrame();
}

/****************************************************************************
 HandlePlayEvent
   Updates the gauges from OvenSM / SlicerSM events.
   Returns true if the strip needs redrawing.
 ****************************************************************************/
static bool HandlePlayEvent(ES_Event_t ThisEvent)
{
  switch (ThisEvent.EventType)
  {
    /* ---- Oven -> cook gauge ---- */
    case NEW_PIZZA:
      GaugeNewGoal(&CookGauge, ThisEvent.EventParam);
      return true;

    case COOK_TICK_RAW:
    case COOK_TICK:
      CookGauge.Fill = ThisEvent.EventParam;
      return true;

    case COOK_TICK_BURNT:
      CookGauge.Fill     = ThisEvent.EventParam;
      CookGauge.ForceRed = true;
      return true;

    case NO_PIZZA:
      GaugeClear(&CookGauge);
      return true;

    /* ---- Slicer -> cut gauge ---- */
    case NEW_PIZZA_TO_CUT:
      GaugeNewGoal(&CutGauge, ThisEvent.EventParam);
      return true;

    case ONE_CUT:   CutGauge.Fill = 1; return true;
    case TWO_CUT:   CutGauge.Fill = 2; return true;
    case THREE_CUT: CutGauge.Fill = 3; return true;
    case FOUR_CUT:  CutGauge.Fill = 4; return true;

    case PIZZA_CUT_DONE:
      GaugeClear(&CutGauge);
      return true;

    default:
      return false;
  }
}

static void GaugeNewGoal(Gauge_t *pG, uint16_t Goal)
{
  pG->Active   = true;
  pG->Goal     = (Goal > pG->FullScale) ? pG->FullScale : Goal;
  pG->Fill     = 0;
  pG->ForceRed = false;
}

static void GaugeClear(Gauge_t *pG)
{
  pG->Active   = false;
  pG->Fill     = 0;
  pG->ForceRed = false;
}

/****************************************************************************
 RenderIdle
   Rainbow over the whole chain, rotating with TickCount.
 ****************************************************************************/
static void RenderIdle(void)
{
  uint16_t i;
  for (i = 0; i < NUM_LEDS; i++)
  {
    Pixels[i] = Wheel((uint8_t)((i * 256u / NUM_LEDS) +
                                TickCount * RAINBOW_STEP));
  }
}

/****************************************************************************
 RenderPlaying
   Everything dark, then draw the two gauges on top (GAP stays dark).
 ****************************************************************************/
static void RenderPlaying(void)
{
  uint16_t i;
  for (i = 0; i < NUM_LEDS; i++)
  {
    Pixels[i] = OFF;
  }
  RenderGauge(&CookGauge);
  RenderGauge(&CutGauge);
}

/****************************************************************************
 RenderGauge
   Draws one goal gauge into its zone of Pixels[].
 ****************************************************************************/
static void RenderGauge(const Gauge_t *pG)
{
  uint16_t i;
  uint16_t j;              // position along the gauge (0 = start)
  uint16_t GoalIdx;
  uint16_t FillIdx;
  bool     AnyLit;
  bool     Over;
  RGB_t    C;

  if (!pG->Active)
  {
    return;                // zone stays dark
  }

  GoalIdx = ToLedIndex(pG, pG->Goal);
  FillIdx = ToLedIndex(pG, pG->Fill);
  AnyLit  = (pG->Fill > 0);
  Over    = pG->ForceRed || (pG->Fill > pG->Goal);

  for (j = 0; j < pG->Count; j++)
  {
    bool IsLit = AnyLit && (j <= FillIdx);

    if (Over)
    {
      C = IsLit ? RED : OFF;
    }
    else if (j == GoalIdx)
    {
      C = (AnyLit && (FillIdx == GoalIdx)) ? WHITE : BLUE;
    }
    else
    {
      C = IsLit ? GREEN : OFF;
    }

    i = pG->Reverse ? (pG->Count - 1 - j) : j;
    Pixels[pG->First + i] = C;
  }
}

/****************************************************************************
 ToLedIndex
   Value (0..FullScale) -> LED index 0..Count-1, rounded. Used for BOTH
   goal and fill so the same value always lands on the same LED.
 ****************************************************************************/
static uint16_t ToLedIndex(const Gauge_t *pG, uint16_t Value)
{
  if (Value >= pG->FullScale)
  {
    return pG->Count - 1;
  }
  return (uint16_t)(((uint32_t)Value * (pG->Count - 1) + pG->FullScale / 2)
                    / pG->FullScale);
}

/****************************************************************************
 Wheel
   Hue 0-255 -> red -> green -> blue -> red.
 ****************************************************************************/
static RGB_t Wheel(uint8_t Hue)
{
  RGB_t C;
  if (Hue < 85)
  {
    C.R = 255 - Hue * 3; C.G = Hue * 3;       C.B = 0;
  }
  else if (Hue < 170)
  {
    Hue -= 85;
    C.R = 0;             C.G = 255 - Hue * 3; C.B = Hue * 3;
  }
  else
  {
    Hue -= 170;
    C.R = Hue * 3;       C.G = 0;             C.B = 255 - Hue * 3;
  }
  return C;
}

/****************************************************************************
 InitNeoPixelSPI
   SPI2 leader, 8-bit, 400 ns bit time, enhanced buffer, no SS, SDO only.
 ****************************************************************************/
static void InitNeoPixelSPI(void)
{
  SPISetup_BasicConfig(SPI_SPI2);
  SPISetup_SetLeader(SPI_SPI2, SPI_SMP_MID);
  SPISetup_MapSSOutput(SPI_SPI2, SPI_NO_PIN);     // NeoPixels have no SS
  SPISetup_MapSDOutput(SPI_SPI2, NPS_DATA_PIN);
  SPISetup_SetClockIdleState(SPI_SPI2, SPI_CLK_LO);
  SPISetup_SetActiveEdge(SPI_SPI2, SPI_FIRST_EDGE);
  SPISetup_SetXferWidth(SPI_SPI2, SPI_8BIT);
  SPISetEnhancedBuffer(SPI_SPI2, true);
  SPISetup_SetBitTime(SPI_SPI2, SPI_BIT_NS);       // BRG = 3 -> 2.5 MHz
  SPISetup_EnableSPI(SPI_SPI2);
}

/****************************************************************************
 SendFrame
   Streams every LED out SDO2 in G-R-B order with BRIGHTNESS applied.
   Blocks ~29 us per LED (~2.6 ms for 90).
 ****************************************************************************/
static void SendFrame(void)
{
  uint16_t i;

  for (i = 0; i < NUM_LEDS; i++)
  {
    SendColorByte((uint8_t)(((uint16_t)Pixels[i].G * BRIGHTNESS) / 255));
    SendColorByte((uint8_t)(((uint16_t)Pixels[i].R * BRIGHTNESS) / 255));
    SendColorByte((uint8_t)(((uint16_t)Pixels[i].B * BRIGHTNESS) / 255));
  }
}

/****************************************************************************
 SendColorByte
   Expands 8 NeoPixel bits into 24 SPI bits (1->110, 0->100), MSB first,
   and queues them as 3 bytes, waiting only while the FIFO is full.
 ****************************************************************************/
static void SendColorByte(uint8_t Value)
{
  uint32_t Bits = 0;
  int8_t   b;

  if (SpiStuck)
  {
    return;               // SPI2 isn't shifting; don't hang the framework
  }

  for (b = 7; b >= 0; b--)
  {
    Bits = (Bits << 3) | ((Value & (1u << b)) ? 0x6u : 0x4u);
  }

  if (WaitForRoom()) { SPI2BUF = (uint8_t)(Bits >> 16); }
  if (WaitForRoom()) { SPI2BUF = (uint8_t)(Bits >> 8);  }
  if (WaitForRoom()) { SPI2BUF = (uint8_t)Bits;         }
}

/****************************************************************************
 WaitForRoom
   Waits for space in the SPI2 TX FIFO. A byte takes 3.2 us to shift out,
   so if there's still no room after ~1 ms SPI2 is not running: report it
   once and stop sending, instead of freezing every other service.
 ****************************************************************************/
static bool WaitForRoom(void)
{
  uint32_t Spins = 0;

  while (SPI2STATbits.SPITBF)
  {
    if (++Spins > SPI_STUCK_SPINS)
    {
      SpiStuck = true;
      DB_printf("NPSS: SPI2 TX stuck (SPI2CON=0x%x) - strip disabled\r\n",
                (unsigned)SPI2CON);
      return false;
    }
  }
  return true;
}

#ifdef NPSS_TEST_KEYS
/****************************************************************************
 HandleTestKey
   Stand-in for GameManagerSM / OvenSM / SlicerSM: posts the same events
   they will post. Upper-case so it doesn't clash with other test keys.
 ****************************************************************************/
static void HandleTestKey(char Key)
{
  ES_Event_t E;
  E.EventParam = 0;

  switch (Key)
  {
    case 'W': E.EventType = WELCOME;    break;
    case 'G': E.EventType = GAME_START; break;
    case 'P': E.EventType = NEW_PIZZA;  E.EventParam = 8000; break;
    case 'C':
      E.EventType  = COOK_TICK;
      E.EventParam = CookGauge.Fill + 500;
      break;
    case 'N': E.EventType = NO_PIZZA;   break;
    case 'X': E.EventType = NEW_PIZZA_TO_CUT; E.EventParam = 3; break;
    case 'K':
      switch (CutGauge.Fill)
      {
        case 0:  E.EventType = ONE_CUT;   break;
        case 1:  E.EventType = TWO_CUT;   break;
        case 2:  E.EventType = THREE_CUT; break;
        default: E.EventType = FOUR_CUT;  break;
      }
      break;
    case 'D': E.EventType = PIZZA_CUT_DONE; break;
    default:
      return;
  }
  DB_printf("NPSS key '%c' -> event %u param %u\r\n",
            Key, E.EventType, E.EventParam);
  PostToNeoPixelStripService(E);
}
#endif
