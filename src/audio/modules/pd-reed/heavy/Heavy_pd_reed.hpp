/** Drawn by hvcc from the patch beside it; Heavy's runtime: ISC. */

#ifndef _HEAVY_CONTEXT_PD_REED_HPP_
#define _HEAVY_CONTEXT_PD_REED_HPP_

// object includes
#include "HeavyContext.hpp"
#include "HvControlCast.h"
#include "HvSignalDel1.h"
#include "HvSignalLine.h"
#include "HvControlSystem.h"
#include "HvSignalPhasor.h"
#include "HvControlVar.h"
#include "HvSignalRPole.h"
#include "HvMath.h"
#include "HvControlBinop.h"
#include "HvSignalVar.h"

class Heavy_pd_reed : public HeavyContext {

 public:
  Heavy_pd_reed(double sampleRate, int poolKb=10, int inQueueKb=2, int outQueueKb=0);
  ~Heavy_pd_reed();

  const char *getName() override { return "pd_reed"; }
  int getNumInputChannels() override { return 0; }
  int getNumOutputChannels() override { return 1; }

  int process(float **inputBuffers, float **outputBuffer, int n) override;
  int processInline(float *inputBuffers, float *outputBuffer, int n) override;
  int processInlineInterleaved(float *inputBuffers, float *outputBuffer, int n) override;

  int getParameterInfo(int index, HvParameterInfo *info) override;
  struct Parameter {
    struct In {
      enum ParameterIn : hv_uint32_t {
        BRIGHT = 0xC91054E7, // bright
        FREQ = 0x345FC008, // freq
        GAIN = 0x811CC33F, // gain
        GATE = 0x9C9D219F, // gate
        RELEASE = 0x34A8D635, // release
      };
    };
  };

 private:
  HvTable *getTableForHash(hv_uint32_t tableHash) override;
  void scheduleMessageForReceiver(hv_uint32_t receiverHash, HvMessage *m) override;


  /*
  * Code for expr~ implementation
  * Write out the generic header code
  */

  // per class code

  // per object code


  // static sendMessage functions
  static void cBinop_Hnp4vree_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_S16HQxDG_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cVar_Ll3fZJZ2_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_0JrwNVoz_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cSystem_JzlEYq3N_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_vToq9NTp_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_2Qb253Nz_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_u7B7WpYr_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_CxtWzphT_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_nTRtegoz_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_uF7g9lcd_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cVar_uCzuzee6_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_lgozoFCy_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cSystem_Wkop0sDJ_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_LynCTqvF_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_Lh6nfcaZ_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_a2Eu4y2L_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_fDP1t5ac_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_IdH1ic7r_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_XhBfmbFO_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cSwitchcase_7p2y8Z5B_onMessage(HeavyContextInterface *, void *, int letIn, const HvMessage *const, void *);
  static void cCast_F9nhBMIA_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cVar_bOMp1qnl_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cCast_bAUOjOX7_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cCast_zYr2lXe0_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cCast_CbkGT8kS_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cCast_gVLBeweQ_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_fzOSrMtn_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_ppdL7YLl_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_wBMSJOHd_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_5wJAImT4_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cReceive_d6n2B2cd_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cReceive_Of60GEGx_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cReceive_guciIcCQ_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cReceive_i5zWT54C_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cReceive_bVHrfqZu_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cReceive_ftc3ydUq_sendMessage(HeavyContextInterface *, int, const HvMessage *);

  // objects
  SignalPhasor sPhasor_XMaw6qZT;
  SignalRPole sRPole_oKf8rx5s;
  SignalRPole sRPole_Mf2h5M9G;
  SignalLine sLine_CwtIzvYU;
  ControlBinop cBinop_Hnp4vree;
  ControlBinop cBinop_S16HQxDG;
  ControlVar cVar_Ll3fZJZ2;
  ControlBinop cBinop_vToq9NTp;
  ControlBinop cBinop_2Qb253Nz;
  SignalVarf sVarf_z5sbkm2u;
  ControlBinop cBinop_CxtWzphT;
  ControlBinop cBinop_nTRtegoz;
  ControlBinop cBinop_uF7g9lcd;
  SignalVarf sVarf_Yc0saNQa;
  ControlVar cVar_uCzuzee6;
  ControlBinop cBinop_LynCTqvF;
  ControlBinop cBinop_Lh6nfcaZ;
  SignalVarf sVarf_kqFbYP7A;
  ControlBinop cBinop_fDP1t5ac;
  ControlBinop cBinop_IdH1ic7r;
  ControlBinop cBinop_XhBfmbFO;
  SignalVarf sVarf_KUWYdFRz;
  ControlVar cVar_bOMp1qnl;
  ControlBinop cBinop_fzOSrMtn;
  ControlBinop cBinop_ppdL7YLl;
};

#endif // _HEAVY_CONTEXT_PD_REED_HPP_
