/** Drawn by hvcc from the patch beside it; Heavy's runtime: ISC. */

#include "Heavy_pd_reed.hpp"

#include <new>

#define Context(_c) static_cast<Heavy_pd_reed *>(_c)


/*
 * C Functions
 */

extern "C" {
  HV_EXPORT HeavyContextInterface *hv_pd_reed_new(double sampleRate) {
    // allocate aligned memory
    void *ptr = hv_malloc(sizeof(Heavy_pd_reed));
    // ensure non-null
    if (!ptr) return nullptr;
    // call constructor
    new(ptr) Heavy_pd_reed(sampleRate);
    return Context(ptr);
  }

  HV_EXPORT HeavyContextInterface *hv_pd_reed_new_with_options(double sampleRate,
      int poolKb, int inQueueKb, int outQueueKb) {
    // allocate aligned memory
    void *ptr = hv_malloc(sizeof(Heavy_pd_reed));
    // ensure non-null
    if (!ptr) return nullptr;
    // call constructor
    new(ptr) Heavy_pd_reed(sampleRate, poolKb, inQueueKb, outQueueKb);
    return Context(ptr);
  }

  HV_EXPORT void hv_pd_reed_free(HeavyContextInterface *instance) {
    // call destructor
    Context(instance)->~Heavy_pd_reed();
    // free memory
    hv_free(instance);
  }
} // extern "C"







/*
 * Class Functions
 */

Heavy_pd_reed::Heavy_pd_reed(double sampleRate, int poolKb, int inQueueKb, int outQueueKb)
    : HeavyContext(sampleRate, poolKb, inQueueKb, outQueueKb) {
  numBytes += sPhasor_k_init(&sPhasor_bl0qx2iL, 0.0f, sampleRate);
  numBytes += sRPole_init(&sRPole_1HA7VTtS);
  numBytes += sRPole_init(&sRPole_iVrR02mQ);
  numBytes += sLine_init(&sLine_IuAtuwru);
  numBytes += cBinop_init(&cBinop_ZPxztDMv, 1.0f); // __pow
  numBytes += cSlice_init(&cSlice_Ki6hlXA8, 2, 1);
  numBytes += cSlice_init(&cSlice_UNdZgIRr, 1, 1);
  numBytes += cSlice_init(&cSlice_TgnqeOKH, 0, 1);
  numBytes += cVar_init_f(&cVar_07qc18Re, 0.0f);
  numBytes += cIf_init(&cIf_1lG3BbLx, false);
  numBytes += cIf_init(&cIf_mMF355pB, false);
  numBytes += cIf_init(&cIf_CRxI68mZ, false);
  numBytes += cIf_init(&cIf_EUe01qAm, false);
  numBytes += cIf_init(&cIf_ezN4GYLL, false);
  numBytes += cBinop_init(&cBinop_tSSPaIh0, 0.0f); // __eq
  numBytes += cVar_init_f(&cVar_uG5P6C7R, 1000.0f);
  numBytes += cBinop_init(&cBinop_YnRPf3yh, 0.0f); // __mul
  numBytes += sVarf_init(&sVarf_q1RCY3Z2, 0.0f, 0.0f, false);
  numBytes += sVarf_init(&sVarf_aRyLBzv3, 0.0f, 0.0f, false);
  numBytes += cVar_init_f(&cVar_qFkDGcrG, 1000.0f);
  numBytes += cBinop_init(&cBinop_lV4LSCIj, 0.0f); // __mul
  numBytes += sVarf_init(&sVarf_lgozoFCy, 0.0f, 0.0f, false);
  numBytes += sVarf_init(&sVarf_ppdL7YLl, 0.0f, 0.0f, false);
  numBytes += cVar_init_f(&cVar_ftc3ydUq, 250.0f);
  numBytes += cBinop_init(&cBinop_UbgqjEX8, 0.0f); // __mul
  
  // schedule a message to trigger all loadbangs via the __hv_init receiver
  scheduleMessageForReceiver(0xCE5CC65B, msg_initWithBang(HV_MESSAGE_ON_STACK(1), 0));
}

Heavy_pd_reed::~Heavy_pd_reed() {
  // nothing to free
}

HvTable *Heavy_pd_reed::getTableForHash(hv_uint32_t tableHash) {
  return nullptr;
}

void Heavy_pd_reed::scheduleMessageForReceiver(hv_uint32_t receiverHash, HvMessage *m) {
  switch (receiverHash) {
    case 0xCE5CC65B: { // __hv_init
      mq_addMessageByTimestamp(&mq, m, 0, &cReceive_73rzfRKN_sendMessage);
      break;
    }
    case 0x67E37CA3: { // __hv_notein
      mq_addMessageByTimestamp(&mq, m, 0, &cReceive_UHEKAI7z_sendMessage);
      break;
    }
    case 0xC91054E7: { // bright
      mq_addMessageByTimestamp(&mq, m, 0, &cReceive_t5oOtJid_sendMessage);
      break;
    }
    case 0x34A8D635: { // release
      mq_addMessageByTimestamp(&mq, m, 0, &cReceive_MGhlpn5B_sendMessage);
      break;
    }
    default: return;
  }
}

int Heavy_pd_reed::getParameterInfo(int index, HvParameterInfo *info) {
  if (info != nullptr) {
    switch (index) {
      case 0: {
        info->name = "bright";
        info->hash = 0xC91054E7;
        info->type = HvParameterType::HV_PARAM_TYPE_PARAMETER_IN;
        info->minVal = 1.0f;
        info->maxVal = 20.0f;
        info->defaultVal = 6.0f;
        break;
      }
      case 1: {
        info->name = "release";
        info->hash = 0x34A8D635;
        info->type = HvParameterType::HV_PARAM_TYPE_PARAMETER_IN;
        info->minVal = 10.0f;
        info->maxVal = 3000.0f;
        info->defaultVal = 250.0f;
        break;
      }
      default: {
        info->name = "invalid parameter index";
        info->hash = 0;
        info->type = HvParameterType::HV_PARAM_TYPE_PARAMETER_IN;
        info->minVal = 0.0f;
        info->maxVal = 0.0f;
        info->defaultVal = 0.0f;
        break;
      }
    }
  }
  return 2;
}



/*
 * Send Function Implementations
 */


void Heavy_pd_reed::cBinop_y047f7LZ_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cCast_onMessage(_c, HV_CAST_FLOAT, 0, m, &cCast_DZhEwjAj_sendMessage);
  cCast_onMessage(_c, HV_CAST_FLOAT, 0, m, &cCast_xOV2EXvy_sendMessage);
}

void Heavy_pd_reed::cBinop_didHFK2q_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_DIVIDE, 12.0f, 0, m, &cBinop_YpSKVvx8_sendMessage);
}

void Heavy_pd_reed::cBinop_YpSKVvx8_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_onMessage(_c, &Context(_c)->cBinop_ZPxztDMv, HV_BINOP_POW, 1, m, &cBinop_ZPxztDMv_sendMessage);
  cMsg_IGkbjqRo_sendMessage(_c, 0, m);
}

void Heavy_pd_reed::cBinop_ZPxztDMv_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_MULTIPLY, 440.0f, 0, m, &cBinop_y047f7LZ_sendMessage);
}

void Heavy_pd_reed::cMsg_IGkbjqRo_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(1);
  msg_init(m, 1, msg_getTimestamp(n));
  msg_setFloat(m, 0, 2.0f);
  cBinop_onMessage(_c, &Context(_c)->cBinop_ZPxztDMv, HV_BINOP_POW, 0, m, &cBinop_ZPxztDMv_sendMessage);
}

void Heavy_pd_reed::cSlice_Ki6hlXA8_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  switch (letIn) {
    case 0: {
      cBinop_k_onMessage(_c, NULL, HV_BINOP_ADD, 1.0f, 0, m, &cBinop_aVIXyG4F_sendMessage);
      break;
    }
    case 1: {
      break;
    }
    default: return;
  }
}

void Heavy_pd_reed::cSlice_UNdZgIRr_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  switch (letIn) {
    case 0: {
      cIf_onMessage(_c, &Context(_c)->cIf_EUe01qAm, 0, m, &cIf_EUe01qAm_sendMessage);
      cIf_onMessage(_c, &Context(_c)->cIf_mMF355pB, 0, m, &cIf_mMF355pB_sendMessage);
      break;
    }
    case 1: {
      break;
    }
    default: return;
  }
}

void Heavy_pd_reed::cSlice_TgnqeOKH_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  switch (letIn) {
    case 0: {
      cIf_onMessage(_c, &Context(_c)->cIf_ezN4GYLL, 0, m, &cIf_ezN4GYLL_sendMessage);
      cIf_onMessage(_c, &Context(_c)->cIf_CRxI68mZ, 0, m, &cIf_CRxI68mZ_sendMessage);
      break;
    }
    case 1: {
      break;
    }
    default: return;
  }
}

void Heavy_pd_reed::cVar_07qc18Re_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_GREATER_THAN, 0.0f, 0, m, &cBinop_52FTZso5_sendMessage);
  cIf_onMessage(_c, &Context(_c)->cIf_1lG3BbLx, 0, m, &cIf_1lG3BbLx_sendMessage);
}

void Heavy_pd_reed::cUnop_jcU9kCTG_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_EQ, 0.0f, 0, m, &cBinop_Bcw2Dam9_sendMessage);
  cBinop_onMessage(_c, &Context(_c)->cBinop_tSSPaIh0, HV_BINOP_EQ, 1, m, &cBinop_tSSPaIh0_sendMessage);
}

void Heavy_pd_reed::cUnop_RBI1oOZS_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_EQ, 0.0f, 0, m, &cBinop_Bcw2Dam9_sendMessage);
  cBinop_onMessage(_c, &Context(_c)->cBinop_tSSPaIh0, HV_BINOP_EQ, 1, m, &cBinop_tSSPaIh0_sendMessage);
}

void Heavy_pd_reed::cIf_1lG3BbLx_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  switch (letIn) {
    case 0: {
      cUnop_onMessage(_c, HV_UNOP_CEIL, m, &cUnop_RBI1oOZS_sendMessage);
      break;
    }
    case 1: {
      cUnop_onMessage(_c, HV_UNOP_FLOOR, m, &cUnop_jcU9kCTG_sendMessage);
      break;
    }
    default: return;
  }
}

void Heavy_pd_reed::cBinop_52FTZso5_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cIf_onMessage(_c, &Context(_c)->cIf_1lG3BbLx, 1, m, &cIf_1lG3BbLx_sendMessage);
}

void Heavy_pd_reed::cIf_mMF355pB_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  switch (letIn) {
    case 0: {
      break;
    }
    case 1: {
      cBinop_k_onMessage(_c, NULL, HV_BINOP_DIVIDE, 127.0f, 0, m, &cBinop_UgtuprHd_sendMessage);
      break;
    }
    default: return;
  }
}

void Heavy_pd_reed::cIf_CRxI68mZ_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  switch (letIn) {
    case 0: {
      break;
    }
    case 1: {
      cBinop_k_onMessage(_c, NULL, HV_BINOP_SUBTRACT, 69.0f, 0, m, &cBinop_didHFK2q_sendMessage);
      break;
    }
    default: return;
  }
}

void Heavy_pd_reed::cIf_EUe01qAm_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  switch (letIn) {
    case 0: {
      break;
    }
    case 1: {
      cBinop_k_onMessage(_c, NULL, HV_BINOP_DIVIDE, 127.0f, 0, m, &cBinop_UgtuprHd_sendMessage);
      break;
    }
    default: return;
  }
}

void Heavy_pd_reed::cIf_ezN4GYLL_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  switch (letIn) {
    case 0: {
      break;
    }
    case 1: {
      cBinop_k_onMessage(_c, NULL, HV_BINOP_SUBTRACT, 69.0f, 0, m, &cBinop_didHFK2q_sendMessage);
      break;
    }
    default: return;
  }
}

void Heavy_pd_reed::cBinop_aVIXyG4F_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_onMessage(_c, &Context(_c)->cBinop_tSSPaIh0, HV_BINOP_EQ, 0, m, &cBinop_tSSPaIh0_sendMessage);
  cBinop_k_onMessage(_c, NULL, HV_BINOP_MAX, 1.0f, 0, m, &cBinop_KcxAzs7Q_sendMessage);
}

void Heavy_pd_reed::cBinop_Bcw2Dam9_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cCast_onMessage(_c, HV_CAST_FLOAT, 0, m, &cCast_CtiGCLiJ_sendMessage);
  cCast_onMessage(_c, HV_CAST_FLOAT, 0, m, &cCast_79HAMOLt_sendMessage);
}

void Heavy_pd_reed::cBinop_tSSPaIh0_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cCast_onMessage(_c, HV_CAST_FLOAT, 0, m, &cCast_KJsHAI80_sendMessage);
  cCast_onMessage(_c, HV_CAST_FLOAT, 0, m, &cCast_tG4VuXIP_sendMessage);
}

void Heavy_pd_reed::cCast_tG4VuXIP_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cIf_onMessage(_c, &Context(_c)->cIf_ezN4GYLL, 1, m, &cIf_ezN4GYLL_sendMessage);
}

void Heavy_pd_reed::cCast_KJsHAI80_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cIf_onMessage(_c, &Context(_c)->cIf_mMF355pB, 1, m, &cIf_mMF355pB_sendMessage);
}

void Heavy_pd_reed::cCast_79HAMOLt_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cIf_onMessage(_c, &Context(_c)->cIf_CRxI68mZ, 1, m, &cIf_CRxI68mZ_sendMessage);
}

void Heavy_pd_reed::cCast_CtiGCLiJ_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cIf_onMessage(_c, &Context(_c)->cIf_EUe01qAm, 1, m, &cIf_EUe01qAm_sendMessage);
}

void Heavy_pd_reed::cBinop_KcxAzs7Q_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
}

void Heavy_pd_reed::cBinop_gzPUl1af_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_MAX, 40.0f, 0, m, &cBinop_BN9dJnIB_sendMessage);
}

void Heavy_pd_reed::cBinop_BN9dJnIB_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cVar_onMessage(_c, &Context(_c)->cVar_uG5P6C7R, 0, m, &cVar_uG5P6C7R_sendMessage);
  cVar_onMessage(_c, &Context(_c)->cVar_qFkDGcrG, 0, m, &cVar_qFkDGcrG_sendMessage);
}

void Heavy_pd_reed::cVar_uG5P6C7R_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_onMessage(_c, &Context(_c)->cBinop_YnRPf3yh, HV_BINOP_MULTIPLY, 0, m, &cBinop_YnRPf3yh_sendMessage);
}

void Heavy_pd_reed::cMsg_RA1QVhqR_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(1);
  msg_init(m, 1, msg_getTimestamp(n));
  msg_setSymbol(m, 0, "samplerate");
  cSystem_onMessage(_c, NULL, 0, m, &cSystem_rlEZYT2d_sendMessage);
}

void Heavy_pd_reed::cSystem_rlEZYT2d_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cMsg_hM2EgjyN_sendMessage(_c, 0, m);
}

void Heavy_pd_reed::cBinop_YnRPf3yh_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_MIN, 1.0f, 0, m, &cBinop_3FgaWUQw_sendMessage);
}

void Heavy_pd_reed::cBinop_QCsRGF5z_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_onMessage(_c, &Context(_c)->cBinop_YnRPf3yh, HV_BINOP_MULTIPLY, 1, m, &cBinop_YnRPf3yh_sendMessage);
}

void Heavy_pd_reed::cMsg_hM2EgjyN_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(2);
  msg_init(m, 2, msg_getTimestamp(n));
  msg_setFloat(m, 0, 6.28319f);
  msg_setElementToFrom(m, 1, n, 0);
  cBinop_k_onMessage(_c, NULL, HV_BINOP_DIVIDE, 0.0f, 0, m, &cBinop_QCsRGF5z_sendMessage);
}

void Heavy_pd_reed::cBinop_3FgaWUQw_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_MAX, 0.0f, 0, m, &cBinop_749TrdIO_sendMessage);
}

void Heavy_pd_reed::cBinop_749TrdIO_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_SUBTRACT, 1.0f, 0, m, &cBinop_CtW51goG_sendMessage);
  sVarf_onMessage(_c, &Context(_c)->sVarf_aRyLBzv3, m);
}

void Heavy_pd_reed::cBinop_CtW51goG_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  sVarf_onMessage(_c, &Context(_c)->sVarf_q1RCY3Z2, m);
}

void Heavy_pd_reed::cVar_qFkDGcrG_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_onMessage(_c, &Context(_c)->cBinop_lV4LSCIj, HV_BINOP_MULTIPLY, 0, m, &cBinop_lV4LSCIj_sendMessage);
}

void Heavy_pd_reed::cMsg_rEStrFnF_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(1);
  msg_init(m, 1, msg_getTimestamp(n));
  msg_setSymbol(m, 0, "samplerate");
  cSystem_onMessage(_c, NULL, 0, m, &cSystem_xMEpvlMW_sendMessage);
}

void Heavy_pd_reed::cSystem_xMEpvlMW_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cMsg_Z5nuNFEv_sendMessage(_c, 0, m);
}

void Heavy_pd_reed::cBinop_lV4LSCIj_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_MIN, 1.0f, 0, m, &cBinop_tBuaXb0t_sendMessage);
}

void Heavy_pd_reed::cBinop_dGuHSiPW_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_onMessage(_c, &Context(_c)->cBinop_lV4LSCIj, HV_BINOP_MULTIPLY, 1, m, &cBinop_lV4LSCIj_sendMessage);
}

void Heavy_pd_reed::cMsg_Z5nuNFEv_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(2);
  msg_init(m, 2, msg_getTimestamp(n));
  msg_setFloat(m, 0, 6.28319f);
  msg_setElementToFrom(m, 1, n, 0);
  cBinop_k_onMessage(_c, NULL, HV_BINOP_DIVIDE, 0.0f, 0, m, &cBinop_dGuHSiPW_sendMessage);
}

void Heavy_pd_reed::cBinop_tBuaXb0t_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_MAX, 0.0f, 0, m, &cBinop_0NofVorR_sendMessage);
}

void Heavy_pd_reed::cBinop_0NofVorR_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_SUBTRACT, 1.0f, 0, m, &cBinop_O3vrMUHy_sendMessage);
  sVarf_onMessage(_c, &Context(_c)->sVarf_ppdL7YLl, m);
}

void Heavy_pd_reed::cBinop_O3vrMUHy_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  sVarf_onMessage(_c, &Context(_c)->sVarf_lgozoFCy, m);
}

void Heavy_pd_reed::cSwitchcase_d6n2B2cd_onMessage(HeavyContextInterface *_c, void *o, int letIn, const HvMessage *const m, void *sendMessage) {
  int msgIndex = 0;
  switch (msg_getHash(m, msgIndex)) {
    case 0x6D60E6E: { // "symbol"
      msgIndex = 1;
      break;
    }
  }
  switch (msg_getHash(m, msgIndex)) {
    case 0x0: { // "0.0"
      cCast_onMessage(_c, HV_CAST_BANG, 0, m, &cCast_guciIcCQ_sendMessage);
      break;
    }
    default: {
      cMsg_UOSpgRvr_sendMessage(_c, 0, m);
      break;
    }
  }
}

void Heavy_pd_reed::cCast_guciIcCQ_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cVar_onMessage(_c, &Context(_c)->cVar_ftc3ydUq, 0, m, &cVar_ftc3ydUq_sendMessage);
}

void Heavy_pd_reed::cVar_ftc3ydUq_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cMsg_xbfi7zx7_sendMessage(_c, 0, m);
}

void Heavy_pd_reed::cCast_xOV2EXvy_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  sPhasor_k_onMessage(_c, &Context(_c)->sPhasor_bl0qx2iL, 0, m);
}

void Heavy_pd_reed::cCast_DZhEwjAj_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_onMessage(_c, &Context(_c)->cBinop_UbgqjEX8, HV_BINOP_MULTIPLY, 0, m, &cBinop_UbgqjEX8_sendMessage);
}

void Heavy_pd_reed::cCast_Bfein9jo_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_onMessage(_c, &Context(_c)->cBinop_UbgqjEX8, HV_BINOP_MULTIPLY, 1, m, &cBinop_UbgqjEX8_sendMessage);
}

void Heavy_pd_reed::cCast_FnT1F8zT_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_onMessage(_c, &Context(_c)->cBinop_UbgqjEX8, HV_BINOP_MULTIPLY, 0, m, &cBinop_UbgqjEX8_sendMessage);
}

void Heavy_pd_reed::cBinop_UbgqjEX8_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_MIN, 15000.0f, 0, m, &cBinop_gzPUl1af_sendMessage);
}

void Heavy_pd_reed::cBinop_UgtuprHd_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cSwitchcase_d6n2B2cd_onMessage(_c, NULL, 0, m, NULL);
}

void Heavy_pd_reed::cMsg_xbfi7zx7_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(2);
  msg_init(m, 2, msg_getTimestamp(n));
  msg_setFloat(m, 0, 0.0f);
  msg_setElementToFrom(m, 1, n, 0);
  sLine_onMessage(_c, &Context(_c)->sLine_IuAtuwru, 0, m, NULL);
}

void Heavy_pd_reed::cMsg_UOSpgRvr_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(2);
  msg_init(m, 2, msg_getTimestamp(n));
  msg_setElementToFrom(m, 0, n, 0);
  msg_setFloat(m, 1, 8.0f);
  sLine_onMessage(_c, &Context(_c)->sLine_IuAtuwru, 0, m, NULL);
}

void Heavy_pd_reed::cReceive_73rzfRKN_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cVar_onMessage(_c, &Context(_c)->cVar_07qc18Re, 0, m, &cVar_07qc18Re_sendMessage);
  cMsg_RA1QVhqR_sendMessage(_c, 0, m);
  cVar_onMessage(_c, &Context(_c)->cVar_uG5P6C7R, 0, m, &cVar_uG5P6C7R_sendMessage);
  cMsg_rEStrFnF_sendMessage(_c, 0, m);
  cVar_onMessage(_c, &Context(_c)->cVar_qFkDGcrG, 0, m, &cVar_qFkDGcrG_sendMessage);
}

void Heavy_pd_reed::cReceive_UHEKAI7z_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cSlice_onMessage(_c, &Context(_c)->cSlice_Ki6hlXA8, 0, m, &cSlice_Ki6hlXA8_sendMessage);
  cSlice_onMessage(_c, &Context(_c)->cSlice_UNdZgIRr, 0, m, &cSlice_UNdZgIRr_sendMessage);
  cSlice_onMessage(_c, &Context(_c)->cSlice_TgnqeOKH, 0, m, &cSlice_TgnqeOKH_sendMessage);
}

void Heavy_pd_reed::cReceive_t5oOtJid_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cCast_onMessage(_c, HV_CAST_FLOAT, 0, m, &cCast_Bfein9jo_sendMessage);
  cCast_onMessage(_c, HV_CAST_BANG, 0, m, &cCast_FnT1F8zT_sendMessage);
}

void Heavy_pd_reed::cReceive_MGhlpn5B_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cVar_onMessage(_c, &Context(_c)->cVar_ftc3ydUq, 1, m, &cVar_ftc3ydUq_sendMessage);
}



/*
 * Code for expr~ implementation
 * Write out the generic implementation code
 */

 // per class code

 // per object code


/*
 * Context Process Implementation
 */

int Heavy_pd_reed::process(float **inputBuffers, float **outputBuffers, int n) {
  while (hLp_hasData(&inQueue)) {
    hv_uint32_t numBytes = 0;
    ReceiverMessagePair *p = reinterpret_cast<ReceiverMessagePair *>(hLp_getReadBuffer(&inQueue, &numBytes));
    hv_assert(numBytes >= sizeof(ReceiverMessagePair));
    scheduleMessageForReceiver(p->receiverHash, &p->msg);
    hLp_consume(&inQueue);
  }

  sendBangToReceiver(0xDD21C0EB); // send to __hv_bang~ on next cycle
  const int n4 = n & ~HV_N_SIMD_MASK; // ensure that the block size is a multiple of HV_N_SIMD

  // temporary signal vars
  hv_bufferf_t Bf0, Bf1;

  // input and output vars
  hv_bufferf_t O0;

  // declare and init the zero buffer
  hv_bufferf_t ZERO; __hv_zero_f(VOf(ZERO));

  hv_uint32_t nextBlock = blockStartTimestamp;
  for (int n = 0; n < n4; n += HV_N_SIMD) {

    // process all of the messages for this block
    nextBlock += HV_N_SIMD;
    while (mq_hasMessageBefore(&mq, nextBlock)) {
      MessageNode *const node = mq_peek(&mq);
      node->sendMessage(this, node->let, node->m);
      mq_pop(&mq);
    }

    

    // zero output buffers
    __hv_zero_f(VOf(O0));

    // process all signal functions
    __hv_phasor_k_f(&sPhasor_bl0qx2iL, VOf(Bf0));
    __hv_var_k_f(VOf(Bf1), 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f);
    __hv_sub_f(VIf(Bf0), VIf(Bf1), VOf(Bf1));
    __hv_varread_f(&sVarf_aRyLBzv3, VOf(Bf0));
    __hv_mul_f(VIf(Bf1), VIf(Bf0), VOf(Bf0));
    __hv_varread_f(&sVarf_q1RCY3Z2, VOf(Bf1));
    __hv_rpole_f(&sRPole_1HA7VTtS, VIf(Bf0), VIf(Bf1), VOf(Bf1));
    __hv_varread_f(&sVarf_ppdL7YLl, VOf(Bf0));
    __hv_mul_f(VIf(Bf1), VIf(Bf0), VOf(Bf0));
    __hv_varread_f(&sVarf_lgozoFCy, VOf(Bf1));
    __hv_rpole_f(&sRPole_iVrR02mQ, VIf(Bf0), VIf(Bf1), VOf(Bf1));
    __hv_line_f(&sLine_IuAtuwru, VOf(Bf0));
    __hv_mul_f(VIf(Bf1), VIf(Bf0), VOf(Bf0));
    __hv_add_f(VIf(Bf0), VIf(O0), VOf(O0));

    // save output vars to output buffer
    __hv_store_f(outputBuffers[0]+n, VIf(O0));
  }

  blockStartTimestamp = nextBlock;

  return n4; // return the number of frames processed

}

int Heavy_pd_reed::processInline(float *inputBuffers, float *outputBuffers, int n4) {
  hv_assert(!(n4 & HV_N_SIMD_MASK)); // ensure that n4 is a multiple of HV_N_SIMD

  // define the heavy input buffer for 0 channel(s)
  float **const bIn = NULL;

  // define the heavy output buffer for 1 channel(s)
  float **const bOut = &outputBuffers;

  int n = process(bIn, bOut, n4);
  return n;
}

int Heavy_pd_reed::processInlineInterleaved(float *inputBuffers, float *outputBuffers, int n4) {
  hv_assert(n4 & ~HV_N_SIMD_MASK); // ensure that n4 is a multiple of HV_N_SIMD

  // define the heavy input buffer for 0 channel(s), uninterleave
  float *const bIn = NULL;

  // define the heavy output buffer for 1 channel(s)
  float *const bOut = outputBuffers;

  int n = processInline(bIn, bOut, n4);

  

  return n;
}
