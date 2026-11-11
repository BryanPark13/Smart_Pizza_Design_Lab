/****************************************************************************

    Header file for NeoPixelStripService
    based on the Gen2 Events and Services Framework

    Drives two WS2812 (NeoPixel) strips daisy-chained on ONE data wire
    (SDO2). NPSS never decides what to show; GameDisplayService tells it
    with NPS_SetPattern() / NPS_SetLevel() / NPS_SetGoal(), which post
    events to NPSS.

 ****************************************************************************/
#ifndef NEO_PIXEL_STRIP_SERVICE_H
#define NEO_PIXEL_STRIP_SERVICE_H

// Event Definitions
#include "ES_Configure.h" /* gets us event definitions */
#include "ES_Types.h"     /* gets bool type for returns */

// typedefs for the states
// State definitions for use with the query function
typedef enum
{
  NPSS_InitPState, NPSS_Running
}NeoPixelStripServiceState_t;

// Which strip(s) a command applies to (bit mask, so they can be OR'd)
typedef enum
{
  NPS_STRIP_A    = 0x1,   // first strip in chain (wired to PIC): OVEN
  NPS_STRIP_B    = 0x2,   // second strip (from A's DOUT): SLICER
  NPS_STRIP_BOTH = 0x3
}NPS_Strip_t;

typedef enum
{
  NPS_PAT_OFF = 0,
  NPS_PAT_SOLID,          // every LED = color
  NPS_PAT_BLINK,          // whole strip blinks color / off
  NPS_PAT_CHASE,          // every 3rd LED lit, marching along
  NPS_PAT_RAINBOW,        // rotating rainbow (color ignored)
  NPS_PAT_GAUGE,          // green fill toward blue goal LED, red if over
                          // (uses NPS_SetLevel / NPS_SetGoal; color ignored)
  NPS_NUM_PATTERNS
}NPS_Pattern_t;

typedef enum
{
  NPS_BLACK = 0, NPS_RED, NPS_ORANGE, NPS_YELLOW, NPS_GREEN,
  NPS_CYAN, NPS_BLUE, NPS_PURPLE, NPS_WHITE,
  NPS_NUM_COLORS
}NPS_Color_t;

// Public Function Prototypes

bool InitNeoPixelStripService(uint8_t Priority);
bool PostToNeoPixelStripService(ES_Event_t ThisEvent);
ES_Event_t RunNeoPixelStripService(ES_Event_t ThisEvent);
NeoPixelStripServiceState_t QueryNeoPixelStripService(void);

// Helpers for other services (GameDisplayService): pack + post the event
bool NPS_SetPattern(NPS_Strip_t Strip, NPS_Pattern_t Pattern,
                    NPS_Color_t Color);
bool NPS_SetLevel(NPS_Strip_t Strip, uint8_t Level);  // 0 = empty, 255 = full
bool NPS_SetGoal(NPS_Strip_t Strip, uint8_t Goal);    // 0 = start, 255 = end

#endif /* NEO_PIXEL_STRIP_SERVICE_H */
