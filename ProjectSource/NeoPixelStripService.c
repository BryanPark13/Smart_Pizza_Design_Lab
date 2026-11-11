/****************************************************************************
 Module
   NeoPixelStripService.c

 Revision
   1.1.0

 Description
   Drives two WS2812 (NeoPixel) strips that are daisy-chained on a single
   data wire from SDO2. To the hardware they are one long strip:
     LEDs [0 .. NUM_LEDS_A-1]                     = strip A (wired to PIC)
     LEDs [NUM_LEDS_A .. NUM_LEDS_A+NUM_LEDS_B-1] = strip B (after A's DOUT)
   Each strip has its own pattern/color/level/goal, so they can show
   different things (A = oven gauge, B = cut gauge during PlayGame).

   NPSS does not know about the game. GameDisplayService decides what to
   show and calls NPS_SetPattern() / NPS_SetLevel() / NPS_SetGoal()
   (which post events here).

   Events in:
     NPS_SET_PATTERN [strip | pattern | color]  (packed by NPS_SetPattern)
     NPS_SET_LEVEL   [strip | level 0-255]      (packed by NPS_SetLevel)
     NPS_SET_GOAL    [strip | goal  0-255]      (packed by NPS_SetGoal)
     ES_TIMEOUT      [NEOPIXEL_TIMER]           animation frame tick

 Gauge pattern (NPS_PAT_GAUGE)
   Level and Goal are both 0-255 along the strip and use the SAME LED
   mapping, so what you see always agrees with the numbers:
     Level <  Goal : green LEDs from the start up to Level, goal LED blue
     Level == Goal : same, but the goal LED turns white (perfect)
     Level >  Goal : every lit LED (including the goal) turns red
     Level == 0    : only the blue goal LED

 How the SPI makes NeoPixel timing
   WS2812 bit = ~1.25 us. SPI2 runs at 400 ns/bit (2.5 MHz) and each
   NeoPixel bit is sent as 3 SPI bits:
     NeoPixel 0 -> 100  (0.4 us high, 0.8 us low)
     NeoPixel 1 -> 110  (0.8 us high, 0.4 us low)
   So 1 color byte -> 3 SPI bytes, 1 LED (G,R,B) -> 9 SPI bytes (28.8 us).
   Only SDO2 is used. SCK2 is fixed on RB15 and WILL toggle during a frame,
   so don't use RB15 for anything else.
   The line idles low after a frame (every pattern ends in 0); the
   >300 us of idle before the next frame is the WS2812 latch/reset.

 Notes
   Sending a frame blocks for ~29 us per LED (60 LEDs ~ 1.7 ms). The 16-byte
   enhanced FIFO gives ~51 us of slack, so short ISRs don't glitch it.

 History
 When           Who     What/Why
 -------------- ---     --------
 11/10/26        bp      SPI2 driver, 2 daisy-chained strips, GDS-driven
 11/10/26 11:11  bp      updated structure
 11/09/26 11:11  bp      Initial commit and base structure
****************************************************************************/

/*----------------------------- Include Files -----------------------------*/
#include <xc.h>
#include "ES_Configure.h"
#include "ES_Framework.h"
#include "NeoPixelStripService.h"
#include "PIC32_SPI_HAL.h"

/*----------------------------- Module Defines ----------------------------*/
// ---- Set these to match your hardware ----
#define NUM_LEDS_A        45          // LEDs on strip A (oven gauge)
#define NUM_LEDS_B        45          // LEDs on strip B (slicer gauge)
// Gauges fill from LED 0 of each strip (the end nearest the data input).
// Set to 1 to make that strip fill from its other end instead.
#define REVERSE_A         0
#define REVERSE_B         0
#define NPS_DATA_PIN      SPI_RPB8    // SDO2 pin -> strip A DIN
#define BRIGHTNESS        40          // 0-255 global scale (limits current!)
// ------------------------------------------

#define NUM_LEDS          (NUM_LEDS_A + NUM_LEDS_B)
#define FRAME_MS          30          // animation tick
#define SPI_BIT_NS        400         // 2.5 MHz SPI -> 3 SPI bits per NP bit

#define BLINK_TICKS       10          // 10 x 30 ms = 300 ms on / 300 ms off
#define CHASE_TICKS       3           // chase moves every 90 ms
#define RAINBOW_STEP      3           // hue advance per tick

// Event param packing (shared with NPS_SetPattern / NPS_SetLevel)
//   bits 15-14 strip mask, bits 13-8 pattern, bits 7-0 color or level
#define PARAM_STRIP(p)    (((p) >> 14) & 0x3)
#define PARAM_PATTERN(p)  (((p) >> 8) & 0x3F)
#define PARAM_LOW(p)      ((p) & 0xFF)

/*---------------------------- Module Types -------------------------------*/
typedef struct
{
  uint8_t R, G, B;
} RGB_t;

typedef struct
{
  uint16_t      First;     // index of first LED in the chain
  uint16_t      Count;     // number of LEDs
  NPS_Pattern_t Pattern;
  NPS_Color_t   Color;
  bool          Reverse;   // fill from the far end
  uint8_t       Level;     // for NPS_PAT_GAUGE (0-255)
  uint8_t       Goal;      // for NPS_PAT_GAUGE (0-255)
} Strip_t;

/*---------------------------- Module Functions ---------------------------*/
static void InitNeoPixelSPI(void);
static void ApplyToStrips(uint8_t Mask, ES_Event_t ThisEvent);
static void RenderStrip(const Strip_t *pStrip);
static bool AnyStripAnimated(void);
static uint16_t ToLedIndex(uint8_t Value, uint16_t Count);
static RGB_t GaugeColor(const Strip_t *pStrip, uint16_t j);
static RGB_t Wheel(uint8_t Hue);
static void SendFrame(void);
static void SendColorByte(uint8_t Value);

/*---------------------------- Module Variables ---------------------------*/
static NeoPixelStripServiceState_t CurrentState;
static uint8_t MyPriority;

static Strip_t Strips[2] =
{
  { 0,          NUM_LEDS_A, NPS_PAT_OFF, NPS_BLACK, REVERSE_A, 0, 0 },
  { NUM_LEDS_A, NUM_LEDS_B, NPS_PAT_OFF, NPS_BLACK, REVERSE_B, 0, 0 }
};

static RGB_t   Pixels[NUM_LEDS];   // frame buffer, full-brightness colors
static uint16_t TickCount;         // animation counter
static bool    TimerRunning;

static const RGB_t Palette[NPS_NUM_COLORS] =
{
  [NPS_BLACK]  = {   0,   0,   0 },
  [NPS_RED]    = { 255,   0,   0 },
  [NPS_ORANGE] = { 255,  80,   0 },
  [NPS_YELLOW] = { 255, 180,   0 },
  [NPS_GREEN]  = {   0, 255,   0 },
  [NPS_CYAN]   = {   0, 255, 255 },
  [NPS_BLUE]   = {   0,   0, 255 },
  [NPS_PURPLE] = { 160,   0, 255 },
  [NPS_WHITE]  = { 255, 255, 255 },
};

/*------------------------------ Module Code ------------------------------*/

/****************************************************************************
InitNeoPixelStripService
****************************************************************************/
bool InitNeoPixelStripService(uint8_t Priority)
{
  ES_Event_t ThisEvent;

  MyPriority   = Priority;
  CurrentState = NPSS_InitPState;
  TickCount    = 0;
  TimerRunning = false;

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
NPS_SetPattern / NPS_SetLevel
  Called by other services (GameDisplayService). Packs the request into one
  event and posts it, so all strip work still happens inside NPSS.
****************************************************************************/
bool NPS_SetPattern(NPS_Strip_t Strip, NPS_Pattern_t Pattern,
                    NPS_Color_t Color)
{
  ES_Event_t E;
  E.EventType  = NPS_SET_PATTERN;
  E.EventParam = (uint16_t)(((Strip & 0x3) << 14) |
                            ((Pattern & 0x3F) << 8) | (Color & 0xFF));
  return PostToNeoPixelStripService(E);
}

bool NPS_SetLevel(NPS_Strip_t Strip, uint8_t Level)
{
  ES_Event_t E;
  E.EventType  = NPS_SET_LEVEL;
  E.EventParam = (uint16_t)(((Strip & 0x3) << 14) | Level);
  return PostToNeoPixelStripService(E);
}

bool NPS_SetGoal(NPS_Strip_t Strip, uint8_t Goal)
{
  ES_Event_t E;
  E.EventType  = NPS_SET_GOAL;
  E.EventParam = (uint16_t)(((Strip & 0x3) << 14) | Goal);
  return PostToNeoPixelStripService(E);
}

/****************************************************************************
RunNeoPixelStripService
****************************************************************************/
ES_Event_t RunNeoPixelStripService(ES_Event_t ThisEvent)
{
  ES_Event_t ReturnEvent;
  ReturnEvent.EventType  = ES_NO_EVENT;
  ReturnEvent.EventParam = 0;

  switch (CurrentState)
  {
    case NPSS_InitPState:
    {
      if (ThisEvent.EventType == ES_INIT)
      {
        SendFrame();              // all off at power-up
        CurrentState = NPSS_Running;
      }
    }
    break;

    case NPSS_Running:
    {
      bool Redraw = false;

      if ((ThisEvent.EventType == NPS_SET_PATTERN) ||
          (ThisEvent.EventType == NPS_SET_LEVEL)   ||
          (ThisEvent.EventType == NPS_SET_GOAL))
      {
        ApplyToStrips(PARAM_STRIP(ThisEvent.EventParam), ThisEvent);
        Redraw = true;
      }
      else if ((ThisEvent.EventType == ES_TIMEOUT) &&
               (ThisEvent.EventParam == NEOPIXEL_TIMER))
      {
        TimerRunning = false;
        TickCount++;
        Redraw = true;
      }

      if (Redraw)
      {
        RenderStrip(&Strips[0]);
        RenderStrip(&Strips[1]);
        SendFrame();

        // Keep ticking only while something is animated
        if (AnyStripAnimated())
        {
          if (!TimerRunning)
          {
            ES_Timer_InitTimer(NEOPIXEL_TIMER, FRAME_MS);
            TimerRunning = true;
          }
        }
        else if (TimerRunning)
        {
          ES_Timer_StopTimer(NEOPIXEL_TIMER);
          TimerRunning = false;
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
NeoPixelStripServiceState_t QueryNeoPixelStripService(void)
{
  return CurrentState;
}

/***************************************************************************
 private functions
 ***************************************************************************/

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
 ApplyToStrips
   Applies a SET_PATTERN / SET_LEVEL event to every strip in Mask.
 ****************************************************************************/
static void ApplyToStrips(uint8_t Mask, ES_Event_t ThisEvent)
{
  uint8_t i;

  for (i = 0; i < 2; i++)
  {
    if (Mask & (1u << i))
    {
      if (ThisEvent.EventType == NPS_SET_PATTERN)
      {
        uint8_t Pat = PARAM_PATTERN(ThisEvent.EventParam);
        uint8_t Col = PARAM_LOW(ThisEvent.EventParam);
        if (Pat >= NPS_NUM_PATTERNS) { Pat = NPS_PAT_OFF; }
        if (Col >= NPS_NUM_COLORS)   { Col = NPS_BLACK; }
        if ((Strips[i].Pattern != Pat) || (Strips[i].Color != Col))
        {
          TickCount = 0;   // new look: restart animation (blinks start on)
        }
        Strips[i].Pattern = (NPS_Pattern_t)Pat;
        Strips[i].Color   = (NPS_Color_t)Col;
      }
      else if (ThisEvent.EventType == NPS_SET_LEVEL)
      {
        Strips[i].Level = PARAM_LOW(ThisEvent.EventParam);
      }
      else
      {
        Strips[i].Goal = PARAM_LOW(ThisEvent.EventParam);
      }
    }
  }
}

/****************************************************************************
 RenderStrip
   Fills this strip's section of Pixels[] for the current TickCount.
 ****************************************************************************/
static void RenderStrip(const Strip_t *pStrip)
{
  RGB_t   *pPix = &Pixels[pStrip->First];
  RGB_t    C    = Palette[pStrip->Color];
  RGB_t    Off  = { 0, 0, 0 };
  uint16_t i;
  uint16_t j;
  uint8_t  Offset;

  for (i = 0; i < pStrip->Count; i++)
  {
    // j = position along the gauge as the player sees it
    j = pStrip->Reverse ? (pStrip->Count - 1 - i) : i;

    switch (pStrip->Pattern)
    {
      case NPS_PAT_SOLID:
        pPix[i] = C;
        break;

      case NPS_PAT_BLINK:
        pPix[i] = (((TickCount / BLINK_TICKS) % 2) == 0) ? C : Off;
        break;

      case NPS_PAT_CHASE:
        Offset  = (uint8_t)((TickCount / CHASE_TICKS) % 3);
        pPix[i] = (((j + Offset) % 3) == 0) ? C : Off;
        break;

      case NPS_PAT_RAINBOW:
        pPix[i] = Wheel((uint8_t)((j * 256u / pStrip->Count) +
                                  TickCount * RAINBOW_STEP));
        break;

      case NPS_PAT_GAUGE:
        pPix[i] = GaugeColor(pStrip, j);
        break;

      case NPS_PAT_OFF:
      default:
        pPix[i] = Off;
        break;
    }
  }
}

static bool AnyStripAnimated(void)
{
  uint8_t i;
  for (i = 0; i < 2; i++)
  {
    if ((Strips[i].Pattern == NPS_PAT_BLINK) ||
        (Strips[i].Pattern == NPS_PAT_CHASE) ||
        (Strips[i].Pattern == NPS_PAT_RAINBOW))
    {
      return true;
    }
  }
  return false;
}

/****************************************************************************
 ToLedIndex
   0-255 -> LED index 0..Count-1 (rounded). Used for BOTH level and goal so
   Level == Goal always lands exactly on the goal LED.
 ****************************************************************************/
static uint16_t ToLedIndex(uint8_t Value, uint16_t Count)
{
  return (uint16_t)(((uint32_t)Value * (Count - 1) + 127) / 255);
}

/****************************************************************************
 GaugeColor
   Color of LED j (0 = start of gauge) for the goal-gauge pattern.
 ****************************************************************************/
static RGB_t GaugeColor(const Strip_t *pStrip, uint16_t j)
{
  uint16_t GoalIdx = ToLedIndex(pStrip->Goal, pStrip->Count);
  uint16_t FillIdx = ToLedIndex(pStrip->Level, pStrip->Count);
  bool     IsLit   = (pStrip->Level > 0) && (j <= FillIdx);

  if (pStrip->Level > pStrip->Goal)          // went past the goal
  {
    return IsLit ? Palette[NPS_RED] : Palette[NPS_BLACK];
  }
  if (j == GoalIdx)
  {
    return (pStrip->Level == pStrip->Goal) ? Palette[NPS_WHITE]
                                           : Palette[NPS_BLUE];
  }
  return IsLit ? Palette[NPS_GREEN] : Palette[NPS_BLACK];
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
 SendFrame
   Streams every LED (strip A then strip B) out SDO2 in G-R-B order with
   BRIGHTNESS applied. Blocks ~29 us per LED.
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
  // No explicit reset needed: the line idles low, and the next frame is
  // at least FRAME_MS away (>> 300 us latch time).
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

  for (b = 7; b >= 0; b--)
  {
    Bits = (Bits << 3) | ((Value & (1u << b)) ? 0x6u : 0x4u);
  }

  while (SPI2STATbits.SPITBF) {}
  SPI2BUF = (uint8_t)(Bits >> 16);
  while (SPI2STATbits.SPITBF) {}
  SPI2BUF = (uint8_t)(Bits >> 8);
  while (SPI2STATbits.SPITBF) {}
  SPI2BUF = (uint8_t)Bits;
}
