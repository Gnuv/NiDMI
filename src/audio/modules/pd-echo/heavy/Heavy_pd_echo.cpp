/** Drawn by hvcc from the patch beside it; Heavy's runtime: ISC. */

#include "Heavy_pd_echo.hpp"

#include <new>

#define Context(_c) static_cast<Heavy_pd_echo *>(_c)


/*
 * C Functions
 */

extern "C" {
  HV_EXPORT HeavyContextInterface *hv_pd_echo_new(double sampleRate) {
    // allocate aligned memory
    void *ptr = hv_malloc(sizeof(Heavy_pd_echo));
    // ensure non-null
    if (!ptr) return nullptr;
    // call constructor
    new(ptr) Heavy_pd_echo(sampleRate);
    return Context(ptr);
  }

  HV_EXPORT HeavyContextInterface *hv_pd_echo_new_with_options(double sampleRate,
      int poolKb, int inQueueKb, int outQueueKb) {
    // allocate aligned memory
    void *ptr = hv_malloc(sizeof(Heavy_pd_echo));
    // ensure non-null
    if (!ptr) return nullptr;
    // call constructor
    new(ptr) Heavy_pd_echo(sampleRate, poolKb, inQueueKb, outQueueKb);
    return Context(ptr);
  }

  HV_EXPORT void hv_pd_echo_free(HeavyContextInterface *instance) {
    // call destructor
    Context(instance)->~Heavy_pd_echo();
    // free memory
    hv_free(instance);
  }
} // extern "C"







/*
 * Class Functions
 */

Heavy_pd_echo::Heavy_pd_echo(double sampleRate, int poolKb, int inQueueKb, int outQueueKb)
    : HeavyContext(sampleRate, poolKb, inQueueKb, outQueueKb) {
  numBytes += sLine_init(&sLine_3shVv5UT);
  numBytes += sTabhead_init(&sTabhead_XY4nttSt, &hTable_YnRPf3yh);
  numBytes += sTabread_init(&sTabread_2JxkSSVD, &hTable_YnRPf3yh, false);
  numBytes += sTabread_init(&sTabread_Mf2h5M9G, &hTable_YnRPf3yh, false);
  numBytes += sRPole_init(&sRPole_didHFK2q);
  numBytes += sLine_init(&sLine_GgXkH1zx);
  numBytes += sTabwrite_init(&sTabwrite_1lG3BbLx, &hTable_Bcw2Dam9);
  numBytes += sTabhead_init(&sTabhead_InrWvMG1, &hTable_Bcw2Dam9);
  numBytes += sTabread_init(&sTabread_qxvvhsp3, &hTable_Bcw2Dam9, false);
  numBytes += sTabread_init(&sTabread_8MX9T4Fi, &hTable_Bcw2Dam9, false);
  numBytes += sRPole_init(&sRPole_uF7g9lcd);
  numBytes += sTabwrite_init(&sTabwrite_Bfein9jo, &hTable_YnRPf3yh);
  numBytes += sLine_init(&sLine_ayY20948);
  numBytes += cVar_init_s(&cVar_Rg1y7Jw6, "del-pdecho-l");
  numBytes += sVarf_init(&sVarf_9yZI60sJ, 0.0f, 0.0f, false);
  numBytes += sVarf_init(&sVarf_qTEugnPu, 0.0f, 0.0f, false);
  numBytes += sVarf_init(&sVarf_cbaY7sUM, 0.0f, 0.0f, false);
  numBytes += cVar_init_s(&cVar_9oTAvJN6, "del-pdecho-r");
  numBytes += sVarf_init(&sVarf_6hQsrpyV, 0.0f, 0.0f, false);
  numBytes += sVarf_init(&sVarf_Ja9mHCLb, 0.0f, 0.0f, false);
  numBytes += sVarf_init(&sVarf_bOMp1qnl, 0.0f, 0.0f, false);
  numBytes += cVar_init_f(&cVar_GxKZtBGR, 4000.0f);
  numBytes += cBinop_init(&cBinop_iLMiRIIe, 0.0f); // __mul
  numBytes += sVarf_init(&sVarf_JVdktPVT, 0.0f, 0.0f, false);
  numBytes += sVarf_init(&sVarf_FTH0U94N, 0.0f, 0.0f, false);
  numBytes += cVar_init_f(&cVar_s6mzk40W, 4000.0f);
  numBytes += cBinop_init(&cBinop_Go2A9rXQ, 0.0f); // __mul
  numBytes += sVarf_init(&sVarf_Jnv7vGYz, 0.0f, 0.0f, false);
  numBytes += sVarf_init(&sVarf_ZPxztDMv, 0.0f, 0.0f, false);
  numBytes += cDelay_init(this, &cDelay_KJsHAI80, 0.0f);
  numBytes += cDelay_init(this, &cDelay_2ayrDrYY, 0.0f);
  numBytes += hTable_init(&hTable_Bcw2Dam9, 256);
  numBytes += cDelay_init(this, &cDelay_5SmkHqAV, 0.0f);
  numBytes += cDelay_init(this, &cDelay_rrTpAjiq, 0.0f);
  numBytes += hTable_init(&hTable_YnRPf3yh, 256);
  
  // schedule a message to trigger all loadbangs via the __hv_init receiver
  scheduleMessageForReceiver(0xCE5CC65B, msg_initWithBang(HV_MESSAGE_ON_STACK(1), 0));
}

Heavy_pd_echo::~Heavy_pd_echo() {
  hTable_free(&hTable_Bcw2Dam9);
  hTable_free(&hTable_YnRPf3yh);
}

HvTable *Heavy_pd_echo::getTableForHash(hv_uint32_t tableHash) {switch (tableHash) {
    case 0x8D688F0: return &hTable_Bcw2Dam9; // del-pdecho-l
    case 0xCCE87401: return &hTable_YnRPf3yh; // del-pdecho-r
    default: return nullptr;
  }
}

void Heavy_pd_echo::scheduleMessageForReceiver(hv_uint32_t receiverHash, HvMessage *m) {
  switch (receiverHash) {
    case 0xCE5CC65B: { // __hv_init
      mq_addMessageByTimestamp(&mq, m, 0, &cReceive_32e8mA8o_sendMessage);
      break;
    }
    case 0xF1E7CD16: { // feedback
      mq_addMessageByTimestamp(&mq, m, 0, &cReceive_vob9PSSl_sendMessage);
      break;
    }
    case 0x764F1C36: { // mix
      mq_addMessageByTimestamp(&mq, m, 0, &cReceive_tsyA7HDZ_sendMessage);
      break;
    }
    case 0x8E55AA5F: { // time
      mq_addMessageByTimestamp(&mq, m, 0, &cReceive_eiXSs9AM_sendMessage);
      break;
    }
    case 0xE81E0DC4: { // tone
      mq_addMessageByTimestamp(&mq, m, 0, &cReceive_WXWGVKPx_sendMessage);
      break;
    }
    default: return;
  }
}

int Heavy_pd_echo::getParameterInfo(int index, HvParameterInfo *info) {
  if (info != nullptr) {
    switch (index) {
      case 0: {
        info->name = "feedback";
        info->hash = 0xF1E7CD16;
        info->type = HvParameterType::HV_PARAM_TYPE_PARAMETER_IN;
        info->minVal = 0.0f;
        info->maxVal = 0.95f;
        info->defaultVal = 0.45f;
        break;
      }
      case 1: {
        info->name = "mix";
        info->hash = 0x764F1C36;
        info->type = HvParameterType::HV_PARAM_TYPE_PARAMETER_IN;
        info->minVal = 0.0f;
        info->maxVal = 1.0f;
        info->defaultVal = 0.35f;
        break;
      }
      case 2: {
        info->name = "time";
        info->hash = 0x8E55AA5F;
        info->type = HvParameterType::HV_PARAM_TYPE_PARAMETER_IN;
        info->minVal = 20.0f;
        info->maxVal = 1000.0f;
        info->defaultVal = 350.0f;
        break;
      }
      case 3: {
        info->name = "tone";
        info->hash = 0xE81E0DC4;
        info->type = HvParameterType::HV_PARAM_TYPE_PARAMETER_IN;
        info->minVal = 200.0f;
        info->maxVal = 12000.0f;
        info->defaultVal = 4000.0f;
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
  return 4;
}



/*
 * Send Function Implementations
 */


void Heavy_pd_echo::cMsg_Rije6LjR_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(1);
  msg_init(m, 1, msg_getTimestamp(n));
  msg_setSymbol(m, 0, "samplerate");
  cSystem_onMessage(_c, NULL, 0, m, &cSystem_40nE1Z2X_sendMessage);
}

void Heavy_pd_echo::cSystem_40nE1Z2X_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_DIVIDE, 1000.0f, 0, m, &cBinop_LiHGWwJr_sendMessage);
}

void Heavy_pd_echo::cVar_Rg1y7Jw6_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cMsg_0Sp7ZNpg_sendMessage(_c, 0, m);
}

void Heavy_pd_echo::cSystem_vx4skj2Y_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_SUBTRACT, 1.0f, 0, m, &cBinop_AywsW0vC_sendMessage);
  sVarf_onMessage(_c, &Context(_c)->sVarf_9yZI60sJ, m);
}

void Heavy_pd_echo::cBinop_LiHGWwJr_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  sVarf_onMessage(_c, &Context(_c)->sVarf_qTEugnPu, m);
}

void Heavy_pd_echo::cMsg_0Sp7ZNpg_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(3);
  msg_init(m, 3, msg_getTimestamp(n));
  msg_setSymbol(m, 0, "table");
  msg_setElementToFrom(m, 1, n, 0);
  msg_setSymbol(m, 2, "size");
  cSystem_onMessage(_c, NULL, 0, m, &cSystem_vx4skj2Y_sendMessage);
}

void Heavy_pd_echo::cBinop_AywsW0vC_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  sVarf_onMessage(_c, &Context(_c)->sVarf_cbaY7sUM, m);
}

void Heavy_pd_echo::cMsg_CzIhKF7r_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(1);
  msg_init(m, 1, msg_getTimestamp(n));
  msg_setSymbol(m, 0, "samplerate");
  cSystem_onMessage(_c, NULL, 0, m, &cSystem_1ijayAgZ_sendMessage);
}

void Heavy_pd_echo::cSystem_1ijayAgZ_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_DIVIDE, 1000.0f, 0, m, &cBinop_HUmSGSNP_sendMessage);
}

void Heavy_pd_echo::cVar_9oTAvJN6_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cMsg_PdyfJgP0_sendMessage(_c, 0, m);
}

void Heavy_pd_echo::cSystem_bPe8lDXy_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_SUBTRACT, 1.0f, 0, m, &cBinop_CGZAJkSz_sendMessage);
  sVarf_onMessage(_c, &Context(_c)->sVarf_6hQsrpyV, m);
}

void Heavy_pd_echo::cBinop_HUmSGSNP_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  sVarf_onMessage(_c, &Context(_c)->sVarf_Ja9mHCLb, m);
}

void Heavy_pd_echo::cMsg_PdyfJgP0_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(3);
  msg_init(m, 3, msg_getTimestamp(n));
  msg_setSymbol(m, 0, "table");
  msg_setElementToFrom(m, 1, n, 0);
  msg_setSymbol(m, 2, "size");
  cSystem_onMessage(_c, NULL, 0, m, &cSystem_bPe8lDXy_sendMessage);
}

void Heavy_pd_echo::cBinop_CGZAJkSz_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  sVarf_onMessage(_c, &Context(_c)->sVarf_bOMp1qnl, m);
}

void Heavy_pd_echo::cVar_GxKZtBGR_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_onMessage(_c, &Context(_c)->cBinop_iLMiRIIe, HV_BINOP_MULTIPLY, 0, m, &cBinop_iLMiRIIe_sendMessage);
}

void Heavy_pd_echo::cMsg_TmfO7ejY_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(1);
  msg_init(m, 1, msg_getTimestamp(n));
  msg_setSymbol(m, 0, "samplerate");
  cSystem_onMessage(_c, NULL, 0, m, &cSystem_QdbVzyAR_sendMessage);
}

void Heavy_pd_echo::cSystem_QdbVzyAR_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cMsg_UzwV1lot_sendMessage(_c, 0, m);
}

void Heavy_pd_echo::cBinop_iLMiRIIe_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_MIN, 1.0f, 0, m, &cBinop_qNdd1Yuk_sendMessage);
}

void Heavy_pd_echo::cBinop_7p2yismQ_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_onMessage(_c, &Context(_c)->cBinop_iLMiRIIe, HV_BINOP_MULTIPLY, 1, m, &cBinop_iLMiRIIe_sendMessage);
}

void Heavy_pd_echo::cMsg_UzwV1lot_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(2);
  msg_init(m, 2, msg_getTimestamp(n));
  msg_setFloat(m, 0, 6.28319f);
  msg_setElementToFrom(m, 1, n, 0);
  cBinop_k_onMessage(_c, NULL, HV_BINOP_DIVIDE, 0.0f, 0, m, &cBinop_7p2yismQ_sendMessage);
}

void Heavy_pd_echo::cBinop_qNdd1Yuk_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_MAX, 0.0f, 0, m, &cBinop_Zi97O0gh_sendMessage);
}

void Heavy_pd_echo::cBinop_Zi97O0gh_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_SUBTRACT, 1.0f, 0, m, &cBinop_2BOLpVnG_sendMessage);
  sVarf_onMessage(_c, &Context(_c)->sVarf_FTH0U94N, m);
}

void Heavy_pd_echo::cBinop_2BOLpVnG_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  sVarf_onMessage(_c, &Context(_c)->sVarf_JVdktPVT, m);
}

void Heavy_pd_echo::cVar_s6mzk40W_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_onMessage(_c, &Context(_c)->cBinop_Go2A9rXQ, HV_BINOP_MULTIPLY, 0, m, &cBinop_Go2A9rXQ_sendMessage);
}

void Heavy_pd_echo::cMsg_WKyQEINo_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(1);
  msg_init(m, 1, msg_getTimestamp(n));
  msg_setSymbol(m, 0, "samplerate");
  cSystem_onMessage(_c, NULL, 0, m, &cSystem_rcOkQQ6J_sendMessage);
}

void Heavy_pd_echo::cSystem_rcOkQQ6J_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cMsg_ilJbDWcF_sendMessage(_c, 0, m);
}

void Heavy_pd_echo::cBinop_Go2A9rXQ_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_MIN, 1.0f, 0, m, &cBinop_m2GyHxmo_sendMessage);
}

void Heavy_pd_echo::cBinop_AzrFgQ11_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_onMessage(_c, &Context(_c)->cBinop_Go2A9rXQ, HV_BINOP_MULTIPLY, 1, m, &cBinop_Go2A9rXQ_sendMessage);
}

void Heavy_pd_echo::cMsg_ilJbDWcF_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(2);
  msg_init(m, 2, msg_getTimestamp(n));
  msg_setFloat(m, 0, 6.28319f);
  msg_setElementToFrom(m, 1, n, 0);
  cBinop_k_onMessage(_c, NULL, HV_BINOP_DIVIDE, 0.0f, 0, m, &cBinop_AzrFgQ11_sendMessage);
}

void Heavy_pd_echo::cBinop_m2GyHxmo_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_MAX, 0.0f, 0, m, &cBinop_xQ4LWXev_sendMessage);
}

void Heavy_pd_echo::cBinop_xQ4LWXev_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_SUBTRACT, 1.0f, 0, m, &cBinop_5dDc1Nl5_sendMessage);
  sVarf_onMessage(_c, &Context(_c)->sVarf_ZPxztDMv, m);
}

void Heavy_pd_echo::cBinop_5dDc1Nl5_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  sVarf_onMessage(_c, &Context(_c)->sVarf_Jnv7vGYz, m);
}

void Heavy_pd_echo::cMsg_e3MYYXxA_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(1);
  msg_init(m, 1, msg_getTimestamp(n));
  msg_setSymbol(m, 0, "samplerate");
  cSystem_onMessage(_c, NULL, 0, m, &cSystem_zHYbKLhc_sendMessage);
}

void Heavy_pd_echo::cSystem_zHYbKLhc_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_DIVIDE, 1000.0f, 0, m, &cBinop_G6ZIa7k6_sendMessage);
}

void Heavy_pd_echo::cDelay_KJsHAI80_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const m) {
  cDelay_clearExecutingMessage(&Context(_c)->cDelay_KJsHAI80, m);
  cDelay_onMessage(_c, &Context(_c)->cDelay_2ayrDrYY, 0, m, &cDelay_2ayrDrYY_sendMessage);
  cDelay_onMessage(_c, &Context(_c)->cDelay_KJsHAI80, 0, m, &cDelay_KJsHAI80_sendMessage);
  sTabwrite_onMessage(_c, &Context(_c)->sTabwrite_1lG3BbLx, 1, m, NULL);
}

void Heavy_pd_echo::cDelay_2ayrDrYY_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const m) {
  cDelay_clearExecutingMessage(&Context(_c)->cDelay_2ayrDrYY, m);
  cMsg_gzu3GA0x_sendMessage(_c, 0, m);
}

void Heavy_pd_echo::cSwitchcase_bl0qx2iL_onMessage(HeavyContextInterface *_c, void *o, int letIn, const HvMessage *const m, void *sendMessage) {
  int msgIndex = 0;
  switch (msg_getHash(m, msgIndex)) {
    case 0x6D60E6E: { // "symbol"
      msgIndex = 1;
      break;
    }
  }
  switch (msg_getHash(m, msgIndex)) {
    case 0x47BE8354: { // "clear"
      cMsg_JsKYNfeT_sendMessage(_c, 0, m);
      break;
    }
    default: {
      break;
    }
  }
}

void Heavy_pd_echo::cBinop_KHag5vv7_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cMsg_F5Of2ICv_sendMessage(_c, 0, m);
}

void Heavy_pd_echo::hTable_Bcw2Dam9_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cMsg_XOp0YqWz_sendMessage(_c, 0, m);
  cDelay_onMessage(_c, &Context(_c)->cDelay_KJsHAI80, 2, m, &cDelay_KJsHAI80_sendMessage);
  cCast_onMessage(_c, HV_CAST_BANG, 0, m, &cCast_v2qMxcTe_sendMessage);
}

void Heavy_pd_echo::cMsg_F5Of2ICv_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(2);
  msg_init(m, 2, msg_getTimestamp(n));
  msg_setSymbol(m, 0, "resize");
  msg_setElementToFrom(m, 1, n, 0);
  hTable_onMessage(_c, &Context(_c)->hTable_Bcw2Dam9, 0, m, &hTable_Bcw2Dam9_sendMessage);
}

void Heavy_pd_echo::cBinop_G6ZIa7k6_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_MULTIPLY, 1100.0f, 0, m, &cBinop_KHag5vv7_sendMessage);
}

void Heavy_pd_echo::cMsg_gzu3GA0x_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(1);
  msg_init(m, 1, msg_getTimestamp(n));
  msg_setSymbol(m, 0, "mirror");
  hTable_onMessage(_c, &Context(_c)->hTable_Bcw2Dam9, 0, m, &hTable_Bcw2Dam9_sendMessage);
}

void Heavy_pd_echo::cCast_v2qMxcTe_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cDelay_onMessage(_c, &Context(_c)->cDelay_KJsHAI80, 0, m, &cDelay_KJsHAI80_sendMessage);
}

void Heavy_pd_echo::cMsg_XOp0YqWz_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(1);
  msg_init(m, 1, msg_getTimestamp(n));
  msg_setFloat(m, 0,  static_cast<float>(HV_N_SIMD));
  cDelay_onMessage(_c, &Context(_c)->cDelay_2ayrDrYY, 2, m, &cDelay_2ayrDrYY_sendMessage);
}

void Heavy_pd_echo::cMsg_JsKYNfeT_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(1);
  msg_init(m, 1, msg_getTimestamp(n));
  msg_setSymbol(m, 0, "clear");
  sTabwrite_onMessage(_c, &Context(_c)->sTabwrite_1lG3BbLx, 1, m, NULL);
}

void Heavy_pd_echo::cMsg_k578rAfi_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(1);
  msg_init(m, 1, msg_getTimestamp(n));
  msg_setSymbol(m, 0, "samplerate");
  cSystem_onMessage(_c, NULL, 0, m, &cSystem_sJUPqpng_sendMessage);
}

void Heavy_pd_echo::cSystem_sJUPqpng_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_DIVIDE, 1000.0f, 0, m, &cBinop_0xZVcbuA_sendMessage);
}

void Heavy_pd_echo::cDelay_5SmkHqAV_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const m) {
  cDelay_clearExecutingMessage(&Context(_c)->cDelay_5SmkHqAV, m);
  cDelay_onMessage(_c, &Context(_c)->cDelay_rrTpAjiq, 0, m, &cDelay_rrTpAjiq_sendMessage);
  cDelay_onMessage(_c, &Context(_c)->cDelay_5SmkHqAV, 0, m, &cDelay_5SmkHqAV_sendMessage);
  sTabwrite_onMessage(_c, &Context(_c)->sTabwrite_Bfein9jo, 1, m, NULL);
}

void Heavy_pd_echo::cDelay_rrTpAjiq_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const m) {
  cDelay_clearExecutingMessage(&Context(_c)->cDelay_rrTpAjiq, m);
  cMsg_QO3HBl5m_sendMessage(_c, 0, m);
}

void Heavy_pd_echo::cSwitchcase_rEStrFnF_onMessage(HeavyContextInterface *_c, void *o, int letIn, const HvMessage *const m, void *sendMessage) {
  int msgIndex = 0;
  switch (msg_getHash(m, msgIndex)) {
    case 0x6D60E6E: { // "symbol"
      msgIndex = 1;
      break;
    }
  }
  switch (msg_getHash(m, msgIndex)) {
    case 0x47BE8354: { // "clear"
      cMsg_v79NUwo7_sendMessage(_c, 0, m);
      break;
    }
    default: {
      break;
    }
  }
}

void Heavy_pd_echo::cBinop_rUEdVGtY_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cMsg_v7s3HicC_sendMessage(_c, 0, m);
}

void Heavy_pd_echo::hTable_YnRPf3yh_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cMsg_rDmYdx9D_sendMessage(_c, 0, m);
  cDelay_onMessage(_c, &Context(_c)->cDelay_5SmkHqAV, 2, m, &cDelay_5SmkHqAV_sendMessage);
  cCast_onMessage(_c, HV_CAST_BANG, 0, m, &cCast_ohLiLGhU_sendMessage);
}

void Heavy_pd_echo::cMsg_v7s3HicC_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(2);
  msg_init(m, 2, msg_getTimestamp(n));
  msg_setSymbol(m, 0, "resize");
  msg_setElementToFrom(m, 1, n, 0);
  hTable_onMessage(_c, &Context(_c)->hTable_YnRPf3yh, 0, m, &hTable_YnRPf3yh_sendMessage);
}

void Heavy_pd_echo::cBinop_0xZVcbuA_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_MULTIPLY, 1100.0f, 0, m, &cBinop_rUEdVGtY_sendMessage);
}

void Heavy_pd_echo::cMsg_QO3HBl5m_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(1);
  msg_init(m, 1, msg_getTimestamp(n));
  msg_setSymbol(m, 0, "mirror");
  hTable_onMessage(_c, &Context(_c)->hTable_YnRPf3yh, 0, m, &hTable_YnRPf3yh_sendMessage);
}

void Heavy_pd_echo::cCast_ohLiLGhU_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cDelay_onMessage(_c, &Context(_c)->cDelay_5SmkHqAV, 0, m, &cDelay_5SmkHqAV_sendMessage);
}

void Heavy_pd_echo::cMsg_rDmYdx9D_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(1);
  msg_init(m, 1, msg_getTimestamp(n));
  msg_setFloat(m, 0,  static_cast<float>(HV_N_SIMD));
  cDelay_onMessage(_c, &Context(_c)->cDelay_rrTpAjiq, 2, m, &cDelay_rrTpAjiq_sendMessage);
}

void Heavy_pd_echo::cMsg_v79NUwo7_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(1);
  msg_init(m, 1, msg_getTimestamp(n));
  msg_setSymbol(m, 0, "clear");
  sTabwrite_onMessage(_c, &Context(_c)->sTabwrite_Bfein9jo, 1, m, NULL);
}

void Heavy_pd_echo::cMsg_rIbqIr8H_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(2);
  msg_init(m, 2, msg_getTimestamp(n));
  msg_setElementToFrom(m, 0, n, 0);
  msg_setFloat(m, 1, 80.0f);
  sLine_onMessage(_c, &Context(_c)->sLine_3shVv5UT, 0, m, NULL);
}

void Heavy_pd_echo::cMsg_qEizTgVx_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(2);
  msg_init(m, 2, msg_getTimestamp(n));
  msg_setElementToFrom(m, 0, n, 0);
  msg_setFloat(m, 1, 20.0f);
  sLine_onMessage(_c, &Context(_c)->sLine_GgXkH1zx, 0, m, NULL);
}

void Heavy_pd_echo::cMsg_ePIxIJ2Z_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(2);
  msg_init(m, 2, msg_getTimestamp(n));
  msg_setElementToFrom(m, 0, n, 0);
  msg_setFloat(m, 1, 20.0f);
  sLine_onMessage(_c, &Context(_c)->sLine_ayY20948, 0, m, NULL);
}

void Heavy_pd_echo::cMsg_QJ8G2EMR_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(1);
  msg_init(m, 1, msg_getTimestamp(n));
  msg_setFloat(m, 0, 350.0f);
  cMsg_rIbqIr8H_sendMessage(_c, 0, m);
}

void Heavy_pd_echo::cMsg_VK52XCME_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(1);
  msg_init(m, 1, msg_getTimestamp(n));
  msg_setFloat(m, 0, 0.45f);
  cMsg_qEizTgVx_sendMessage(_c, 0, m);
}

void Heavy_pd_echo::cMsg_k1rR0HtK_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(1);
  msg_init(m, 1, msg_getTimestamp(n));
  msg_setFloat(m, 0, 0.35f);
  cMsg_ePIxIJ2Z_sendMessage(_c, 0, m);
}

void Heavy_pd_echo::cReceive_eiXSs9AM_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cMsg_rIbqIr8H_sendMessage(_c, 0, m);
}

void Heavy_pd_echo::cReceive_vob9PSSl_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cMsg_qEizTgVx_sendMessage(_c, 0, m);
}

void Heavy_pd_echo::cReceive_WXWGVKPx_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cVar_onMessage(_c, &Context(_c)->cVar_GxKZtBGR, 0, m, &cVar_GxKZtBGR_sendMessage);
  cVar_onMessage(_c, &Context(_c)->cVar_s6mzk40W, 0, m, &cVar_s6mzk40W_sendMessage);
}

void Heavy_pd_echo::cReceive_tsyA7HDZ_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cMsg_ePIxIJ2Z_sendMessage(_c, 0, m);
}

void Heavy_pd_echo::cReceive_32e8mA8o_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cMsg_TmfO7ejY_sendMessage(_c, 0, m);
  cVar_onMessage(_c, &Context(_c)->cVar_GxKZtBGR, 0, m, &cVar_GxKZtBGR_sendMessage);
  cMsg_WKyQEINo_sendMessage(_c, 0, m);
  cVar_onMessage(_c, &Context(_c)->cVar_s6mzk40W, 0, m, &cVar_s6mzk40W_sendMessage);
  cMsg_e3MYYXxA_sendMessage(_c, 0, m);
  cMsg_k578rAfi_sendMessage(_c, 0, m);
  cMsg_QJ8G2EMR_sendMessage(_c, 0, m);
  cMsg_VK52XCME_sendMessage(_c, 0, m);
  cMsg_k1rR0HtK_sendMessage(_c, 0, m);
  cVar_onMessage(_c, &Context(_c)->cVar_Rg1y7Jw6, 0, m, &cVar_Rg1y7Jw6_sendMessage);
  cMsg_Rije6LjR_sendMessage(_c, 0, m);
  cVar_onMessage(_c, &Context(_c)->cVar_9oTAvJN6, 0, m, &cVar_9oTAvJN6_sendMessage);
  cMsg_CzIhKF7r_sendMessage(_c, 0, m);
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

int Heavy_pd_echo::process(float **inputBuffers, float **outputBuffers, int n) {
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
  hv_bufferf_t Bf0, Bf1, Bf2, Bf3, Bf4, Bf5;
  hv_bufferi_t Bi0, Bi1;

  // input and output vars
  hv_bufferf_t O0, O1;
  hv_bufferf_t I0, I1;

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

    // load input buffers
    __hv_load_f(inputBuffers[0]+n, VOf(I0));
    __hv_load_f(inputBuffers[1]+n, VOf(I1));

    // zero output buffers
    __hv_zero_f(VOf(O0));
    __hv_zero_f(VOf(O1));

    // process all signal functions
    __hv_line_f(&sLine_3shVv5UT, VOf(Bf0));
    __hv_tabhead_f(&sTabhead_XY4nttSt, VOf(Bf1));
    __hv_var_k_f_r(VOf(Bf2), -1.0f, -2.0f, -3.0f, -4.0f, -5.0f, -6.0f, -7.0f, -8.0f);
    __hv_add_f(VIf(Bf1), VIf(Bf2), VOf(Bf2));
    __hv_varread_f(&sVarf_Ja9mHCLb, VOf(Bf1));
    __hv_mul_f(VIf(Bf0), VIf(Bf1), VOf(Bf1));
    __hv_varread_f(&sVarf_bOMp1qnl, VOf(Bf3));
    __hv_min_f(VIf(Bf1), VIf(Bf3), VOf(Bf3));
    __hv_zero_f(VOf(Bf1));
    __hv_max_f(VIf(Bf3), VIf(Bf1), VOf(Bf1));
    __hv_sub_f(VIf(Bf2), VIf(Bf1), VOf(Bf1));
    __hv_floor_f(VIf(Bf1), VOf(Bf2));
    __hv_varread_f(&sVarf_6hQsrpyV, VOf(Bf3));
    __hv_zero_f(VOf(Bf4));
    __hv_lt_f(VIf(Bf2), VIf(Bf4), VOf(Bf4));
    __hv_and_f(VIf(Bf3), VIf(Bf4), VOf(Bf4));
    __hv_add_f(VIf(Bf2), VIf(Bf4), VOf(Bf4));
    __hv_cast_fi(VIf(Bf4), VOi(Bi0));
    __hv_var_k_i(VOi(Bi1), 1, 1, 1, 1, 1, 1, 1, 1);
    __hv_add_i(VIi(Bi0), VIi(Bi1), VOi(Bi1));
    __hv_tabread_if(&sTabread_2JxkSSVD, VIi(Bi1), VOf(Bf4));
    __hv_tabread_if(&sTabread_Mf2h5M9G, VIi(Bi0), VOf(Bf3));
    __hv_sub_f(VIf(Bf4), VIf(Bf3), VOf(Bf4));
    __hv_sub_f(VIf(Bf1), VIf(Bf2), VOf(Bf2));
    __hv_fma_f(VIf(Bf4), VIf(Bf2), VIf(Bf3), VOf(Bf3));
    __hv_varread_f(&sVarf_ZPxztDMv, VOf(Bf2));
    __hv_mul_f(VIf(Bf3), VIf(Bf2), VOf(Bf2));
    __hv_varread_f(&sVarf_Jnv7vGYz, VOf(Bf4));
    __hv_rpole_f(&sRPole_didHFK2q, VIf(Bf2), VIf(Bf4), VOf(Bf4));
    __hv_line_f(&sLine_GgXkH1zx, VOf(Bf2));
    __hv_fma_f(VIf(Bf4), VIf(Bf2), VIf(I0), VOf(Bf4));
    __hv_tabwrite_f(&sTabwrite_1lG3BbLx, VIf(Bf4));
    __hv_tabhead_f(&sTabhead_InrWvMG1, VOf(Bf4));
    __hv_var_k_f_r(VOf(Bf1), -1.0f, -2.0f, -3.0f, -4.0f, -5.0f, -6.0f, -7.0f, -8.0f);
    __hv_add_f(VIf(Bf4), VIf(Bf1), VOf(Bf1));
    __hv_varread_f(&sVarf_qTEugnPu, VOf(Bf4));
    __hv_mul_f(VIf(Bf0), VIf(Bf4), VOf(Bf4));
    __hv_varread_f(&sVarf_cbaY7sUM, VOf(Bf0));
    __hv_min_f(VIf(Bf4), VIf(Bf0), VOf(Bf0));
    __hv_zero_f(VOf(Bf4));
    __hv_max_f(VIf(Bf0), VIf(Bf4), VOf(Bf4));
    __hv_sub_f(VIf(Bf1), VIf(Bf4), VOf(Bf4));
    __hv_floor_f(VIf(Bf4), VOf(Bf1));
    __hv_varread_f(&sVarf_9yZI60sJ, VOf(Bf0));
    __hv_zero_f(VOf(Bf5));
    __hv_lt_f(VIf(Bf1), VIf(Bf5), VOf(Bf5));
    __hv_and_f(VIf(Bf0), VIf(Bf5), VOf(Bf5));
    __hv_add_f(VIf(Bf1), VIf(Bf5), VOf(Bf5));
    __hv_cast_fi(VIf(Bf5), VOi(Bi0));
    __hv_var_k_i(VOi(Bi1), 1, 1, 1, 1, 1, 1, 1, 1);
    __hv_add_i(VIi(Bi0), VIi(Bi1), VOi(Bi1));
    __hv_tabread_if(&sTabread_qxvvhsp3, VIi(Bi1), VOf(Bf5));
    __hv_tabread_if(&sTabread_8MX9T4Fi, VIi(Bi0), VOf(Bf0));
    __hv_sub_f(VIf(Bf5), VIf(Bf0), VOf(Bf5));
    __hv_sub_f(VIf(Bf4), VIf(Bf1), VOf(Bf1));
    __hv_fma_f(VIf(Bf5), VIf(Bf1), VIf(Bf0), VOf(Bf0));
    __hv_varread_f(&sVarf_FTH0U94N, VOf(Bf1));
    __hv_mul_f(VIf(Bf0), VIf(Bf1), VOf(Bf1));
    __hv_varread_f(&sVarf_JVdktPVT, VOf(Bf5));
    __hv_rpole_f(&sRPole_uF7g9lcd, VIf(Bf1), VIf(Bf5), VOf(Bf5));
    __hv_fma_f(VIf(Bf5), VIf(Bf2), VIf(I1), VOf(Bf2));
    __hv_tabwrite_f(&sTabwrite_Bfein9jo, VIf(Bf2));
    __hv_line_f(&sLine_ayY20948, VOf(Bf2));
    __hv_neg_f(VIf(Bf2), VOf(Bf5));
    __hv_var_k_f(VOf(Bf1), 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f);
    __hv_add_f(VIf(Bf5), VIf(Bf1), VOf(Bf1));
    __hv_mul_f(VIf(Bf3), VIf(Bf2), VOf(Bf3));
    __hv_fma_f(VIf(I1), VIf(Bf1), VIf(Bf3), VOf(Bf3));
    __hv_add_f(VIf(Bf3), VIf(O1), VOf(O1));
    __hv_mul_f(VIf(Bf0), VIf(Bf2), VOf(Bf2));
    __hv_fma_f(VIf(I0), VIf(Bf1), VIf(Bf2), VOf(Bf2));
    __hv_add_f(VIf(Bf2), VIf(O0), VOf(O0));

    // save output vars to output buffer
    __hv_store_f(outputBuffers[0]+n, VIf(O0));
    __hv_store_f(outputBuffers[1]+n, VIf(O1));
  }

  blockStartTimestamp = nextBlock;

  return n4; // return the number of frames processed

}

int Heavy_pd_echo::processInline(float *inputBuffers, float *outputBuffers, int n4) {
  hv_assert(!(n4 & HV_N_SIMD_MASK)); // ensure that n4 is a multiple of HV_N_SIMD

  // define the heavy input buffer for 2 channel(s)
  float **const bIn = reinterpret_cast<float **>(hv_alloca(2*sizeof(float *)));
  bIn[0] = inputBuffers+(0*n4);
  bIn[1] = inputBuffers+(1*n4);

  // define the heavy output buffer for 2 channel(s)
  float **const bOut = reinterpret_cast<float **>(hv_alloca(2*sizeof(float *)));
  bOut[0] = outputBuffers+(0*n4);
  bOut[1] = outputBuffers+(1*n4);

  int n = process(bIn, bOut, n4);
  return n;
}

int Heavy_pd_echo::processInlineInterleaved(float *inputBuffers, float *outputBuffers, int n4) {
  hv_assert(n4 & ~HV_N_SIMD_MASK); // ensure that n4 is a multiple of HV_N_SIMD

  // define the heavy input buffer for 2 channel(s), uninterleave
  float *const bIn = reinterpret_cast<float *>(hv_alloca(2*n4*sizeof(float)));
  #if HV_SIMD_SSE || HV_SIMD_AVX
  for (int i = 0, j = 0; j < n4; j += 4, i += 8) {
    __m128 a = _mm_load_ps(inputBuffers+i);                // LRLR
    __m128 b = _mm_load_ps(inputBuffers+4+i);              // LRLR
    __m128 x = _mm_shuffle_ps(a, b, _MM_SHUFFLE(2,0,2,0)); // LLLL
    __m128 y = _mm_shuffle_ps(a, b, _MM_SHUFFLE(3,1,3,1)); // RRRR
    _mm_store_ps(bIn+j, x);
    _mm_store_ps(bIn+n4+j, y);
  }
  #elif HV_SIMD_NEON
  for (int i = 0, j = 0; j < n4; j += 4, i += 8) {
    float32x4x2_t a = vld2q_f32(inputBuffers+i); // load and uninterleave
    vst1q_f32(bIn+j, a.val[0]);
    vst1q_f32(bIn+n4+j, a.val[1]);
  }
  #else // HV_SIMD_NONE
  for (int j = 0; j < n4; ++j) {
    bIn[0*n4+j] = inputBuffers[0+2*j];
    bIn[1*n4+j] = inputBuffers[1+2*j];
  }
  #endif

  // define the heavy output buffer for 2 channel(s)
  float *const bOut = reinterpret_cast<float *>(hv_alloca(2*n4*sizeof(float)));

  int n = processInline(bIn, bOut, n4);

  // interleave the heavy output into the output buffer
  #if HV_SIMD_AVX
  for (int i = 0, j = 0; j < n4; j += 8, i += 16) {
    __m256 x = _mm256_load_ps(bOut+j);    // LLLLLLLL
    __m256 y = _mm256_load_ps(bOut+n4+j); // RRRRRRRR
    __m256 a = _mm256_unpacklo_ps(x, y);  // LRLRLRLR
    __m256 b = _mm256_unpackhi_ps(x, y);  // LRLRLRLR
    _mm256_store_ps(outputBuffers+i, a);
    _mm256_store_ps(outputBuffers+8+i, b);
  }
  #elif HV_SIMD_SSE
  for (int i = 0, j = 0; j < n4; j += 4, i += 8) {
    __m128 x = _mm_load_ps(bOut+j);    // LLLL
    __m128 y = _mm_load_ps(bOut+n4+j); // RRRR
    __m128 a = _mm_unpacklo_ps(x, y);  // LRLR
    __m128 b = _mm_unpackhi_ps(x, y);  // LRLR
    _mm_store_ps(outputBuffers+i, a);
    _mm_store_ps(outputBuffers+4+i, b);
  }
  #elif HV_SIMD_NEON
  // https://community.arm.com/groups/processors/blog/2012/03/13/coding-for-neon--part-5-rearranging-vectors
  for (int i = 0, j = 0; j < n4; j += 4, i += 8) {
    float32x4_t x = vld1q_f32(bOut+j);
    float32x4_t y = vld1q_f32(bOut+n4+j);
    float32x4x2_t z = {x, y};
    vst2q_f32(outputBuffers+i, z); // interleave and store
  }
  #else // HV_SIMD_NONE
  for (int i = 0; i < 2; ++i) {
    for (int j = 0; j < n4; ++j) {
      outputBuffers[i+2*j] = bOut[i*n4+j];
    }
  }
  #endif

  return n;
}
