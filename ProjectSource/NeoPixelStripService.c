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
                              toward the blue pixel
     fill reaches blue     -> the blue pixel turns GREEN
     fill past blue        -> the whole fill, target included, turns RED
                              and keeps growing red
     NO_PIZZA              -> cook bar off
     The bar spans MAX_COOK_DISPLAY_MS (12 s); with 13 pixels one pixel
     is ~0.92 s, and it scales if the bar is resized.

   Pixels PIXEL_CUT_START..PIXEL_CUT_END (default 45..89): CUT bar
     SLICER_READY(N)       -> clear, block N lit BLUE (N = TargetCuts, 2..4)
     ONE_CUT..FOUR_CUT     -> k cuts done: blocks 1..k GREEN, creeping
                              toward the blue block
     N cuts                -> the blue block turns GREEN
     more cuts than N      -> the whole fill, goal block included, turns RED
                              (SlicerSM ends the pizza at N cuts, so this
                              only shows up with the test keys)
     PIZZA_CUT_DONE        -> cut bar off (SlicerSM sends it 1.5-3 s after the
                              final cut)
     The bar is split into CUT_NUM_BLOCKS blocks sized by CUT_BLOCK_LEN1..4,
     with CUT_GAP_PIXELS dark pixels only between blocks.

   Pixels PIXEL_OVEN_START..PIXEL_OVEN_END (the last 15): OVEN fire
     While OvenSM is cooking (StillRaw / Cooking / Burnt) these flicker
     like flames (see the FIRE_ defines); off once the pan comes out.

   WELCOME starts a rainbow scrolling through the visible pixels only
   (cook bar -> cut bar -> oven as one continuous rainbow, hidden pixels
   off; see the RAINBOW_ defines). It stops when GameManagerSM leaves
   Welcome or the first game event arrives.

   GAME_OVER (end of a played game) clears the bars and starts a
   celebration sparkle on the visible pixels until GameManagerSM leaves
   GameOver (see the SPARKLE_ defines). An inactivity GAME_OVER (param 0)
   just leaves the strip dark.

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
#include "OvenSM.h"
#include "dbprintf.h"
#include <stdlib.h>                 // rand() for the fire flicker

/*----------------------------- Module Defines ----------------------------*/
// Uncomment for bench testing from the terminal (see HandleTestKey)
#define NEOPIXEL_TEST_KEYS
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
#define PIXEL_COOK_START      1u   
#define PIXEL_COOK_END        13u
#define PIXEL_CUT_START       24u
#define PIXEL_CUT_END         33u
// Oven fire: the last OVEN_NUM_PIXELS pixels of the strip, inside the oven
#define OVEN_NUM_PIXELS       25u
#define PIXEL_OVEN_START      (NUM_PIXELS - OVEN_NUM_PIXELS)   // 75
#define PIXEL_OVEN_END        (NUM_PIXELS - 1u)                // 89

// Cook bar: the whole bar spans MAX_COOK_DISPLAY_MS, however long it is
#define COOK_FIRST_PIXEL      PIXEL_COOK_START
#define COOK_NUM_PIXELS       (PIXEL_COOK_END - PIXEL_COOK_START + 1u)
#define MAX_COOK_DISPLAY_MS  12000u  // must match MAX_COOK_DISPLAY_S * 1000 in OvenSM

// Cut bar: one block per cut, sizes set by hand (TUNE CUT_BLOCK_LENx),
// with CUT_GAP_PIXELS dark pixels only BETWEEN blocks. Blocks start at
// PIXEL_CUT_START; the sizes plus gaps must fit in the bar.
// Now 3,2,3,2 with no gap = exactly the 10 pixels 24..33:
//   24 25 26 27 28 29 30 31 32 33
//    1  1  1  2  2  3  3  3  4  4
#define CUT_FIRST_PIXEL       PIXEL_CUT_START
#define CUT_NUM_PIXELS        (PIXEL_CUT_END - PIXEL_CUT_START + 1u)
#define CUT_NUM_BLOCKS        4u     // SlicerSM MAX_CUTS (ONE..FOUR_CUT)
#define CUT_BLOCK_LEN1        3u     // pixels for cut 1
#define CUT_BLOCK_LEN2        2u     // pixels for cut 2
#define CUT_BLOCK_LEN3        3u     // pixels for cut 3
#define CUT_BLOCK_LEN4        2u     // pixels for cut 4
#define CUT_GAP_PIXELS        0u     // dark pixels between blocks
#define CUT_USED_PIXELS       (CUT_BLOCK_LEN1 + CUT_BLOCK_LEN2 + CUT_BLOCK_LEN3 + \
                               CUT_BLOCK_LEN4 + (CUT_NUM_BLOCKS - 1u) * CUT_GAP_PIXELS)

#if (PIXEL_COOK_END < PIXEL_COOK_START) || (PIXEL_CUT_END < PIXEL_CUT_START)
#error "NeoPixel: a bar END is before its START"
#endif
#if (PIXEL_COOK_END >= NUM_PIXELS) || (PIXEL_CUT_END >= NUM_PIXELS)
#error "NeoPixel: a bar END is past the end of the strip (NUM_PIXELS)"
#endif
#if !((PIXEL_COOK_END < PIXEL_CUT_START) || (PIXEL_CUT_END < PIXEL_COOK_START))
#error "NeoPixel: cook and cut bars overlap"
#endif
#if (PIXEL_OVEN_START <= PIXEL_COOK_END) || (PIXEL_OVEN_START <= PIXEL_CUT_END)
#error "NeoPixel: oven pixels overlap the cook or cut bar"
#endif
#if (CUT_USED_PIXELS > CUT_NUM_PIXELS)
#error "NeoPixel: CUT_BLOCK_LEN1..4 plus the gaps don't fit in the cut bar"
#endif
#if (CUT_BLOCK_LEN1 == 0) || (CUT_BLOCK_LEN2 == 0) || (CUT_BLOCK_LEN3 == 0) || (CUT_BLOCK_LEN4 == 0)
#error "NeoPixel: every cut block needs at least 1 pixel"
#endif

// Brightness: 0..255 per channel. Keep low: 180 LEDs at full white would
// pull ~10 A. These levels are bright enough indoors.
#define LEVEL                 40u

// ---- Welcome rainbow: TUNE THESE ----
// While GameManagerSM is in Welcome, a rainbow scrolls along the strip.
// Each frame the colors shift RAINBOW_HUE_STEP (out of 256 = one full
// color cycle), so one cycle takes 256 / STEP * FRAME_MS (~2.6 s here).
// Each frame blocks ~2.6 ms to send, so keep FRAME_MS well above that.
#define RAINBOW_FRAME_MS      30u    // ms between frames (30 ~ 33 fps)
#define RAINBOW_HUE_STEP      3u     // hue shift per frame: bigger = faster
// Only the visible pixels (cook bar, then cut bar, then oven) are lit; the
// rainbow runs through them as one continuous strip, skipping the hidden
// pixels in between, which stay off.
#define RAINBOW_VISIBLE_PIXELS (COOK_NUM_PIXELS + CUT_NUM_PIXELS + OVEN_NUM_PIXELS)
#define RAINBOW_SPAN_PIXELS   RAINBOW_VISIBLE_PIXELS // visible pixels per full rainbow (smaller = more repeats)
#define RAINBOW_LEVEL         LEVEL  // brightness 0..255

// Power-up stagger: keep the strip dark this long after reset so its current
// doesn't add to the servos parking (knife at 0 ms, treat at 500 ms). Their
// combined inrush can sag the shared 5 V and reset the PIC.
#define STRIP_STARTUP_DELAY_MS 1000u

// ---- Oven fire: TUNE THESE ----
// While OvenSM is cooking (StillRaw / Cooking / Burnt) the oven pixels show
// a flickering fire: random sparks at the base heat up, rise and cool off.
#define FIRE_FRAME_MS         40u    // ms between frames (~25 fps)
#define FIRE_COOLING          55u    // higher = shorter, calmer flames (20..100)
#define FIRE_SPARKING         120u   // chance of a new spark per frame, /255 (50..200)
#define FIRE_LEVEL            60u    // brightness 0..255 at the hottest point
#define FIRE_BASE_AT_START    1      // 1: base of the flame at PIXEL_OVEN_START,
                                     // 0: base at PIXEL_OVEN_END

// ---- Game-over celebration sparkle: TUNE THESE ----
// Random visible pixels flash gold or white and fade out, like fireworks,
// for the whole GameOver hold. Each gold sparkle varies a little between
// deep gold and pale yellow so it shimmers.
#define SPARKLE_FRAME_MS      40u    // ms between frames (~25 fps)
#define SPARKLE_START_DELAY_MS 1500u // wait after GAME_OVER before sparkling, so
                                     // the game-over sound and treat servo start
                                     // first (less load on the shared 5 V)
#define SPARKLE_NEW_PER_FRAME 2u     // new sparkles started each frame: more = busier
#define SPARKLE_FADE          215u   // brightness kept per frame, /256: lower = shorter flashes
#define SPARKLE_WHITE_CHANCE  64u    // chance a sparkle is white, /255 (rest are gold)
#define SPARKLE_GOLD_G_MIN    120u   // gold green 0..255 at full red: lower = deeper/orange
#define SPARKLE_GOLD_G_MAX    190u   //   higher = paler yellow (random in between)
#define SPARKLE_LEVEL         60u    // peak brightness 0..255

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
static uint8_t CutBlockLen(uint8_t Block);
static uint8_t CutBlockStart(uint8_t Block);
static bool HandleGameEvent(ES_Event_t ThisEvent);
static void StartRainbow(void);
static void StopRainbow(void);
static void DrawRainbowFrame(void);
static Color_t HueToColor(uint8_t Hue);
static bool IsOvenCooking(void);
static void StartFire(void);
static void StopFire(void);
static void DrawFireFrame(void);
static Color_t HeatToColor(uint8_t Heat);
static uint8_t VisiblePixel(uint8_t k);
static void StartSparkle(void);
static void DrawSparkleFrame(void);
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

// Welcome rainbow state
static bool     RainbowOn;
static bool     PowerUpDone;    // false until STRIP_STARTUP_DELAY_MS has passed
static uint8_t  RainbowOffset;  // hue of pixel 0; wraps at 256

// Oven fire state
static bool     FireOn;
static uint8_t  FireHeat[OVEN_NUM_PIXELS];  // 0 cold .. 255 white hot; [0] = base

// Game-over sparkle state, one entry per visible pixel (cook, cut, oven)
static bool     SparkleOn;
static Color_t  SparkleColor[RAINBOW_VISIBLE_PIXELS]; // full-brightness color
static uint8_t  SparkleBright[RAINBOW_VISIBLE_PIXELS]; // 0 off .. 255 peak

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
  RainbowOn  = false;
  FireOn     = false;
  SparkleOn  = false;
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
    if (RainbowOn)
    {
      StopRainbow();        // test keys draw on a dark strip
    }
    if (!HandlePixelWalkKey((char)ThisEvent.EventParam))
    {
      HandleTestKey((char)ThisEvent.EventParam);
    }
    return ReturnEvent;
  }
#endif

  // Animation frame timer: shared by the welcome rainbow, the oven fire and
  // the game-over sparkle (only one runs at a time)
  if ((ES_TIMEOUT == ThisEvent.EventType) &&
      (NEOPIXEL_ANIM_TIMER == ThisEvent.EventParam))
  {
    PowerUpDone = true;     // first frame timeout ends the power-up hold
    if (RainbowOn)
    {
      if (QueryGameManagerSM() == Welcome)
      {
        DrawRainbowFrame();
        ES_Timer_InitTimer(NEOPIXEL_ANIM_TIMER, RAINBOW_FRAME_MS);
      }
      else
      {
        StopRainbow();      // game is being set up: strip off until it starts
      }
    }
    else if (FireOn)
    {
      if (IsOvenCooking())
      {
        DrawFireFrame();
        ES_Timer_InitTimer(NEOPIXEL_ANIM_TIMER, FIRE_FRAME_MS);
      }
      else
      {
        StopFire();         // pan came out: oven goes dark
      }
    }
    else if (SparkleOn)
    {
      if (QueryGameManagerSM() == GameOver)
      {
        DrawSparkleFrame();
        ES_Timer_InitTimer(NEOPIXEL_ANIM_TIMER, SPARKLE_FRAME_MS);
      }
      else
      {
        SparkleOn = false;  // hold is over; WELCOME restarts the rainbow
        StopRainbow();      // (stops the timer and blanks the strip)
      }
    }
    return ReturnEvent;
  }

  // Cook ticks only arrive while OvenSM is cooking: light the fire
  if (!FireOn && !RainbowOn &&
      ((COOK_TICK_RAW == ThisEvent.EventType) ||
       (COOK_TICK == ThisEvent.EventType) ||
       (COOK_TICK_BURNT == ThisEvent.EventType)) &&
      IsOvenCooking())
  {
    StartFire();            // then fall through so the cook bar updates too
  }

  // WELCOME and GAME_OVER come from GameManagerSM's ES_PostAll
  if ((WELCOME == ThisEvent.EventType) || (GAME_OVER == ThisEvent.EventType))
  {
    CookActive = false;
    CutsNeeded = 0;
    FireOn     = false;
    SparkleOn  = false;
    StopRainbow();          // stops the shared anim timer, clears the strip
    if (CurrentState != NPSS_InitPState)
    {
      CurrentState = (WELCOME == ThisEvent.EventType) ? NPSS_Welcome
                                                      : NPSS_GameOver;
    }
    if (WELCOME == ThisEvent.EventType)
    {
      StartRainbow();
    }
    else if (ThisEvent.EventParam > 0u)
    {
      StartSparkle();       // game played to the end (param 1): celebrate
    }
    // GAME_OVER with param 0 = inactivity timeout: strip stays dark
    return ReturnEvent;
  }

  switch (CurrentState)
  {
    case NPSS_InitPState:
    {
      if (ES_INIT == ThisEvent.EventType)
      {
        CurrentState = NPSS_Welcome;
        StartRainbow();     // in case WELCOME was posted before ES_INIT ran
      }
    }
    break;

    case NPSS_Welcome:      // first game event means a game is running
    case NPSS_PlayGame:
    {
      if (HandleGameEvent(ThisEvent))   // also ends the rainbow if it runs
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

  if (RainbowOn)
  {
    // first game event while the rainbow runs: drop the rainbow and redraw
    // just the bars on a dark strip
    RainbowOn = false;
    ES_Timer_StopTimer(NEOPIXEL_ANIM_TIMER);
    ClearStrip();
    DrawCookBar();
    DrawCutBar();
  }
  ShowStrip();
  return true;
}

/* Welcome rainbow: start scrolling from the current offset */
static void StartRainbow(void)
{
  RainbowOn = true;
  if (!PowerUpDone)
  {
    // Just powered up: stay dark until STRIP_STARTUP_DELAY_MS after reset.
    // The frame timer's timeout then draws the first frame. (The ES clock
    // starts at 0 on reset, so GetTime is the time since power-up here.)
    uint16_t Now = ES_Timer_GetTime();
    ES_Timer_InitTimer(NEOPIXEL_ANIM_TIMER,
                       (Now < STRIP_STARTUP_DELAY_MS)
                           ? (uint16_t)(STRIP_STARTUP_DELAY_MS - Now) : 1u);
    return;
  }
  DrawRainbowFrame();
  ES_Timer_InitTimer(NEOPIXEL_ANIM_TIMER, RAINBOW_FRAME_MS);
}

/* Stop the rainbow (if running) and blank the strip */
static void StopRainbow(void)
{
  RainbowOn = false;
  ES_Timer_StopTimer(NEOPIXEL_ANIM_TIMER);
  ClearStrip();
  ShowStrip();
}

/* One rainbow frame over the visible pixels only. Visible pixel k (counting
   through the cook bar, then on through the cut bar) gets hue
   Offset + k * 256 / SPAN, so the rainbow flows from the end of the cook
   bar straight into the start of the cut bar. Hidden pixels stay off.
   The offset then advances so the colors run along. */
static void DrawRainbowFrame(void)
{
  uint8_t i;
  uint8_t k = 0;                    // index among visible pixels

  ClearStrip();
  for (i = PIXEL_COOK_START; i <= PIXEL_COOK_END; i++, k++)
  {
    Pixels[i] = HueToColor((uint8_t)(RainbowOffset +
                           ((uint16_t)k * 256u) / RAINBOW_SPAN_PIXELS));
  }
  for (i = PIXEL_CUT_START; i <= PIXEL_CUT_END; i++, k++)
  {
    Pixels[i] = HueToColor((uint8_t)(RainbowOffset +
                           ((uint16_t)k * 256u) / RAINBOW_SPAN_PIXELS));
  }
  for (i = PIXEL_OVEN_START; i <= PIXEL_OVEN_END; i++, k++)
  {
    Pixels[i] = HueToColor((uint8_t)(RainbowOffset +
                           ((uint16_t)k * 256u) / RAINBOW_SPAN_PIXELS));
  }
  ShowStrip();
  RainbowOffset = (uint8_t)(RainbowOffset - RAINBOW_HUE_STEP); // runs away from DIN
}

/* Color wheel: 0 red -> 85 green -> 170 blue -> 255 back to red,
   scaled to RAINBOW_LEVEL. */
static Color_t HueToColor(uint8_t Hue)
{
  Color_t  C;
  uint16_t Up;
  uint16_t Down;
  uint8_t  Seg = Hue / 85u;                  // 0, 1, 2 (3 only at 255)
  uint8_t  Pos = (uint8_t)(Hue - Seg * 85u); // 0..84

  if (Seg > 2u)                              // hue 255: end of blue->red
  {
    Seg = 2u;
    Pos = 85u;
  }

  Up   = ((uint16_t)Pos * 3u * RAINBOW_LEVEL) / 255u;
  Down = RAINBOW_LEVEL - Up;

  switch (Seg)
  {
    case 0:  C.R = (uint8_t)Down; C.G = (uint8_t)Up;   C.B = 0;             break;
    case 1:  C.R = 0;             C.G = (uint8_t)Down; C.B = (uint8_t)Up;   break;
    default: C.R = (uint8_t)Up;   C.G = 0;             C.B = (uint8_t)Down; break;
  }
  return C;
}

/* True while a pizza is in the oven cooking (OvenSM StillRaw / Cooking /
   Burnt); false once the pan is pulled out or the oven is idle. */
static bool IsOvenCooking(void)
{
  OvenSMState_t OvenState = QueryOvenSM();
  return ((OvenState == StillRaw) || (OvenState == Cooking) ||
          (OvenState == Burnt));
}

/* Light the oven fire from cold and start its frames */
static void StartFire(void)
{
  uint8_t i;
  for (i = 0; i < OVEN_NUM_PIXELS; i++)
  {
    FireHeat[i] = 0;
  }
  FireOn = true;
  ES_Timer_InitTimer(NEOPIXEL_ANIM_TIMER, FIRE_FRAME_MS);
}

/* Put the fire out: oven pixels off, the bars are left as they are */
static void StopFire(void)
{
  FireOn = false;
  ES_Timer_StopTimer(NEOPIXEL_ANIM_TIMER);
  FillPixels(PIXEL_OVEN_START, OVEN_NUM_PIXELS, OFF);
  ShowStrip();
}

/* One fire frame (the classic "Fire2012" idea): every cell cools a little,
   heat drifts up away from the base, a random spark sometimes flares near
   the base, then each cell's heat becomes a black-red-orange-yellow color.
   Only the oven pixels change, so the cook and cut bars stay as drawn. */
static void DrawFireFrame(void)
{
  uint8_t  i;
  uint16_t MaxCool = ((FIRE_COOLING * 10u) / OVEN_NUM_PIXELS) + 2u;

  // 1) cool every cell
  for (i = 0; i < OVEN_NUM_PIXELS; i++)
  {
    uint8_t Cool = (uint8_t)(rand() % MaxCool);
    FireHeat[i] = (FireHeat[i] > Cool) ? (uint8_t)(FireHeat[i] - Cool) : 0u;
  }

  // 2) heat rises: each cell takes a blend of the two below it
  for (i = OVEN_NUM_PIXELS - 1u; i >= 2u; i--)
  {
    FireHeat[i] = (uint8_t)(((uint16_t)FireHeat[i - 1u] +
                             2u * FireHeat[i - 2u]) / 3u);
  }

  // 3) sometimes a new spark near the base
  if ((uint8_t)(rand() % 256) < FIRE_SPARKING)
  {
    uint8_t  Cell = (uint8_t)(rand() % 3);
    uint16_t Hot  = (uint16_t)FireHeat[Cell] + 160u + (uint16_t)(rand() % 96);
    FireHeat[Cell] = (Hot > 255u) ? 255u : (uint8_t)Hot;
  }

  // 4) heat -> color on the oven pixels
  for (i = 0; i < OVEN_NUM_PIXELS; i++)
  {
#if FIRE_BASE_AT_START
    Pixels[PIXEL_OVEN_START + i] = HeatToColor(FireHeat[i]);
#else
    Pixels[PIXEL_OVEN_END - i]   = HeatToColor(FireHeat[i]);
#endif
  }
  ShowStrip();
}

/* Visible pixel k (0..RAINBOW_VISIBLE_PIXELS-1) -> strip index, counting
   through the cook bar, then the cut bar, then the oven */
static uint8_t VisiblePixel(uint8_t k)
{
  if (k < COOK_NUM_PIXELS)
  {
    return (uint8_t)(PIXEL_COOK_START + k);
  }
  k = (uint8_t)(k - COOK_NUM_PIXELS);
  if (k < CUT_NUM_PIXELS)
  {
    return (uint8_t)(PIXEL_CUT_START + k);
  }
  return (uint8_t)(PIXEL_OVEN_START + (k - CUT_NUM_PIXELS));
}

/* Game-over celebration: strip stays dark for SPARKLE_START_DELAY_MS, then
   the first frame starts the sparkle */
static void StartSparkle(void)
{
  uint8_t k;
  for (k = 0; k < RAINBOW_VISIBLE_PIXELS; k++)
  {
    SparkleBright[k] = 0;
  }
  SparkleOn = true;
  ES_Timer_InitTimer(NEOPIXEL_ANIM_TIMER, SPARKLE_START_DELAY_MS);
}

/* One sparkle frame: every lit sparkle fades a bit, a few random visible
   pixels flash gold (or white) at full brightness. */
static void DrawSparkleFrame(void)
{
  uint8_t k;
  uint8_t n;

  // 1) fade
  for (k = 0; k < RAINBOW_VISIBLE_PIXELS; k++)
  {
    SparkleBright[k] = (uint8_t)(((uint16_t)SparkleBright[k] * SPARKLE_FADE) >> 8);
  }

  // 2) new sparkles
  for (n = 0; n < SPARKLE_NEW_PER_FRAME; n++)
  {
    k = (uint8_t)(rand() % RAINBOW_VISIBLE_PIXELS);
    if ((uint8_t)(rand() % 256) < SPARKLE_WHITE_CHANCE)
    {
      SparkleColor[k].R = SparkleColor[k].G = SparkleColor[k].B = 255u;
    }
    else
    {
      // gold: full red, some green, no blue
      SparkleColor[k].R = 255u;
      SparkleColor[k].G = (uint8_t)(SPARKLE_GOLD_G_MIN +
                          rand() % (SPARKLE_GOLD_G_MAX - SPARKLE_GOLD_G_MIN + 1u));
      SparkleColor[k].B = 0u;
    }
    SparkleBright[k] = 255u;
  }

  // 3) draw: color * brightness * SPARKLE_LEVEL
  for (k = 0; k < RAINBOW_VISIBLE_PIXELS; k++)
  {
    uint32_t Scale = (uint32_t)SparkleBright[k] * SPARKLE_LEVEL;   // 0..255*255
    Color_t  C;
    C.R = (uint8_t)(((uint32_t)SparkleColor[k].R * Scale) / (255u * 255u));
    C.G = (uint8_t)(((uint32_t)SparkleColor[k].G * Scale) / (255u * 255u));
    C.B = (uint8_t)(((uint32_t)SparkleColor[k].B * Scale) / (255u * 255u));
    Pixels[VisiblePixel(k)] = C;
  }
  ShowStrip();
}

/* Heat 0..255 -> black, dark red, red, orange, yellow, scaled so the
   hottest color is FIRE_LEVEL bright. */
static Color_t HeatToColor(uint8_t Heat)
{
  Color_t  C;
  uint8_t  T    = (uint8_t)(((uint16_t)Heat * 191u) / 255u); // 0..191
  uint8_t  Ramp = (uint8_t)((T & 0x3Fu) << 2);                // 0..252 in band
  uint16_t R, G, B;

  if (T >= 128u)      { R = 255u; G = 255u; B = Ramp; }  // yellow -> white-ish
  else if (T >= 64u)  { R = 255u; G = Ramp; B = 0u;   }  // red -> orange/yellow
  else                { R = Ramp; G = 0u;   B = 0u;   }  // black -> red

  // keep flames warm: cap blue so the top stays yellow, not white
  B = B / 4u;

  C.R = (uint8_t)((R * FIRE_LEVEL) / 255u);
  C.G = (uint8_t)((G * FIRE_LEVEL) / 255u);
  C.B = (uint8_t)((B * FIRE_LEVEL) / 255u);
  return C;
}

/* Cook bar: fill up to the elapsed time.
     before the target : green fill, blue target pixel ahead of it
     reaching target   : the blue pixel turns green (whole fill green)
     past the target   : the whole fill, target included, turns red */
static void DrawCookBar(void)
{
  FillPixels(COOK_FIRST_PIXEL, COOK_NUM_PIXELS, OFF);
  if (!CookActive)
  {
    return;
  }
  // pixels lit for a time t: t * COOK_NUM_PIXELS / MAX_COOK_DISPLAY_MS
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

  // The target pixel is the last one lit at exactly the target time.
  // (OvenSM only scores it burnt at 1.5x target; the bar goes red as soon
  // as the fill passes the target.)
  Color_t FillColor = ((Filled > Target) || CookBurnt) ? RED : GREEN;

  FillPixels(COOK_FIRST_PIXEL, (uint8_t)Filled, FillColor);
  if (Filled < Target)
  {
    // not there yet: show where the target is
    SetPixel(COOK_FIRST_PIXEL + (uint8_t)Target - 1u, BLUE);
  }
  // Filled == Target: the fill covers the target pixel, all green
  // Filled >  Target: the fill covers it too, all red
}

/* Cut bar: one block per cut done. Same rule as the cook bar:
     fewer cuts than the goal : green fill, blue goal block ahead of it
     goal reached             : the blue block turns green (all green)
     more cuts than the goal  : the whole fill, goal block included, red */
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

  // Cuts done fill as one solid run from the start of the bar through the
  // end of the last cut block: the gaps between cut blocks are lit too.
  // Gaps only show between blocks that are not cut yet.
  if (Filled > 0u)
  {
    Block = Filled - 1u;
    FillPixels(CUT_FIRST_PIXEL,
               (uint8_t)(CutBlockStart(Block) + CutBlockLen(Block) -
                         CUT_FIRST_PIXEL),
               FillColor);
  }
  if (CutsDone < CutsNeeded)
  {
    // goal not reached yet: show the goal block
    FillPixels(CutBlockStart(CutsNeeded - 1u), CutBlockLen(CutsNeeded - 1u),
               BLUE);
  }
}

static const uint8_t CutBlockLens[CUT_NUM_BLOCKS] =
  { CUT_BLOCK_LEN1, CUT_BLOCK_LEN2, CUT_BLOCK_LEN3, CUT_BLOCK_LEN4 };

/* Length of cut block Block (0..CUT_NUM_BLOCKS-1), from the table */
static uint8_t CutBlockLen(uint8_t Block)
{
  return CutBlockLens[Block];
}

/* First pixel of cut block Block: all earlier blocks plus one gap after
   each, so the gaps sit only between blocks. */
static uint8_t CutBlockStart(uint8_t Block)
{
  uint8_t Start = CUT_FIRST_PIXEL;
  uint8_t b;
  for (b = 0; b < Block; b++)
  {
    Start = (uint8_t)(Start + CutBlockLens[b] + CUT_GAP_PIXELS);
  }
  return Start;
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