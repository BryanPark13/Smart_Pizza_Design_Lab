 /****************************************************************************
   Module
     NeoPixelStripService.c
   Description
     STUB: does nothing yet. Exists so the framework builds and links.
****************************************************************************/
#include "ES_Configure.h"
#include "ES_Framework.h"
#include "NeoPixelStripService.h"

static uint8_t MyPriority;

bool InitNeoPixelStripService(uint8_t Priority)
{
    MyPriority = Priority;
    return true;
}

bool PostToNeoPixelStripService(ES_Event_t ThisEvent)
{
    return ES_PostToService(MyPriority, ThisEvent);
}

ES_Event_t RunNeoPixelStripService(ES_Event_t ThisEvent)
{
    ES_Event_t ReturnEvent;
    (void)ThisEvent;
    ReturnEvent.EventType = ES_NO_EVENT;
    return ReturnEvent;
}