/****************************************************************************

    Header file for SlicerSM
    based on the Gen2 Events and Services Framework

 ****************************************************************************/

#ifndef SLICER_SM_H
#define SLICER_SM_H

// Event Definitions
#include "ES_Configure.h" /* gets us event definitions */
#include "ES_Types.h"     /* gets bool type for returns */

// typedefs for the states
// State definitions for use with the query function
typedef enum
{
  SlicerInitPState, SlicerIdle, SlicerPrepare, NoCut, OneCut, TwoCut, ThreeCut,
  FinalCut, 
}SlicerSMState_t;

// Public Function Prototypes

bool InitSlicerSM(uint8_t Priority);
bool PostToSlicerSM(ES_Event_t ThisEvent);
ES_Event_t RunSlicerSM(ES_Event_t ThisEvent);
SlicerSMState_t QuerySlicerSM(void);

#endif /* SLICER_SM_H */
