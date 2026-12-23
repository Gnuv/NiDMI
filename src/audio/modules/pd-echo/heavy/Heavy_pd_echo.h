/** Drawn by hvcc from the patch beside it; Heavy's runtime: ISC. */

#ifndef _HEAVY_PD_ECHO_H_
#define _HEAVY_PD_ECHO_H_

#include "HvHeavy.h"

#ifdef __cplusplus
extern "C" {
#endif

#if HV_APPLE
#pragma mark - Heavy Context
#endif

typedef enum {
  HV_PD_ECHO_PARAM_IN_FEEDBACK = 0xF1E7CD16, // feedback
  HV_PD_ECHO_PARAM_IN_MIX = 0x764F1C36, // mix
  HV_PD_ECHO_PARAM_IN_TIME = 0x8E55AA5F, // time
  HV_PD_ECHO_PARAM_IN_TONE = 0xE81E0DC4, // tone
} Hv_pd_echo_ParameterIn;


/**
 * Creates a new patch instance.
 * Sample rate should be positive and in Hertz, e.g. 44100.0.
 */
HeavyContextInterface *hv_pd_echo_new(double sampleRate);

/**
 * Creates a new patch instance.
 * @param sampleRate  Sample rate should be positive (> 0) and in Hertz, e.g. 48000.0.
 * @param poolKb  Pool size is in kilobytes, and determines the maximum amount of memory
 *   allocated to messages at any time. By default this is 10 KB.
 * @param inQueueKb  The size of the input message queue in kilobytes. It determines the
 *   amount of memory dedicated to holding scheduled messages between calls to
 *   process(). Default is 2 KB.
 * @param outQueueKb  The size of the output message queue in kilobytes. It determines the
 *   amount of memory dedicated to holding scheduled messages to the default sendHook.
 *   See getNextSentMessage() for info on accessing these messages. Default is 0 KB.
 */
HeavyContextInterface *hv_pd_echo_new_with_options(double sampleRate, int poolKb, int inQueueKb, int outQueueKb);

/**
 * Free the patch instance.
 */
void hv_pd_echo_free(HeavyContextInterface *instance);


#ifdef __cplusplus
} // extern "C"
#endif

#endif // _HEAVY_PD_ECHO_H_
