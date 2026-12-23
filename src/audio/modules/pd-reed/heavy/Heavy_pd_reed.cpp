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
  numBytes += sPhasor_k_init(&sPhasor_XMaw6qZT, 0.0f, sampleRate);
  numBytes += sRPole_init(&sRPole_oKf8rx5s);
  numBytes += sRPole_init(&sRPole_Mf2h5M9G);
  numBytes += sLine_init(&sLine_CwtIzvYU);
  numBytes += cVar_init_f(&cVar_Ll3fZJZ2, 1000.0f);
  numBytes += cBinop_init(&cBinop_vToq9NTp, 0.0f); // __mul
  numBytes += sVarf_init(&sVarf_z5sbkm2u, 0.0f, 0.0f, false);
  numBytes += sVarf_init(&sVarf_Yc0saNQa, 0.0f, 0.0f, false);
  numBytes += cVar_init_f(&cVar_uCzuzee6, 1000.0f);
  numBytes += cBinop_init(&cBinop_LynCTqvF, 0.0f); // __mul
  numBytes += sVarf_init(&sVarf_kqFbYP7A, 0.0f, 0.0f, false);
  numBytes += sVarf_init(&sVarf_KUWYdFRz, 0.0f, 0.0f, false);
  numBytes += cVar_init_f(&cVar_bOMp1qnl, 250.0f);
  numBytes += cBinop_init(&cBinop_fzOSrMtn, 0.0f); // __mul
  numBytes += cBinop_init(&cBinop_ppdL7YLl, 0.0f); // __mul
  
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
      mq_addMessageByTimestamp(&mq, m, 0, &cReceive_ftc3ydUq_sendMessage);
      break;
    }
    case 0xC91054E7: { // bright
      mq_addMessageByTimestamp(&mq, m, 0, &cReceive_i5zWT54C_sendMessage);
      break;
    }
    case 0x345FC008: { // freq
      mq_addMessageByTimestamp(&mq, m, 0, &cReceive_d6n2B2cd_sendMessage);
      break;
    }
    case 0x811CC33F: { // gain
      mq_addMessageByTimestamp(&mq, m, 0, &cReceive_guciIcCQ_sendMessage);
      break;
    }
    case 0x9C9D219F: { // gate
      mq_addMessageByTimestamp(&mq, m, 0, &cReceive_Of60GEGx_sendMessage);
      break;
    }
    case 0x34A8D635: { // release
      mq_addMessageByTimestamp(&mq, m, 0, &cReceive_bVHrfqZu_sendMessage);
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
        info->name = "freq";
        info->hash = 0x345FC008;
        info->type = HvParameterType::HV_PARAM_TYPE_PARAMETER_IN;
        info->minVal = 20.0f;
        info->maxVal = 8000.0f;
        info->defaultVal = 220.0f;
        break;
      }
      case 2: {
        info->name = "gain";
        info->hash = 0x811CC33F;
        info->type = HvParameterType::HV_PARAM_TYPE_PARAMETER_IN;
        info->minVal = 0.0f;
        info->maxVal = 1.0f;
        info->defaultVal = 0.5f;
        break;
      }
      case 3: {
        info->name = "gate";
        info->hash = 0x9C9D219F;
        info->type = HvParameterType::HV_PARAM_TYPE_PARAMETER_IN;
        info->minVal = 0.0f;
        info->maxVal = 1.0f;
        info->defaultVal = 0.0f;
        break;
      }
      case 4: {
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
  return 5;
}



/*
 * Send Function Implementations
 */


void Heavy_pd_reed::cBinop_Hnp4vree_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_MAX, 40.0f, 0, m, &cBinop_S16HQxDG_sendMessage);
}

void Heavy_pd_reed::cBinop_S16HQxDG_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cVar_onMessage(_c, &Context(_c)->cVar_Ll3fZJZ2, 0, m, &cVar_Ll3fZJZ2_sendMessage);
  cVar_onMessage(_c, &Context(_c)->cVar_uCzuzee6, 0, m, &cVar_uCzuzee6_sendMessage);
}

void Heavy_pd_reed::cVar_Ll3fZJZ2_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_onMessage(_c, &Context(_c)->cBinop_vToq9NTp, HV_BINOP_MULTIPLY, 0, m, &cBinop_vToq9NTp_sendMessage);
}

void Heavy_pd_reed::cMsg_0JrwNVoz_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(1);
  msg_init(m, 1, msg_getTimestamp(n));
  msg_setSymbol(m, 0, "samplerate");
  cSystem_onMessage(_c, NULL, 0, m, &cSystem_JzlEYq3N_sendMessage);
}

void Heavy_pd_reed::cSystem_JzlEYq3N_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cMsg_u7B7WpYr_sendMessage(_c, 0, m);
}

void Heavy_pd_reed::cBinop_vToq9NTp_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_MIN, 1.0f, 0, m, &cBinop_CxtWzphT_sendMessage);
}

void Heavy_pd_reed::cBinop_2Qb253Nz_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_onMessage(_c, &Context(_c)->cBinop_vToq9NTp, HV_BINOP_MULTIPLY, 1, m, &cBinop_vToq9NTp_sendMessage);
}

void Heavy_pd_reed::cMsg_u7B7WpYr_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(2);
  msg_init(m, 2, msg_getTimestamp(n));
  msg_setFloat(m, 0, 6.28319f);
  msg_setElementToFrom(m, 1, n, 0);
  cBinop_k_onMessage(_c, NULL, HV_BINOP_DIVIDE, 0.0f, 0, m, &cBinop_2Qb253Nz_sendMessage);
}

void Heavy_pd_reed::cBinop_CxtWzphT_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_MAX, 0.0f, 0, m, &cBinop_nTRtegoz_sendMessage);
}

void Heavy_pd_reed::cBinop_nTRtegoz_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_SUBTRACT, 1.0f, 0, m, &cBinop_uF7g9lcd_sendMessage);
  sVarf_onMessage(_c, &Context(_c)->sVarf_Yc0saNQa, m);
}

void Heavy_pd_reed::cBinop_uF7g9lcd_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  sVarf_onMessage(_c, &Context(_c)->sVarf_z5sbkm2u, m);
}

void Heavy_pd_reed::cVar_uCzuzee6_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_onMessage(_c, &Context(_c)->cBinop_LynCTqvF, HV_BINOP_MULTIPLY, 0, m, &cBinop_LynCTqvF_sendMessage);
}

void Heavy_pd_reed::cMsg_lgozoFCy_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(1);
  msg_init(m, 1, msg_getTimestamp(n));
  msg_setSymbol(m, 0, "samplerate");
  cSystem_onMessage(_c, NULL, 0, m, &cSystem_Wkop0sDJ_sendMessage);
}

void Heavy_pd_reed::cSystem_Wkop0sDJ_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cMsg_a2Eu4y2L_sendMessage(_c, 0, m);
}

void Heavy_pd_reed::cBinop_LynCTqvF_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_MIN, 1.0f, 0, m, &cBinop_fDP1t5ac_sendMessage);
}

void Heavy_pd_reed::cBinop_Lh6nfcaZ_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_onMessage(_c, &Context(_c)->cBinop_LynCTqvF, HV_BINOP_MULTIPLY, 1, m, &cBinop_LynCTqvF_sendMessage);
}

void Heavy_pd_reed::cMsg_a2Eu4y2L_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(2);
  msg_init(m, 2, msg_getTimestamp(n));
  msg_setFloat(m, 0, 6.28319f);
  msg_setElementToFrom(m, 1, n, 0);
  cBinop_k_onMessage(_c, NULL, HV_BINOP_DIVIDE, 0.0f, 0, m, &cBinop_Lh6nfcaZ_sendMessage);
}

void Heavy_pd_reed::cBinop_fDP1t5ac_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_MAX, 0.0f, 0, m, &cBinop_IdH1ic7r_sendMessage);
}

void Heavy_pd_reed::cBinop_IdH1ic7r_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_SUBTRACT, 1.0f, 0, m, &cBinop_XhBfmbFO_sendMessage);
  sVarf_onMessage(_c, &Context(_c)->sVarf_KUWYdFRz, m);
}

void Heavy_pd_reed::cBinop_XhBfmbFO_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  sVarf_onMessage(_c, &Context(_c)->sVarf_kqFbYP7A, m);
}

void Heavy_pd_reed::cSwitchcase_7p2y8Z5B_onMessage(HeavyContextInterface *_c, void *o, int letIn, const HvMessage *const m, void *sendMessage) {
  int msgIndex = 0;
  switch (msg_getHash(m, msgIndex)) {
    case 0x6D60E6E: { // "symbol"
      msgIndex = 1;
      break;
    }
  }
  switch (msg_getHash(m, msgIndex)) {
    case 0x0: { // "0.0"
      cCast_onMessage(_c, HV_CAST_BANG, 0, m, &cCast_F9nhBMIA_sendMessage);
      break;
    }
    default: {
      cMsg_5wJAImT4_sendMessage(_c, 0, m);
      break;
    }
  }
}

void Heavy_pd_reed::cCast_F9nhBMIA_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cVar_onMessage(_c, &Context(_c)->cVar_bOMp1qnl, 0, m, &cVar_bOMp1qnl_sendMessage);
}

void Heavy_pd_reed::cVar_bOMp1qnl_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cMsg_wBMSJOHd_sendMessage(_c, 0, m);
}

void Heavy_pd_reed::cCast_bAUOjOX7_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  sPhasor_k_onMessage(_c, &Context(_c)->sPhasor_XMaw6qZT, 0, m);
}

void Heavy_pd_reed::cCast_zYr2lXe0_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_onMessage(_c, &Context(_c)->cBinop_fzOSrMtn, HV_BINOP_MULTIPLY, 0, m, &cBinop_fzOSrMtn_sendMessage);
}

void Heavy_pd_reed::cCast_CbkGT8kS_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_onMessage(_c, &Context(_c)->cBinop_fzOSrMtn, HV_BINOP_MULTIPLY, 1, m, &cBinop_fzOSrMtn_sendMessage);
}

void Heavy_pd_reed::cCast_gVLBeweQ_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_onMessage(_c, &Context(_c)->cBinop_fzOSrMtn, HV_BINOP_MULTIPLY, 0, m, &cBinop_fzOSrMtn_sendMessage);
}

void Heavy_pd_reed::cBinop_fzOSrMtn_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_k_onMessage(_c, NULL, HV_BINOP_MIN, 15000.0f, 0, m, &cBinop_Hnp4vree_sendMessage);
}

void Heavy_pd_reed::cBinop_ppdL7YLl_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cSwitchcase_7p2y8Z5B_onMessage(_c, NULL, 0, m, NULL);
}

void Heavy_pd_reed::cMsg_wBMSJOHd_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(2);
  msg_init(m, 2, msg_getTimestamp(n));
  msg_setFloat(m, 0, 0.0f);
  msg_setElementToFrom(m, 1, n, 0);
  sLine_onMessage(_c, &Context(_c)->sLine_CwtIzvYU, 0, m, NULL);
}

void Heavy_pd_reed::cMsg_5wJAImT4_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *const n) {
  HvMessage *m = nullptr;
  m = HV_MESSAGE_ON_STACK(2);
  msg_init(m, 2, msg_getTimestamp(n));
  msg_setElementToFrom(m, 0, n, 0);
  msg_setFloat(m, 1, 8.0f);
  sLine_onMessage(_c, &Context(_c)->sLine_CwtIzvYU, 0, m, NULL);
}

void Heavy_pd_reed::cReceive_d6n2B2cd_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cCast_onMessage(_c, HV_CAST_FLOAT, 0, m, &cCast_zYr2lXe0_sendMessage);
  cCast_onMessage(_c, HV_CAST_FLOAT, 0, m, &cCast_bAUOjOX7_sendMessage);
}

void Heavy_pd_reed::cReceive_Of60GEGx_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_onMessage(_c, &Context(_c)->cBinop_ppdL7YLl, HV_BINOP_MULTIPLY, 0, m, &cBinop_ppdL7YLl_sendMessage);
}

void Heavy_pd_reed::cReceive_guciIcCQ_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cBinop_onMessage(_c, &Context(_c)->cBinop_ppdL7YLl, HV_BINOP_MULTIPLY, 1, m, &cBinop_ppdL7YLl_sendMessage);
}

void Heavy_pd_reed::cReceive_i5zWT54C_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cCast_onMessage(_c, HV_CAST_FLOAT, 0, m, &cCast_CbkGT8kS_sendMessage);
  cCast_onMessage(_c, HV_CAST_BANG, 0, m, &cCast_gVLBeweQ_sendMessage);
}

void Heavy_pd_reed::cReceive_bVHrfqZu_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cVar_onMessage(_c, &Context(_c)->cVar_bOMp1qnl, 1, m, &cVar_bOMp1qnl_sendMessage);
}

void Heavy_pd_reed::cReceive_ftc3ydUq_sendMessage(HeavyContextInterface *_c, int letIn, const HvMessage *m) {
  cMsg_0JrwNVoz_sendMessage(_c, 0, m);
  cVar_onMessage(_c, &Context(_c)->cVar_Ll3fZJZ2, 0, m, &cVar_Ll3fZJZ2_sendMessage);
  cMsg_lgozoFCy_sendMessage(_c, 0, m);
  cVar_onMessage(_c, &Context(_c)->cVar_uCzuzee6, 0, m, &cVar_uCzuzee6_sendMessage);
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
    __hv_phasor_k_f(&sPhasor_XMaw6qZT, VOf(Bf0));
    __hv_var_k_f(VOf(Bf1), 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f);
    __hv_sub_f(VIf(Bf0), VIf(Bf1), VOf(Bf1));
    __hv_varread_f(&sVarf_Yc0saNQa, VOf(Bf0));
    __hv_mul_f(VIf(Bf1), VIf(Bf0), VOf(Bf0));
    __hv_varread_f(&sVarf_z5sbkm2u, VOf(Bf1));
    __hv_rpole_f(&sRPole_oKf8rx5s, VIf(Bf0), VIf(Bf1), VOf(Bf1));
    __hv_varread_f(&sVarf_KUWYdFRz, VOf(Bf0));
    __hv_mul_f(VIf(Bf1), VIf(Bf0), VOf(Bf0));
    __hv_varread_f(&sVarf_kqFbYP7A, VOf(Bf1));
    __hv_rpole_f(&sRPole_Mf2h5M9G, VIf(Bf0), VIf(Bf1), VOf(Bf1));
    __hv_line_f(&sLine_CwtIzvYU, VOf(Bf0));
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
