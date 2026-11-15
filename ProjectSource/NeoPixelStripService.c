/****************************************************************************
 Module
   NeoPixelStripService.c

 Revision
   1.1.0

 Description
   Drives the 90-pixel NeoPixel strip (180 LEDs, wired in pairs, so 90
   addressable pixels) and draws the two game progress bars:

   Pixels PIXEL_COOK_START..PIXEL_COOK_END (default 2..44): COOK bar
     NEW_PIZZA(target ms)  -> clear, one BLUE pixel at the target time
     COOK_TICK_RAW / COOK_TICK(cook ms) -> GREEN fills from the left
                              toward the blue pixel (blue stays visible)
     fill past blue        -> the fill turns RED and keeps growing red;
                              the blue target pixel stays blue
     NO_PIZZA              -> cook bar off
     The bar spans MAX_COOK_DISPLAY_MS (15 s); with 43 pixels one pixel
     is ~0.35 s, and it scales if the bar is resized.

   Pixels PIXEL_CUT_START..PIXEL_CUT_END (default 45..89): CUT bar
     SLICER_READY(N)       -> clear, block N lit BLUE (N = TargetCuts, 2..4)
     ONE_CUT..FOUR_CUT     -> k cuts done: blocks 1..k GREEN, creeping
                              toward the blue block
     more cuts than N      -> the fill turns RED; the blue block stays blue
                              (SlicerSM ends the pizza at N cuts, so this
                              only shows up with the test keys)
     PIZZA_CUT_DONE        -> cut bar off (SlicerSM sends it 3 s after the
                              final cut)
     The bar is split into CUT_NUM_BLOCKS blocks with a 1-pixel gap.

   WELCOME / GAME_OVER clear the whole strip.

 Hardware
   Data in <- RB13 / pin 24 (SDO2 via PPS). SPI2 is used only as a bit
   shifter: at 400 ns per SPI bit, every NeoPixel bit becomes 3 SPI bits
     0 -> 100  (0.4 us high, 0.8 us low)
     1 -> 110  (0.8 us high, 0.4 us low)
   SCK2 is fixed on RB15 (pin 26) and toggles while sending: leave pin 26
   unconnected (this PIC has no DISSCK bit to turn it off).
   The strip needs 5 V; tie its GND to the PIC GND. If the strip ignores
   the 3.3 V data line (first pixel flickers / shows wrong colors), add a
   74AHCT125 level shifter. Do NOT pull RB13 up to 5 V: it is an analog
   pin (AN11) and is not 5 V tolerant.

 Notes
   Sending a frame blocks for ~2.6 ms (810 SPI bytes at 2.5 MHz). The SPI
   FIFO (16 bytes = ~51 us) rides through short interrupts.

 History
 When           Who     What/Why
 -------------- ---     --------
 11/12/26       rs      SPI2 WS2812 driver, cook and cut progress bars
 11/09/26 11:11  bp      Initial commit and base structure of the neo pixel strip service state machine
****************************************************************************/

/*----------------------------- Include Files -----------------------------*/
#include <xc.h>
#include "ES_Configure.h"
#include "ES_Framework.h"
#include "NeoPixelStripService.h"
#include "GameManagerSM.h"
#include "SlicerSM.h"
#include "dbprintf.h"

/*----------------------------- Module Defines ----------------------------*/
// Uncomment for bench testing from the terminal (see HandleTestKey)
// #define NEOPIXEL_TEST_KEYS
// Uncomment to print every event the strip gets (cook ticks excluded)
// #define NEOPIXEL_DEBUG

#define NUM_PIXELS            90u
#define BYTES_PER_PIXEL       3u
#define SPI_BYTES_PER_BYTE    3u     // 8 NeoPixel bits * 3 SPI bits = 24 bits
#define FRAME_BYTES  (NUM_PIXELS * BYTES_PER_PIXEL * SPI_BYTES_PER_BYTE)

// Data pin: SDO2 -> RB13 (pin 24). Other legal free SDO2 pins: RA2 RB8 RB11
#define NP_DATA_TRIS          TRISBbits.TRISB13
#define NP_DATA_LAT           LATBbits.LATB13
#define NP_DATA_ANSEL         ANSELBbits.ANSB13   // RB13 is also AN11
#define NP_DATA_PPS           RPB13R
#define PPS_SDO2              0b0100
#define SPI_BRG_400NS         3u     // 20 MHz / (2 * (3 + 1)) = 2.5 MHz

// ---- Bar positions on the strip: TUNE THESE ----
// Pixel numbers count from 0 at the DIN end; START and END are both lit
// (inclusive). The two bars must not overlap and END must be < NUM_PIXELS.
#define PIXEL_COOK_START      50u    //
#define PIXEL_COOK_END        63u
#define PIXEL_CUT_START       75u
#define PIXEL_CUT_END         82u

// Cook bar: the whole bar spans MAX_COOK_DISPLAY_MS, however long it is
#define COOK_FIRST_PIXEL      PIXEL_COOK_START
#define COOK_NUM_PIXELS       (PIXEL_COOK_END - PIXEL_COOK_START + 1u)
#define MAX_COOK_DISPLAY_MS  15000u  // must match MAX_COOK_DISPLAY_S * 1000 in OvenSM

// Cut bar: split into CUT_NUM_BLOCKS equal blocks, 1 dark pixel after each
#define CUT_FIRST_PIXEL       PIXEL_CUT_START
#define CUT_NUM_PIXELS        (PIXEL_CUT_END - PIXEL_CUT_START + 1u)
#define CUT_NUM_BLOCKS        4u     // SlicerSM MAX_CUTS (ONE..FOUR_CUT)
#define CUT_BLOCK_PITCH       (CUT_NUM_PIXELS / CUT_NUM_BLOCKS)
#define CUT_BLOCK_LEN         (CUT_BLOCK_PITCH - 1u)

#if (PIXEL_COOK_END < PIXEL_COOK_START) || (PIXEL_CUT_END < PIXEL_CUT_START)
#error "NeoPixel: a bar END is before its START"
#endif
#if (PIXEL_COOK_END >= NUM_PIXELS) || (PIXEL_CUT_END >= NUM_PIXELS)
#error "NeoPixel: a bar END is past the end of the strip (NUM_PIXELS)"
#endif
#if !((PIXEL_COOK_END < PIXEL_CUT_START) || (PIXEL_CUT_END < PIXEL_COOK_START))
#error "NeoPixel: cook and cut bars overlap"
#endif
#if (CUT_NUM_PIXELS < (2u * CUT_NUM_BLOCKS))
#error "NeoPixel: cut bar too short, needs at least 2 pixels per block"
#endif

// Brightness: 0..255 per channel. Keep low: 180 LEDs at full white would
// pull ~10 A. These levels are bright enough indoors.
#define LEVEL                 40u

/*------------------------------ Module Types -----------------------------*/
typedef struct
{
  uint8_t R;
  uint8_t G;
  uint8_t B;
} Color_t;

/*---------------------------- Module Functions ---------------------------*/
static void InitStripHardware(void);
static void ShowStrip(void);
static void SetPixel(uint8_t Index, Color_t Color);
static void FillPixels(uint8_t First, uint8_t Count, Color_t Color);
static void ClearStrip(void);
static void DrawCookBar(void);
static void DrawCutBar(void);
static bool HandleGameEvent(ES_Event_t ThisEvent);
#ifdef NEOPIXEL_TEST_KEYS
static void HandleTestKey(char Key);                     
static bool HandlePixelWalkKey(char Key);
#endif

/*---------------------------- Module Variables ---------------------------*/
static NeoPixelStripServiceState_t CurrentState;
static uint8_t MyPriority;

static Color_t Pixels[NUM_PIXELS];
static uint8_t SpiFrame[FRAME_BYTES];

static const Color_t OFF   = { 0, 0, 0 };
static const Color_t RED   = { LEVEL, 0, 0 };
static const Color_t GREEN = { 0, LEVEL, 0 };
static const Color_t BLUE  = { 0, 0, LEVEL };

// Cook bar state
static bool     CookActive;     // a pizza is in play on the cook bar
static bool     CookBurnt;
static uint16_t CookTargetMs;
static uint16_t CookElapsedMs;

// Cut bar state
static uint8_t  CutsNeeded;     // 0 = cut bar off
static uint8_t  CutsDone;

/*------------------------------ Module Code ------------------------------*/

/****************************************************************************
InitNeoPixelStripService
****************************************************************************/
bool InitNeoPixelStripService(uint8_t Priority)
{
  ES_Event_t ThisEvent;

  MyPriority = Priority;

  InitStripHardware();
  CookActive = false;
  CutsNeeded = 0;
  ClearStrip();
  ShowStrip();                       // strip may power up with random colors

  CurrentState = NPSS_InitPState;

  ThisEvent.EventType = ES_INIT;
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
  ReturnEvent.EventType = ES_NO_EVENT;

#ifdef NEOPIXEL_DEBUG
  if ((ThisEvent.EventType != COOK_TICK) &&
      (ThisEvent.EventType != COOK_TICK_RAW) &&
      (ThisEvent.EventType != COOK_TICK_BURNT) &&
      (ThisEvent.EventType != ES_NEW_KEY))
  {
    DB_printf("NeoPixel: event %d param %u state %d\r\n",
              ThisEvent.EventType, ThisEvent.EventParam, CurrentState);
  }
#endif

#ifdef NEOPIXEL_TEST_KEYS
  if (ES_NEW_KEY == ThisEvent.EventType)
  {
      // 'c' / 's' are the pixel walk, everything else the digit test keys
    if (!HandlePixelWalkKey((char)ThisEvent.EventParam))
    {
      HandleTestKey((char)ThisEvent.EventParam);
    }
    return ReturnEvent;
  }
#endif

  // WELCOME and GAME_OVER come from GameManagerSM's ES_PostAll
  if ((WELCOME == ThisEvent.EventType) || (GAME_OVER == ThisEvent.EventType))
  {
    CookActive = false;
    CutsNeeded = 0;
    ClearStrip();
    ShowStrip();
    if (CurrentState != NPSS_InitPState)
    {
      CurrentState = (WELCOME == ThisEvent.EventType) ? NPSS_Welcome
                                                      : NPSS_GameOver;
    }
    return ReturnEvent;
  }

  switch (CurrentState)
  {
    case NPSS_InitPState:
    {
      if (ES_INIT == ThisEvent.EventType)
      {
        CurrentState = NPSS_Welcome;
      }
    }
    break;

    case NPSS_Welcome:      // first game event means a game is running
    case NPSS_PlayGame:
    {
      if (HandleGameEvent(ThisEvent))
      {
        CurrentState = NPSS_PlayGame;
      }
    }
    break;

    case NPSS_GameOver:     // strip stays dark until the next WELCOME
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

/* Updates the bar state for a cook/cut event and redraws.
   Returns true if the event was one of ours. */
static bool HandleGameEvent(ES_Event_t ThisEvent)
{
  switch (ThisEvent.EventType)
  {
    case NEW_PIZZA:                       // param = target cook time, ms
      CookActive    = true;
      CookBurnt     = false;
      CookTargetMs  = ThisEvent.EventParam;
      CookElapsedMs = 0;
      DrawCookBar();
      break;

    case COOK_TICK_RAW:                   // param = cook time so far, ms
    case COOK_TICK:
      CookElapsedMs = ThisEvent.EventParam;
      DrawCookBar();
      break;

    case COOK_TICK_BURNT:
      CookElapsedMs = ThisEvent.EventParam;
      CookBurnt     = true;
      DrawCookBar();
      break;

    case NO_PIZZA:
      CookActive = false;
      DrawCookBar();
      break;

    case SLICER_READY:                    // param = TargetCuts from SlicerSM
      CutsNeeded = (uint8_t)ThisEvent.EventParam;
      if (CutsNeeded > CUT_NUM_BLOCKS)
      {
        CutsNeeded = CUT_NUM_BLOCKS;
      }
      CutsDone = 0;
      DrawCutBar();
      break;

    case ONE_CUT:   CutsDone = 1; DrawCutBar(); break;
    case TWO_CUT:   CutsDone = 2; DrawCutBar(); break;
    case THREE_CUT: CutsDone = 3; DrawCutBar(); break;
    case FOUR_CUT:  CutsDone = 4; DrawCutBar(); break;

    case PIZZA_CUT_DONE:
      CutsNeeded = 0;
      DrawCutBar();
      break;

    default:
      return false;
  }

  ShowStrip();
  return true;
}

/* Cook bar: fill up to the elapsed time (green, red once past the target),
   blue target always on top. */
static void DrawCookBar(void)
{
  FillPixels(COOK_FIRST_PIXEL, COOK_NUM_PIXELS, OFF);
  if (!CookActive)
  {
    return;
  }
  // pixels lit for a time t: t * 45 / 15000, i.e. one pixel per 1/3 s
  uint32_t Filled = ((uint32_t)CookElapsedMs * COOK_NUM_PIXELS) /
                    MAX_COOK_DISPLAY_MS;
  uint32_t Target = ((uint32_t)CookTargetMs * COOK_NUM_PIXELS) /
                    MAX_COOK_DISPLAY_MS;
  if (Filled > COOK_NUM_PIXELS)
  {
    Filled = COOK_NUM_PIXELS;
  }
  if (Target < 1u)
  {
    Target = 1u;
  }
  if (Target > COOK_NUM_PIXELS)
  {
    Target = COOK_NUM_PIXELS;
  }

  // Display rule: once the fill passes the blue target, the whole fill
  // turns red and keeps growing red; the blue target stays blue. (OvenSM
  // only scores it burnt at 1.5x target.)
  Color_t FillColor = ((Filled > Target) || CookBurnt) ? RED : GREEN;

  FillPixels(COOK_FIRST_PIXEL, (uint8_t)Filled, FillColor);
  // the target pixel is the last one lit at exactly the target time
  SetPixel(COOK_FIRST_PIXEL + (uint8_t)Target - 1u, BLUE);
}

/* Cut bar: one block per cut done (green, red once past the goal),
   blue goal block always on top. Same rule as the cook bar. */
static void DrawCutBar(void)
{
  uint8_t Block;
  uint8_t Filled;
  Color_t FillColor;

  FillPixels(CUT_FIRST_PIXEL, CUT_NUM_PIXELS, OFF);
  if (0u == CutsNeeded)
  {
    return;
  }

  Filled    = (CutsDone > CUT_NUM_BLOCKS) ? CUT_NUM_BLOCKS : CutsDone;
  FillColor = (CutsDone > CutsNeeded) ? RED : GREEN;

  for (Block = 0; Block < Filled; Block++)
  {
    FillPixels(CUT_FIRST_PIXEL + Block * CUT_BLOCK_PITCH, CUT_BLOCK_LEN,
               FillColor);
  }
  FillPixels(CUT_FIRST_PIXEL + (CutsNeeded - 1u) * CUT_BLOCK_PITCH,
             CUT_BLOCK_LEN, BLUE);
}

static void SetPixel(uint8_t Index, Color_t Color)
{
  if (Index < NUM_PIXELS)
  {
    Pixels[Index] = Color;
  }
}

static void FillPixels(uint8_t First, uint8_t Count, Color_t Color)
{
  uint8_t i;
  for (i = 0; i < Count; i++)
  {
    SetPixel(First + i, Color);
  }
}

static void ClearStrip(void)
{
  FillPixels(0, NUM_PIXELS, OFF);
}

/* SPI2: 8-bit leader, 400 ns per bit, enhanced buffer, no SDI pin. */
static void InitStripHardware(void)
{
  SPI2CON = 0;                  // off, 8-bit, idle clock low
  (void)SPI2BUF;                // flush receive buffer
  SPI2BRG = SPI_BRG_400NS;
  SPI2STATbits.SPIROV = 0;
  SPI2CONbits.MSTEN  = 1;       // leader
  SPI2CONbits.ENHBUF = 1;       // 16-byte TX FIFO
  SPI2CONbits.DISSDI = 1;       // no input pin needed

  NP_DATA_ANSEL = 0;            // digital
  NP_DATA_LAT  = 0;             // idle low = NeoPixel reset/latch level
  NP_DATA_TRIS = 0;
  NP_DATA_PPS  = PPS_SDO2;

  SPI2CONbits.ON = 1;
}

/* Encode Pixels[] (GRB order, MSB first) and shift it out. */
static void ShowStrip(void)
{
  uint16_t Out = 0;
  uint16_t i;
  uint8_t  c;

  for (i = 0; i < NUM_PIXELS; i++)
  {
    uint8_t Bytes[BYTES_PER_PIXEL];
    Bytes[0] = Pixels[i].G;     // WS2812 wants green first
    Bytes[1] = Pixels[i].R;
    Bytes[2] = Pixels[i].B;

    for (c = 0; c < BYTES_PER_PIXEL; c++)
    {
      uint32_t Pattern = 0;
      int8_t   Bit;
      for (Bit = 7; Bit >= 0; Bit--)
      {
        Pattern = (Pattern << 3) | ((Bytes[c] & (1u << Bit)) ? 0b110 : 0b100);
      }
      SpiFrame[Out++] = (uint8_t)(Pattern >> 16);
      SpiFrame[Out++] = (uint8_t)(Pattern >> 8);
      SpiFrame[Out++] = (uint8_t)Pattern;
    }
  }

  for (i = 0; i < FRAME_BYTES; i++)
  {
    while (SPI2STATbits.SPITBF)
    {
      // wait for room in the FIFO
    }
    SPI2BUF = SpiFrame[i];
    while (!SPI2STATbits.SPIRBE)
    {
      (void)SPI2BUF;            // drain RX so it never overflows
    }
  }
  while (!SPI2STATbits.SRMT)
  {
    // wait for the last bit; line then idles low (>50 us = latch)
  }
  SPI2STATbits.SPIROV = 0;
}

#ifdef NEOPIXEL_TEST_KEYS
/* Bench test without OvenSM / SlicerSM. Digits only, so these never clash
   with the letter test keys in OvenSM / SlicerSM / KnifeSM / GameManagerSM:
   1 new pizza (8 s target)   2 +500 ms cook time (red past blue)
   3 no pizza
   7 slicer ready, 3 cuts     8 one more cut (4th is red)   9 cut done */
static void HandleTestKey(char Key)
{
  static uint16_t TestCookMs = 0;
  static uint8_t  TestCuts   = 0;
  ES_Event_t      E;

  E.EventParam = 0;
  switch (Key)
  {
    case '1': E.EventType = NEW_PIZZA; E.EventParam = 8000; TestCookMs = 0;
              break;
    case '2': if (!CookActive)          // no pizza yet (or strip was
              {                         // cleared): start one first
                ES_Event_t NewPizza = { NEW_PIZZA, 8000 };
                HandleGameEvent(NewPizza);
                TestCookMs = 0;
              }
              TestCookMs += 500;
              E.EventType  = (TestCookMs >= 12000u) ? COOK_TICK_BURNT  // as OvenSM
                                                    : COOK_TICK;
              E.EventParam = TestCookMs;
              break;
    case '3': E.EventType = NO_PIZZA;                   break;
    case '7': E.EventType = SLICER_READY; E.EventParam = 3; TestCuts = 0;
              break;
    case '8': TestCuts++;
              E.EventType = (1u == TestCuts) ? ONE_CUT :
                            (2u == TestCuts) ? TWO_CUT :
                            (3u == TestCuts) ? THREE_CUT :
                            FOUR_CUT;
              break;
    case '9': E.EventType = PIZZA_CUT_DONE;             break;
    default:  return;
  }
  DB_printf("NeoPixel test key '%c'\r\n", Key);
  if (HandleGameEvent(E))
  {
    CurrentState = NPSS_PlayGame;
  }
}

/* Pixel walk: check which strip pixels the two bars actually cover.
     c / C  turn off the current cook pixel, light the next one GREEN
     s / S  turn off the current cut pixel, light the next one BLUE
   Each walk runs START..END of its bar (inclusive) and wraps back to
   START. The first press lights START. The pixel index is printed.
   Returns true if the key was one of these. */
static bool HandlePixelWalkKey(char Key)
{
  static uint8_t CookWalk = PIXEL_COOK_END;   // so the first press -> START
  static uint8_t CutWalk  = PIXEL_CUT_END;

  switch (Key)
  {
    case 'c':
    case 'C':
      SetPixel(CookWalk, OFF);
      CookWalk = (CookWalk >= PIXEL_COOK_END) ? PIXEL_COOK_START
                                              : (uint8_t)(CookWalk + 1u);
      SetPixel(CookWalk, GREEN);
      DB_printf("NeoPixel walk: cook pixel %u (bar %u..%u)\r\n",
                CookWalk, PIXEL_COOK_START, PIXEL_COOK_END);
      break;

    case 's':
    case 'S':
      SetPixel(CutWalk, OFF);
      CutWalk = (CutWalk >= PIXEL_CUT_END) ? PIXEL_CUT_START
                                           : (uint8_t)(CutWalk + 1u);
      SetPixel(CutWalk, BLUE);
      DB_printf("NeoPixel walk: cut pixel %u (bar %u..%u)\r\n",
                CutWalk, PIXEL_CUT_START, PIXEL_CUT_END);
      break;

    default:
      return false;
  }

  ShowStrip();
  return true;
}
#endif