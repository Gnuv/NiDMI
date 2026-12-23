/** Drawn by hvcc from the patch beside it; Heavy's runtime: ISC. */

#ifndef _HEAVY_CONTEXT_PD_ECHO_HPP_
#define _HEAVY_CONTEXT_PD_ECHO_HPP_

// object includes
#include "HeavyContext.hpp"
#include "HvControlCast.h"
#include "HvSignalTabwrite.h"
#include "HvSignalDel1.h"
#include "HvSignalLine.h"
#include "HvControlSystem.h"
#include "HvSignalTabread.h"
#include "HvSignalRPole.h"
#include "HvControlVar.h"
#include "HvMath.h"
#include "HvControlDelay.h"
#include "HvControlBinop.h"
#include "HvTable.h"
#include "HvSignalVar.h"

class Heavy_pd_echo : public HeavyContext {

 public:
  Heavy_pd_echo(double sampleRate, int poolKb=10, int inQueueKb=2, int outQueueKb=0);
  ~Heavy_pd_echo();

  const char *getName() override { return "pd_echo"; }
  int getNumInputChannels() override { return 2; }
  int getNumOutputChannels() override { return 2; }

  int process(float **inputBuffers, float **outputBuffer, int n) override;
  int processInline(float *inputBuffers, float *outputBuffer, int n) override;
  int processInlineInterleaved(float *inputBuffers, float *outputBuffer, int n) override;

  int getParameterInfo(int index, HvParameterInfo *info) override;
  struct Parameter {
    struct In {
      enum ParameterIn : hv_uint32_t {
        FEEDBACK = 0xF1E7CD16, // feedback
        MIX = 0x764F1C36, // mix
        TIME = 0x8E55AA5F, // time
        TONE = 0xE81E0DC4, // tone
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
  static void cMsg_Rije6LjR_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cSystem_40nE1Z2X_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cVar_Rg1y7Jw6_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cSystem_vx4skj2Y_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_LiHGWwJr_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_0Sp7ZNpg_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_AywsW0vC_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_CzIhKF7r_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cSystem_1ijayAgZ_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cVar_9oTAvJN6_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cSystem_bPe8lDXy_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_HUmSGSNP_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_PdyfJgP0_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_CGZAJkSz_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cVar_GxKZtBGR_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_TmfO7ejY_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cSystem_QdbVzyAR_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_iLMiRIIe_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_7p2yismQ_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_UzwV1lot_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_qNdd1Yuk_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_Zi97O0gh_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_2BOLpVnG_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cVar_s6mzk40W_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_WKyQEINo_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cSystem_rcOkQQ6J_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_Go2A9rXQ_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_AzrFgQ11_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_ilJbDWcF_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_m2GyHxmo_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_xQ4LWXev_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_5dDc1Nl5_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_e3MYYXxA_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cSystem_zHYbKLhc_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cDelay_KJsHAI80_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cDelay_2ayrDrYY_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cSwitchcase_bl0qx2iL_onMessage(HeavyContextInterface *, void *, int letIn, const HvMessage *const, void *);
  static void cBinop_KHag5vv7_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void hTable_Bcw2Dam9_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_F5Of2ICv_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_G6ZIa7k6_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_gzu3GA0x_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cCast_v2qMxcTe_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_XOp0YqWz_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_JsKYNfeT_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_k578rAfi_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cSystem_sJUPqpng_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cDelay_5SmkHqAV_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cDelay_rrTpAjiq_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cSwitchcase_rEStrFnF_onMessage(HeavyContextInterface *, void *, int letIn, const HvMessage *const, void *);
  static void cBinop_rUEdVGtY_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void hTable_YnRPf3yh_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_v7s3HicC_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_0xZVcbuA_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_QO3HBl5m_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cCast_ohLiLGhU_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_rDmYdx9D_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_v79NUwo7_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_rIbqIr8H_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_qEizTgVx_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_ePIxIJ2Z_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_QJ8G2EMR_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_VK52XCME_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_k1rR0HtK_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cReceive_eiXSs9AM_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cReceive_vob9PSSl_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cReceive_WXWGVKPx_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cReceive_tsyA7HDZ_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cReceive_32e8mA8o_sendMessage(HeavyContextInterface *, int, const HvMessage *);

  // objects
  SignalLine sLine_3shVv5UT;
  SignalTabhead sTabhead_XY4nttSt;
  SignalTabread sTabread_2JxkSSVD;
  SignalTabread sTabread_Mf2h5M9G;
  SignalRPole sRPole_didHFK2q;
  SignalLine sLine_GgXkH1zx;
  SignalTabwrite sTabwrite_1lG3BbLx;
  SignalTabhead sTabhead_InrWvMG1;
  SignalTabread sTabread_qxvvhsp3;
  SignalTabread sTabread_8MX9T4Fi;
  SignalRPole sRPole_uF7g9lcd;
  SignalTabwrite sTabwrite_Bfein9jo;
  SignalLine sLine_ayY20948;
  ControlVar cVar_Rg1y7Jw6;
  ControlBinop cBinop_LiHGWwJr;
  ControlBinop cBinop_AywsW0vC;
  SignalVarf sVarf_9yZI60sJ;
  SignalVarf sVarf_qTEugnPu;
  SignalVarf sVarf_cbaY7sUM;
  ControlVar cVar_9oTAvJN6;
  ControlBinop cBinop_HUmSGSNP;
  ControlBinop cBinop_CGZAJkSz;
  SignalVarf sVarf_6hQsrpyV;
  SignalVarf sVarf_Ja9mHCLb;
  SignalVarf sVarf_bOMp1qnl;
  ControlVar cVar_GxKZtBGR;
  ControlBinop cBinop_iLMiRIIe;
  ControlBinop cBinop_7p2yismQ;
  SignalVarf sVarf_JVdktPVT;
  ControlBinop cBinop_qNdd1Yuk;
  ControlBinop cBinop_Zi97O0gh;
  ControlBinop cBinop_2BOLpVnG;
  SignalVarf sVarf_FTH0U94N;
  ControlVar cVar_s6mzk40W;
  ControlBinop cBinop_Go2A9rXQ;
  ControlBinop cBinop_AzrFgQ11;
  SignalVarf sVarf_Jnv7vGYz;
  ControlBinop cBinop_m2GyHxmo;
  ControlBinop cBinop_xQ4LWXev;
  ControlBinop cBinop_5dDc1Nl5;
  SignalVarf sVarf_ZPxztDMv;
  ControlDelay cDelay_KJsHAI80;
  ControlDelay cDelay_2ayrDrYY;
  ControlBinop cBinop_KHag5vv7;
  HvTable hTable_Bcw2Dam9;
  ControlBinop cBinop_G6ZIa7k6;
  ControlDelay cDelay_5SmkHqAV;
  ControlDelay cDelay_rrTpAjiq;
  ControlBinop cBinop_rUEdVGtY;
  HvTable hTable_YnRPf3yh;
  ControlBinop cBinop_0xZVcbuA;
};

#endif // _HEAVY_CONTEXT_PD_ECHO_HPP_
