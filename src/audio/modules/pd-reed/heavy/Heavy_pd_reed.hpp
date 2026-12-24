/** Drawn by hvcc from the patch beside it; Heavy's runtime: ISC. */

#ifndef _HEAVY_CONTEXT_PD_REED_HPP_
#define _HEAVY_CONTEXT_PD_REED_HPP_

// object includes
#include "HeavyContext.hpp"
#include "HvControlCast.h"
#include "HvControlSlice.h"
#include "HvControlIf.h"
#include "HvSignalDel1.h"
#include "HvSignalLine.h"
#include "HvControlSystem.h"
#include "HvControlUnop.h"
#include "HvControlVar.h"
#include "HvSignalPhasor.h"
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
  static void cBinop_y047f7LZ_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_didHFK2q_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_YpSKVvx8_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_ZPxztDMv_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_IGkbjqRo_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cSlice_Ki6hlXA8_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cSlice_UNdZgIRr_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cSlice_TgnqeOKH_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cVar_07qc18Re_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cUnop_jcU9kCTG_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cUnop_RBI1oOZS_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cIf_1lG3BbLx_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_52FTZso5_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cIf_mMF355pB_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cIf_CRxI68mZ_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cIf_EUe01qAm_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cIf_ezN4GYLL_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_aVIXyG4F_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_Bcw2Dam9_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_tSSPaIh0_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cCast_tG4VuXIP_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cCast_KJsHAI80_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cCast_79HAMOLt_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cCast_CtiGCLiJ_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_KcxAzs7Q_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_gzPUl1af_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_BN9dJnIB_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cVar_uG5P6C7R_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_RA1QVhqR_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cSystem_rlEZYT2d_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_YnRPf3yh_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_QCsRGF5z_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_hM2EgjyN_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_3FgaWUQw_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_749TrdIO_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_CtW51goG_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cVar_qFkDGcrG_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_rEStrFnF_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cSystem_xMEpvlMW_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_lV4LSCIj_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_dGuHSiPW_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_Z5nuNFEv_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_tBuaXb0t_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_0NofVorR_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_O3vrMUHy_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cSwitchcase_d6n2B2cd_onMessage(HeavyContextInterface *, void *, int letIn, const HvMessage *const, void *);
  static void cCast_guciIcCQ_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cVar_ftc3ydUq_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cCast_xOV2EXvy_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cCast_DZhEwjAj_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cCast_Bfein9jo_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cCast_FnT1F8zT_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_UbgqjEX8_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cBinop_UgtuprHd_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_xbfi7zx7_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cMsg_UOSpgRvr_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cReceive_73rzfRKN_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cReceive_UHEKAI7z_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cReceive_t5oOtJid_sendMessage(HeavyContextInterface *, int, const HvMessage *);
  static void cReceive_MGhlpn5B_sendMessage(HeavyContextInterface *, int, const HvMessage *);

  // objects
  SignalPhasor sPhasor_bl0qx2iL;
  SignalRPole sRPole_1HA7VTtS;
  SignalRPole sRPole_iVrR02mQ;
  SignalLine sLine_IuAtuwru;
  ControlBinop cBinop_y047f7LZ;
  ControlBinop cBinop_didHFK2q;
  ControlBinop cBinop_YpSKVvx8;
  ControlBinop cBinop_ZPxztDMv;
  ControlSlice cSlice_Ki6hlXA8;
  ControlSlice cSlice_UNdZgIRr;
  ControlSlice cSlice_TgnqeOKH;
  ControlVar cVar_07qc18Re;
  ControlIf cIf_1lG3BbLx;
  ControlBinop cBinop_52FTZso5;
  ControlIf cIf_mMF355pB;
  ControlIf cIf_CRxI68mZ;
  ControlIf cIf_EUe01qAm;
  ControlIf cIf_ezN4GYLL;
  ControlBinop cBinop_aVIXyG4F;
  ControlBinop cBinop_Bcw2Dam9;
  ControlBinop cBinop_tSSPaIh0;
  ControlBinop cBinop_KcxAzs7Q;
  ControlBinop cBinop_gzPUl1af;
  ControlBinop cBinop_BN9dJnIB;
  ControlVar cVar_uG5P6C7R;
  ControlBinop cBinop_YnRPf3yh;
  ControlBinop cBinop_QCsRGF5z;
  SignalVarf sVarf_q1RCY3Z2;
  ControlBinop cBinop_3FgaWUQw;
  ControlBinop cBinop_749TrdIO;
  ControlBinop cBinop_CtW51goG;
  SignalVarf sVarf_aRyLBzv3;
  ControlVar cVar_qFkDGcrG;
  ControlBinop cBinop_lV4LSCIj;
  ControlBinop cBinop_dGuHSiPW;
  SignalVarf sVarf_lgozoFCy;
  ControlBinop cBinop_tBuaXb0t;
  ControlBinop cBinop_0NofVorR;
  ControlBinop cBinop_O3vrMUHy;
  SignalVarf sVarf_ppdL7YLl;
  ControlVar cVar_ftc3ydUq;
  ControlBinop cBinop_UbgqjEX8;
  ControlBinop cBinop_UgtuprHd;
};

#endif // _HEAVY_CONTEXT_PD_REED_HPP_
