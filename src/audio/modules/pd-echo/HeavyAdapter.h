/* THE HEAVY ADAPTER: a Pure Data patch compiled by hvcc (Heavy, Wasted Audio) as a module of the card.
 *
 * Written once here (scripts/modules/heavy/), copied by import-heavy.py into each module it makes, next to
 * the code hvcc drew from the patch (heavy/). The module's .cpp defines HEAVY_CLASS, HEAVY_ARENA… and
 * includes this file: everything of Heavy is ONE translation unit, compiled with the shims below. Heavy's
 * runtime (ISC, its notice in each file) is not modified; three of its files are REPLACED here, because they
 * allocate while the patch plays or write past their buffer when it is full:
 *   HvMessagePool.c, HvMessageQueue.c   a fixed number of messages; one too many is dropped and counted;
 *   HvTable.c                           a table never grows past the memory it was built with.
 *
 * MEMORY. All of it is an arena in the memory create() receives: what Heavy's constructors take, the tables
 * (a delwrite~ sizes its own from a loadbang: one block is run inside create() for that), and a copy of the
 * state as it is then, which clear() puts back. After create(), nothing is allocated. The arena's size is
 * measured by the importer. The arena being filled is a static pointer: only create() uses it, and the card
 * builds the DSPs of one module one at a time (the writers' lock of Effects or of Instruments).
 *
 * CLEAR. Large tables (delay lines) are too long to wipe in the audio task: the background does it (idle(),
 * "background": true in module.json), and the module is silent until then. Settings and notes that arrive
 * meanwhile are kept, and sent when it plays again.
 *
 * TIME. Heavy counts samples on 32 bits and does not survive the wrap (24.8 hours at 48 kHz: what a metro
 * schedules past it never comes). compute() takes 2^31 off every clock of the patch when it passes it. */
#include <atomic>
#include <math.h>
#include <new>
#include <stdint.h>
#include <string.h>
#include "../Module.h"

#ifndef NDEBUG
#define NDEBUG 1            // hv_assert: what could overflow is bounded here, not asserted
#endif
#define HV_SIMD_NONE 1      // one sample at a time: any block length, messages on their exact sample
#define HV_BARE_METAL 1
#include "heavy/HvUtils.h"
#undef hv_size_t
#define hv_size_t unsigned long   // what HvHeavy.h declares: on the card, size_t is another type of the same width

/* ---- What Heavy asks of the C library, and a module image does not find in the firmware (Imports.cpp) ---- */
extern "C" void* heavyAlloc(size_t bytes);
static inline size_t heavyStrlen(const char* s) {
  size_t n = 0;
  while (s[n]) { n++; __asm__ volatile("" ::: "memory"); }   // or the compiler makes it a call to strlen
  return n;
}
static inline void heavyStrncpy(char* d, const char* s, size_t n) {
  size_t i = 0;
  for (; i < n && s[i]; i++) d[i] = s[i];
  for (; i < n; i++) d[i] = 0;
}
static inline float heavyErf(float x) {                       // Abramowitz & Stegun 7.1.26, |error| < 1.5e-7
  const float a = fabsf(x), t = 1.0f / (1.0f + 0.3275911f * a);
  const float p = t * (0.254829592f + t * (-0.284496736f + t * (1.421413741f + t * (-1.453152027f + t * 1.061405429f))));
  const float y = 1.0f - p * expf(-a * a);
  return x < 0.0f ? -y : y;
}
static inline float heavyMax(float a, float b) { return a > b ? a : b; }
static inline float heavyMin(float a, float b) { return a < b ? a : b; }
static inline double heavyMaxD(double a, double b) { return a > b ? a : b; }
static inline double heavyMinD(double a, double b) { return a < b ? a : b; }
static inline float heavyAsinh(float x) { const float a = fabsf(x), y = logf(a + sqrtf(a * a + 1.0f)); return x < 0.0f ? -y : y; }
static inline float heavyAcosh(float x) { return logf(x + sqrtf(x * x - 1.0f)); }
static inline float heavyAtanh(float x) { return 0.5f * logf((1.0f + x) / (1.0f - x)); }
static inline float heavyCbrt(float x) { return x == 0.0f ? 0.0f : (x < 0.0f ? -powf(-x, 1.0f / 3.0f) : powf(x, 1.0f / 3.0f)); }

#undef hv_malloc
#undef hv_realloc
#undef hv_free
#undef hv_alloca
#undef hv_strlen
#undef hv_strncpy
#undef hv_snprintf
#define hv_malloc(n) heavyAlloc(n)
#define hv_realloc(a, b) nullptr            // HvTable.c is the only one that does: replaced below
#define hv_free(p) ((void)(p))
#define hv_alloca(n) __builtin_alloca(n)
#define hv_strlen(s) heavyStrlen(s)
#define hv_strncpy(d, s, n) heavyStrncpy(d, s, n)
#define hv_snprintf(d, n, ...) 0            // only what [print] would show: no print hook is ever set
#undef hv_max_f
#undef hv_min_f
#undef hv_max_d
#undef hv_min_d
#undef hv_fma_f
#undef hv_asinh_f
#undef hv_acosh_f
#undef hv_atanh_f
#undef hv_cbrt_f
#undef hv_erf_f
#undef hv_erfc_f
#undef hv_expm1_f
#undef hv_log1p_f
#undef hv_ldexp_f
#undef hv_finite_f
#undef hv_isinf_f
#undef hv_isnan_f
#undef hv_copysign_f
#define hv_max_f(a, b) heavyMax(a, b)
#define hv_min_f(a, b) heavyMin(a, b)
#define hv_max_d(a, b) heavyMaxD(a, b)
#define hv_min_d(a, b) heavyMinD(a, b)
#define hv_fma_f(a, b, c) (((a) * (b)) + (c))
#define hv_asinh_f(a) heavyAsinh(a)
#define hv_acosh_f(a) heavyAcosh(a)
#define hv_atanh_f(a) heavyAtanh(a)
#define hv_cbrt_f(a) heavyCbrt(a)
#define hv_erf_f(a) heavyErf(a)
#define hv_erfc_f(a) (1.0f - heavyErf(a))
#define hv_expm1_f(a) (expf(a) - 1.0f)
#define hv_log1p_f(a) logf(1.0f + (a))
#define hv_ldexp_f(a, b) ((a) * exp2f((float)(b)))
#define hv_finite_f(a) __builtin_isfinite(a)
#define hv_isinf_f(a) __builtin_isinf(a)
#define hv_isnan_f(a) __builtin_isnan(a)
#define hv_copysign_f(a, b) __builtin_copysignf(a, b)

#include "heavy/HeavyContext.hpp"
#include "heavy/HvTable.h"

/* ---- The arena ---- */
namespace {
struct HeavyBlock { uint32_t bytes; uint32_t isTable; };     // before each block, 8 bytes: blocks stay aligned on 8
struct HeavyArena {
  uint8_t* base;
  uint32_t size, used;
  bool     failed;
};
HeavyArena* heavyFilling = nullptr;                           // the arena of the DSP being created, null otherwise

void* heavyTake(HeavyArena& a, size_t bytes, bool isTable) {
  const uint32_t n = (uint32_t)((bytes + 7u) & ~(size_t)7u);
  if (a.used + sizeof(HeavyBlock) + n > a.size) { a.failed = true; return nullptr; }
  HeavyBlock* b = reinterpret_cast<HeavyBlock*>(a.base + a.used);
  b->bytes = n;
  b->isTable = isTable ? 1u : 0u;
  a.used += (uint32_t)sizeof(HeavyBlock) + n;
  return b + 1;
}
inline HeavyBlock* heavyBlockOf(void* p) { return static_cast<HeavyBlock*>(p) - 1; }
}  // namespace

extern "C" void* heavyAlloc(size_t bytes) { return heavyFilling ? heavyTake(*heavyFilling, bytes, false) : nullptr; }

/* ---- HvMessagePool.c, replaced: chunks of 32, 64, 128 or 256 bytes, the free ones chained through their first
 * word. `lists[i].head` is Heavy's; the `pool` fields of its lists, unused here, hold what follows. ---- */
namespace {
constexpr int HEAVY_SIZES = 4;
inline uint32_t heavyDropped(const HvMessagePool& mp) { return (uint32_t)(uintptr_t)mp.lists[3].pool; }
inline void heavyDrop(HvMessagePool* mp) { mp->lists[3].pool = reinterpret_cast<MessageListNode*>((uintptr_t)mp->lists[3].pool + 1u); }
inline int heavySizeOf(hv_size_t bytes) {
  int i = 0;
  while (i < HEAVY_SIZES && ((hv_size_t)32 << i) < bytes) i++;
  return i;
}
}  // namespace

extern "C" hv_size_t mp_init(HvMessagePool* mp, hv_size_t numKB) {
  static_assert(MP_NUM_MESSAGE_LISTS == HEAVY_SIZES, "Heavy's message pool changed");
#ifdef HEAVY_POOL_BYTES                                       // the bench's: a pool too small
  mp->bufferSize = HEAVY_POOL_BYTES;
  (void)numKB;
#else
  mp->bufferSize = numKB * 1024;
#endif
  mp->buffer = (char*)hv_malloc(mp->bufferSize);
  if (!mp->buffer) mp->bufferSize = 0;
  mp->bufferIndex = 0;
  for (int i = 0; i < HEAVY_SIZES; i++) { mp->lists[i].head = nullptr; mp->lists[i].pool = nullptr; }
  return mp->bufferSize;
}
extern "C" void mp_free(HvMessagePool*) {}
extern "C" HvMessage* mp_addMessage(HvMessagePool* mp, const HvMessage* m) {
  const int i = heavySizeOf(msg_getSize(m));
  if (i >= HEAVY_SIZES) return nullptr;
  const hv_size_t chunk = (hv_size_t)32 << i;
  char* buf = reinterpret_cast<char*>(mp->lists[i].head);
  if (buf) {
    memcpy(&mp->lists[i].head, buf, sizeof(void*));
  } else {
    if (mp->bufferIndex + chunk > mp->bufferSize) return nullptr;
    buf = mp->buffer + mp->bufferIndex;
    mp->bufferIndex += chunk;
  }
  msg_copyToBuffer(m, buf, chunk);
  return (HvMessage*)buf;
}
extern "C" void mp_freeMessage(HvMessagePool* mp, HvMessage* m) {
  const int i = heavySizeOf(msg_getSize(m));
  memcpy((void*)m, &mp->lists[i].head, sizeof(void*));
  mp->lists[i].head = reinterpret_cast<MessageListNode*>(m);
}

/* ---- HvMessageQueue.c, replaced: the nodes are an array of the arena, one for the smallest chunk each. In
 * lists[0..2].pool: the array, its first node never used, its end. ---- */
namespace {
inline MessageNode*& heavyNodes(HvMessageQueue* q, int k) { return reinterpret_cast<MessageNode*&>(q->mp.lists[k].pool); }
MessageNode* heavyNode(HvMessageQueue* q) {
  if (q->pool) { MessageNode* n = q->pool; q->pool = n->next; return n; }
  MessageNode*& fresh = heavyNodes(q, 1);
  return fresh < heavyNodes(q, 2) ? fresh++ : nullptr;
}
void heavyRelease(HvMessageQueue* q, MessageNode* n) {
  mp_freeMessage(&q->mp, n->m);
  if (n->prev) n->prev->next = n->next; else q->head = n->next;
  if (n->next) n->next->prev = n->prev; else q->tail = n->prev;
  n->m = nullptr;
  n->sendMessage = nullptr;
  n->prev = nullptr;
  n->next = q->pool;
  q->pool = n;
}
/* After `at` (null: first). A full queue drops the message, and counts it. */
HvMessage* heavyInsert(HvMessageQueue* q, MessageNode* at, const HvMessage* m, int let,
                       void (*sendMessage)(HeavyContextInterface*, int, const HvMessage*)) {
  MessageNode* n = heavyNode(q);
  HvMessage* copy = n ? mp_addMessage(&q->mp, m) : nullptr;
  if (!copy) {
    if (n) { n->next = q->pool; q->pool = n; }
    heavyDrop(&q->mp);
    return nullptr;
  }
  n->m = copy;
  n->let = let;
  n->sendMessage = sendMessage;
  n->prev = at;
  n->next = at ? at->next : q->head;
  if (n->next) n->next->prev = n; else q->tail = n;
  if (at) at->next = n; else q->head = n;
  return copy;
}
}  // namespace

extern "C" hv_size_t mq_initWithPoolSize(HvMessageQueue* q, hv_size_t poolSizeKB) {
  q->head = q->tail = q->pool = nullptr;
  const hv_size_t bytes = mp_init(&q->mp, poolSizeKB);
  const hv_size_t count = bytes / 32;
  MessageNode* nodes = (MessageNode*)hv_malloc(count * sizeof(MessageNode));
  heavyNodes(q, 0) = heavyNodes(q, 1) = nodes;
  heavyNodes(q, 2) = nodes ? nodes + count : nullptr;
  return bytes;
}
extern "C" void mq_free(HvMessageQueue*) {}
extern "C" int mq_size(HvMessageQueue* q) {
  int n = 0;
  for (MessageNode* x = q->head; x; x = x->next) n++;
  return n;
}
extern "C" HvMessage* mq_addMessage(HvMessageQueue* q, const HvMessage* m, int let,
                                    void (*sendMessage)(HeavyContextInterface*, int, const HvMessage*)) {
  return heavyInsert(q, q->tail, m, let, sendMessage);
}
/* In the order of the timestamps; at the same one, in the order of arrival (as Heavy's). */
extern "C" HvMessage* mq_addMessageByTimestamp(HvMessageQueue* q, const HvMessage* m, int let,
                                               void (*sendMessage)(HeavyContextInterface*, int, const HvMessage*)) {
  MessageNode* at = q->tail;
  while (at && msg_getTimestamp(at->m) > msg_getTimestamp(m)) at = at->prev;
  return heavyInsert(q, at, m, let, sendMessage);
}
extern "C" void mq_pop(HvMessageQueue* q) { if (q->head) heavyRelease(q, q->head); }
extern "C" bool mq_removeMessage(HvMessageQueue* q, HvMessage* m, void (*sendMessage)(HeavyContextInterface*, int, const HvMessage*)) {
  for (MessageNode* n = q->head; n; n = n->next)
    if (n->m == m) {
      if (sendMessage && n->sendMessage != sendMessage) return false;
      heavyRelease(q, n);
      return true;
    }
  return false;
}
extern "C" void mq_clear(HvMessageQueue* q) { while (q->head) heavyRelease(q, q->head); }
extern "C" void mq_clearAfter(HvMessageQueue* q, const hv_uint32_t timestamp) {
  while (q->tail && timestamp <= msg_getTimestamp(q->tail->m)) heavyRelease(q, q->tail);
}

/* ---- HvTable.c, replaced: in the arena, and never larger than what create() gave it. ---- */
namespace {
float* heavyTable(uint32_t floats) {
  float* b = heavyFilling ? static_cast<float*>(heavyTake(*heavyFilling, floats * sizeof(float), true)) : nullptr;
  if (b) memset(b, 0, heavyBlockOf(b)->bytes);                 // its padding too: heavySave reads the whole block
  return b;
}
}  // namespace
extern "C" hv_size_t hTable_init(HvTable* o, int length) {
  const uint32_t n = length > 0 ? (uint32_t)length : 1u;
  o->buffer = heavyTable(n + HV_N_SIMD);
  o->length = o->size = o->buffer ? n : 0;
  o->allocated = o->size + HV_N_SIMD;
  o->head = 0;
  return o->allocated * sizeof(float);
}
extern "C" hv_size_t hTable_initWithData(HvTable* o, int length, const float* data) {
  const hv_size_t n = hTable_init(o, length);
  if (o->buffer && length > 0) memcpy(o->buffer, data, (size_t)length * sizeof(float));
  return n;
}
extern "C" hv_size_t hTable_initWithFinalData(HvTable* o, int length, float* data) { return hTable_initWithData(o, length, data); }
extern "C" void hTable_free(HvTable*) {}
extern "C" int hTable_resize(HvTable* o, hv_uint32_t newLength) {
  const uint32_t n = newLength ? newLength : 1u, old = o->size;
  if (n == old || !o->buffer) return 0;
  const uint32_t room = heavyBlockOf(o->buffer)->bytes / sizeof(float);
  if (n + HV_N_SIMD > room) {
    float* b = heavyTable(n + HV_N_SIMD);                     // inside create() only; null after it
    if (!b) return 0;                                         // it keeps its size
    memcpy(b, o->buffer, old * sizeof(float));
    heavyBlockOf(o->buffer)->isTable = 2;                     // left behind: neither copied nor wiped
    o->buffer = b;
  } else if (n > old) {
    memset(o->buffer + old, 0, (n + HV_N_SIMD - old) * sizeof(float));
  }
  o->length = o->size = n;
  o->allocated = n + HV_N_SIMD;
  if (o->head >= n) o->head = 0;
  return (int)((n - old) * sizeof(float));
}
extern "C" void hTable_onMessage(HeavyContextInterface* _c, HvTable* o, int, const HvMessage* m,
                                 void (*sendMessage)(HeavyContextInterface*, int, const HvMessage*)) {
  if (msg_compareSymbol(m, 0, "resize") && msg_isFloat(m, 1) && msg_getFloat(m, 1) >= 0.0f) {
    hTable_resize(o, (hv_uint32_t)hv_ceil_f(msg_getFloat(m, 1)));
    HvMessage* n = HV_MESSAGE_ON_STACK(1);
    msg_initWithFloat(n, msg_getTimestamp(m), (float)hTable_getSize(o));
    sendMessage(_c, 0, n);
  } else if (msg_compareSymbol(m, 0, "mirror") && o->buffer) {
    memcpy(o->buffer + o->size, o->buffer, HV_N_SIMD * sizeof(float));
  }
}
