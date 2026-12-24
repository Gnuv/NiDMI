/* THE HEAVY ADAPTER, second half (HeavyAdapter.h, first): the module's operations, around the class hvcc wrote.
 * Included by the module's .cpp after Heavy's sources, with, from the importer:
 *   HEAVY_MODULE   the class of module.json        HEAVY_CLASS   Heavy's (Heavy_<name>)
 *   HEAVY_ARENA    bytes (measured)                HEAVY_COPIES  2: a mono patch, one per side
 *   HEAVY_INS, HEAVY_OUTS, HEAVY_POOL_KB, HEAVY_QUEUE_KB
 *   HEAVY_PARAMS   the receivers' hashes, in the order of module.json; 0: a parameter the patch hears as MIDI
 *   HEAVY_MIDI     as many codes: 0 a setting, 1 the pitch bend, 2 the pressure, 3 the program, 100 + n the CC n,
 *                  10 the MIDI messages themselves (Module.h, MIDI_PARAM), 9 nothing
 *   HEAVY_NOTEIN, HEAVY_CTLIN, HEAVY_BENDIN, HEAVY_TOUCHIN, HEAVY_POLYTOUCHIN, HEAVY_PGMIN, HEAVY_MIDIIN,
 *   HEAVY_REALTIMEIN                       Heavy's MIDI receivers, 0: none
 *   HEAVY_NOTEOUT, HEAVY_CTLOUT, HEAVY_BENDOUT, HEAVY_TOUCHOUT, HEAVY_POLYTOUCHOUT, HEAVY_PGMOUT, HEAVY_MIDIOUT
 *                                          what it sends as MIDI, 0: nothing. With HEAVY_SENDS 1, or none of it is compiled
 *   HEAVY_SLIDE    1: the CC 74 is a voice's slide, 0 to 1
 *   HEAVY_BUS      the hashes of its outputs to the scripts, or 0 */
#if HEAVY_SENDS
extern "C" void nidmi_midi_out(int status, int a, int b);     // Module.h: a message out of the card
#endif
namespace {

/* Heavy's object, and what only a class derived from it may touch. */
struct HeavyCtx : HEAVY_CLASS {
  explicit HeavyCtx(double rate) : HEAVY_CLASS(rate, HEAVY_POOL_KB, HEAVY_QUEUE_KB, 0) {}
  HvMessageQueue& messages() { return mq; }
  HvLightPipe& pipe() { return inQueue; }
  void emptyPipe() { hLp_reset(&inQueue); }
  uint32_t clock() const { return blockStartTimestamp; }
  void setClock(uint32_t t) { blockStartTimestamp = t; }
  /* 2^31 off every clock: the queue's, and what waits in the pipe for the next block. */
  void rebase() {
    constexpr uint32_t D = 0x80000000u;
    if (blockStartTimestamp < D) return;
    blockStartTimestamp -= D;
    for (MessageNode* n = mq.head; n; n = n->next) {
      const uint32_t t = msg_getTimestamp(n->m);
      msg_setTimestamp(n->m, t >= D ? t - D : 0);
    }
    char* p = inQueue.readHead;
    for (;;) {
      uint32_t bytes;
      memcpy(&bytes, p, 4);
      if (bytes == 0) break;                                  // HLP_STOP
      if (bytes == 0xFFFFFFFFu) { p = inQueue.buffer; continue; }   // HLP_LOOP
      HvMessage* m = &reinterpret_cast<ReceiverMessagePair*>(p + 4)->msg;
      const uint32_t t = msg_getTimestamp(m);
      msg_setTimestamp(m, t >= D ? t - D : 0);
      p += 4 + bytes;
    }
  }
};

constexpr uint32_t HEAVY_HASH[] = {HEAVY_PARAMS 0u};
constexpr int HEAVY_NP = (int)(sizeof(HEAVY_HASH) / sizeof(HEAVY_HASH[0])) - 1;
constexpr int HEAVY_CODE[] = {HEAVY_MIDI 0};
constexpr uint32_t HEAVY_BUS_HASH[] = {HEAVY_BUS};
constexpr int HEAVY_NOTES = 4;                                // events one block can hold; past them, the last one is rewritten
/* A patch that hears the messages themselves is ONE instance: they wait here, in order, and enter the patch 16 every 128
 * samples (its input queue is sized for that) — late when there are more, not lost. Full, the last places are for the
 * note-offs. */
constexpr bool heavyHas(int code) { for (const int c : HEAVY_CODE) if (c == code) return true; return false; }
constexpr bool HEAVY_RAW = heavyHas(10);
constexpr uint32_t HEAVY_WAITING = HEAVY_RAW ? 512 : 1, HEAVY_KEPT = 128, HEAVY_AT_ONCE = 16;
constexpr int HEAVY_STARTS = 16;                              // MIDI messages its loadbangs may send

struct HeavyState {
  alignas(HeavyCtx) uint8_t object[HEAVY_COPIES][sizeof(HeavyCtx)];
  HeavyArena arena;
  uint8_t* saved;                                             // the state after create(), in the arena
  uint32_t liveEnd;                                           // where the arena's own blocks end
  float value[HEAVY_NP + 1];
  float first[HEAVY_NP + 1];                                  // what the saved state was given: only what differs is sent after a clear
  bool  dirty[HEAVY_NP + 1];
  struct { float freq, gate, gain; } note[HEAVY_NOTES];
  int   notes;
  float key;                                                  // the last one struck: what a release names, and a pressure
  float bus[Modules::BUS_MAX];
  uint32_t waiting[HEAVY_WAITING], waitingIn, waitingOut;     // MIDI messages for the patch, packed (Module.h)
#if HEAVY_SENDS
  uint32_t held[16][4];                                       // the notes it has on outside, by channel
  uint16_t pedals;                                            // the channels where it holds the pedal (CC 64)
  uint32_t starts[HEAVY_STARTS];                              // what its loadbangs sent: goes out when it plays
  int      nStarts;
  bool     making;                                            // create() runs: nothing goes out
  uint8_t  byteStatus, byteA;                                 // [midiout]: bytes, one by one
  int8_t   byteCount;                                         // its data bytes waiting
#endif
  std::atomic<int> phase;                                     // 0 plays, 1 to be wiped, 2 wiped: the audio task takes it back
  alignas(8) uint8_t memory[HEAVY_ARENA];
  HeavyCtx* ctx(int i) { return reinterpret_cast<HeavyCtx*>(object[i]); }
};

#if HEAVY_SENDS
/* OUT. What it turns on outside is remembered: its clear() turns it off. */
void heavyEmit(HeavyState* s, int status, int a, int b) {
  a = a < 0 ? 0 : a > 127 ? 127 : a;
  b = b < 0 ? 0 : b > 127 ? 127 : b;
  if (s->making) { if (s->nStarts < HEAVY_STARTS) s->starts[s->nStarts++] = (uint32_t)(status << 16 | a << 8 | b); return; }
  const int kind = status & 0xF0, ch = status & 15;
  const uint32_t bit = 1u << (a & 31);
  if (kind == 0x90 && b) s->held[ch][a >> 5] |= bit;
  else if (kind == 0x80 || kind == 0x90) s->held[ch][a >> 5] &= ~bit;
  else if (kind == 0xB0 && a == 64) s->pedals = (uint16_t)(b >= 64 ? s->pedals | (1u << ch) : s->pedals & ~(1u << ch));
  nidmi_midi_out(status, a, b);
}
void heavyRelease(HeavyState* s) {
  for (int ch = 0; ch < 16; ch++) {
    for (int w = 0; w < 4; w++)
      for (int n = 0; s->held[ch][w]; n++)
        if (s->held[ch][w] & (1u << n)) heavyEmit(s, 0x80 | ch, w * 32 + n, 0);
    if (s->pedals & (1u << ch)) heavyEmit(s, 0xB0 | ch, 64, 0);
  }
  s->byteStatus = 0;
  s->byteCount = 0;
}
/* A stream of bytes, as a MIDI cable carries it: running status, a real-time byte between two others. No SysEx. */
void heavyByte(HeavyState* s, int v) {
  if (v < 0 || v > 255) return;
  if (v >= 0xF8) { heavyEmit(s, v, 0, 0); return; }
  if (v >= 0x80) { s->byteStatus = (uint8_t)(v < 0xF0 ? v : 0); s->byteCount = 0; return; }
  if (!s->byteStatus) return;
  const int kind = s->byteStatus & 0xF0;
  if (kind == 0xC0 || kind == 0xD0) { heavyEmit(s, s->byteStatus, v, 0); return; }
  if (!s->byteCount) { s->byteA = (uint8_t)v; s->byteCount = 1; return; }
  s->byteCount = 0;
  heavyEmit(s, s->byteStatus, s->byteA, v);
}
void heavySends(HeavyState* s, uint32_t hash, const HvMessage* m) {
  const int n = (int)msg_getNumElements(m);
  int v[3] = {0, 0, 0};
  for (int i = 0; i < 3 && i < n; i++) if (msg_isFloat(m, i)) v[i] = (int)msg_getFloat(m, i);
  const int c3 = v[2] & 15, c2 = v[1] & 15;                   // the channel, 0 to 15 (past it, Pure Data's ports)
  if (hash == HEAVY_NOTEOUT) heavyEmit(s, (v[1] > 0 ? 0x90 : 0x80) | c3, v[0], v[1]);
  else if (hash == HEAVY_CTLOUT) heavyEmit(s, 0xB0 | c3, v[1], v[0]);
  else if (hash == HEAVY_POLYTOUCHOUT) heavyEmit(s, 0xA0 | c3, v[1], v[0]);
  else if (hash == HEAVY_PGMOUT) heavyEmit(s, 0xC0 | c2, v[0], 0);
  else if (hash == HEAVY_TOUCHOUT) heavyEmit(s, 0xD0 | c2, v[0], 0);
  else if (hash == HEAVY_BENDOUT) { const int b = v[0] < 0 ? 0 : v[0] > 16383 ? 16383 : v[0]; heavyEmit(s, 0xE0 | c2, b & 127, b >> 7); }
  else if (hash == HEAVY_MIDIOUT) heavyByte(s, v[0]);
}
#endif

void heavyHook(HeavyContextInterface* c, const char*, hv_uint32_t hash, const HvMessage* m) {
  HeavyState* s = static_cast<HeavyState*>(c->getUserData());
  if (!s || !hash || !msg_isFloat(m, 0)) return;
#if HEAVY_SENDS
  if (c == static_cast<HeavyContextInterface*>(s->ctx(0))) heavySends(s, hash, m);   // a mono effect is two: said once
#endif
  for (int i = 0; i < (int)(sizeof(HEAVY_BUS_HASH) / sizeof(uint32_t)) && i < Modules::BUS_MAX; i++)
    if (HEAVY_BUS_HASH[i] == hash) s->bus[i] = msg_getFloat(m, 0);
}

void heavySend(HeavyState* s, uint32_t hash, float v) {
  if (hash) for (int i = 0; i < HEAVY_COPIES; i++) s->ctx(i)->sendFloatToReceiver(hash, v);
}

/* The blocks of the arena, one by one: put the saved state back, or (save) measure and keep it. The message
 * pool and its nodes are kept up to what was ever used of them, a table that is all zeros is only wiped. */
uint32_t heavyKeep(HeavyState* s, uint8_t* block, uint32_t bytes) {
  for (int i = 0; i < HEAVY_COPIES; i++) {
    HvMessageQueue& q = s->ctx(i)->messages();
    if (block == (uint8_t*)q.mp.buffer) return (uint32_t)q.mp.bufferIndex;
    if (block == (uint8_t*)heavyNodes(&q, 0)) return (uint32_t)((uint8_t*)heavyNodes(&q, 1) - block);
    if (block == (uint8_t*)s->ctx(i)->pipe().buffer) return 4;   // empty: its first word says so
  }
  return bytes;
}
bool heavyZero(const uint8_t* p, uint32_t bytes) {
  const uint32_t* w = reinterpret_cast<const uint32_t*>(p);
  for (uint32_t i = 0; i < bytes / 4; i++) if (w[i]) return false;
  return true;
}
/* What is saved: for each block, a header (its bytes kept; isTable 1: to be wiped), then the bytes. */
bool heavySave(HeavyState* s) {
  s->liveEnd = s->arena.used;
  uint8_t* out = s->arena.base + s->arena.used;
  uint8_t* const end = s->arena.base + s->arena.size;
  s->saved = out;
  if (out + sizeof(s->object) > end) return false;
  memcpy(out, s->object, sizeof(s->object));
  out += sizeof(s->object);
  for (uint32_t at = 0; at < s->liveEnd;) {
    HeavyBlock* b = reinterpret_cast<HeavyBlock*>(s->arena.base + at);
    uint8_t* data = reinterpret_cast<uint8_t*>(b + 1);
    HeavyBlock k = {0, 0};
    if (b->isTable == 1 && heavyZero(data, b->bytes)) k.isTable = 1;
    else if (b->isTable != 2) k.bytes = (heavyKeep(s, data, b->bytes) + 7u) & ~7u;
    if (out + sizeof(k) + k.bytes > end) return false;
    memcpy(out, &k, sizeof(k));
    memcpy(out + sizeof(k), data, k.bytes);
    out += sizeof(k) + k.bytes;
    at += (uint32_t)sizeof(HeavyBlock) + b->bytes;
  }
  s->arena.used = (uint32_t)(out - s->arena.base);
  return true;
}
void heavyRestore(HeavyState* s) {
  const uint8_t* in = s->saved;
  memcpy(s->object, in, sizeof(s->object));
  in += sizeof(s->object);
  for (uint32_t at = 0; at < s->liveEnd;) {
    HeavyBlock* b = reinterpret_cast<HeavyBlock*>(s->arena.base + at);
    HeavyBlock k;
    memcpy(&k, in, sizeof(k));
    if (k.isTable) memset(b + 1, 0, b->bytes);
    else memcpy(b + 1, in + sizeof(k), k.bytes);
    in += sizeof(k) + k.bytes;
    at += (uint32_t)sizeof(HeavyBlock) + b->bytes;
  }
}

/* One block of Heavy, n <= 128. */
void heavyRun(HeavyState* s, int n, float** in, float** out) {
  static_assert(HEAVY_INS <= 2 && HEAVY_OUTS >= 1 && HEAVY_OUTS <= 2, "adc~ 1 2, dac~ 1 2");
#if HEAVY_COPIES == 2                                          // a mono effect: one per side
  s->ctx(0)->process(in, out, n);
  s->ctx(1)->process(in + 1, out + 1, n);
#elif HEAVY_INS == 1                                           // one input, two outputs: it hears both sides
  float mid[128];
  float* one[1] = {mid};
  for (int i = 0; i < n; i++) mid[i] = 0.5f * (in[0][i] + in[1][i]);
  s->ctx(0)->process(one, out, n);
#else
  s->ctx(0)->process(in, out, n);
#endif
}

/* MIDI AS PURE DATA HEARS IT: whole numbers, the lists of Heavy's [notein], [ctlin], [bendin] (0 to 16383, 8192 at
 * rest), [touchin] and [polytouchin]. The channel is 0, « 1 » in the patch: the card has chosen the voice already. */
inline float heavyWhole(float v) { return (float)(int)(v + 0.5f); }
void heavySendList(HeavyState* s, uint32_t hash, float a, float b) {
  if (hash) for (int i = 0; i < HEAVY_COPIES; i++) s->ctx(i)->sendMessageToReceiverV(hash, 0.0, "fff", (double)a, (double)b, 0.0);
}
void heavySendPair(HeavyState* s, uint32_t hash, float a, float b) {
  if (hash) for (int i = 0; i < HEAVY_COPIES; i++) s->ctx(i)->sendMessageToReceiverV(hash, 0.0, "ff", (double)a, (double)b);
}
void heavySendMidi(HeavyState* s, int code, float v) {
  if (code >= 100) heavySendList(s, HEAVY_CTLIN, heavyWhole(HEAVY_SLIDE && code == 174 ? 127.0f * v : v), (float)(code - 100));
  else if (code == 1) {
    const float b = heavyMin(16383.0f, heavyWhole(8192.0f + 8192.0f * v));
    heavySendPair(s, HEAVY_BENDIN, b, 0.0f);
  } else if (code == 2) {
    const float p = heavyWhole(127.0f * v);
    heavySendPair(s, HEAVY_TOUCHIN, p, 0.0f);
    heavySendList(s, HEAVY_POLYTOUCHIN, p, s->key);
  } else if (code == 3 && v >= 1.0f) heavySendPair(s, HEAVY_PGMIN, heavyWhole(v) - 1.0f, 0.0f);   // Heavy counts from 0
}
/* One message as it came: to the object of its kind, on its channel, and byte by byte to [midiin]. */
void heavyHear(HeavyState* s, uint32_t m) {
  const int status = (int)(m >> 16) & 255, a = (int)(m >> 8) & 127, b = (int)m & 127, kind = status & 0xF0;
  const float ch = (float)(status & 15), fa = (float)a, fb = (float)b;
  auto list = [&](uint32_t hash, float x, float y) {
    if (hash) for (int i = 0; i < HEAVY_COPIES; i++) s->ctx(i)->sendMessageToReceiverV(hash, 0.0, "fff", (double)x, (double)y, (double)ch);
  };
  if (status >= 0xF8) heavySendPair(s, HEAVY_REALTIMEIN, (float)status, 0.0f);
  else if (kind == 0x90) list(HEAVY_NOTEIN, fa, fb);
  else if (kind == 0x80) list(HEAVY_NOTEIN, fa, 0.0f);
  else if (kind == 0xA0) list(HEAVY_POLYTOUCHIN, fb, fa);
  else if (kind == 0xB0) list(HEAVY_CTLIN, fb, fa);
  else if (kind == 0xC0) heavySendPair(s, HEAVY_PGMIN, fa, ch);
  else if (kind == 0xD0) heavySendPair(s, HEAVY_TOUCHIN, fa, ch);
  else if (kind == 0xE0) heavySendPair(s, HEAVY_BENDIN, (float)(b << 7 | a), ch);
  if (!HEAVY_MIDIIN) return;
  const float port = status < 0xF0 ? ch : 0.0f;
  heavySendPair(s, HEAVY_MIDIIN, (float)status, port);
  if (status >= 0xF0) return;
  heavySendPair(s, HEAVY_MIDIIN, fa, port);
  if (kind != 0xC0 && kind != 0xD0) heavySendPair(s, HEAVY_MIDIIN, fb, port);
}
void heavySendWaiting(HeavyState* s) {
  for (uint32_t k = 0; k < HEAVY_AT_ONCE && s->waitingOut != s->waitingIn; k++) heavyHear(s, s->waiting[s->waitingOut++ % HEAVY_WAITING]);
}
void heavySendSettings(HeavyState* s) {
  for (int i = 0; i < HEAVY_NP; i++)
    if (s->dirty[i]) {
      s->dirty[i] = false;
      if (HEAVY_CODE[i]) heavySendMidi(s, HEAVY_CODE[i], s->value[i]);
      else heavySend(s, HEAVY_HASH[i], s->value[i]);
    }
}
void heavySendNotes(HeavyState* s) {
  for (int k = 0; k < s->notes; k++) {
    const auto& e = s->note[k];
    if (e.gate > 0.0f) {
      const float key = 69.0f + 12.0f * log2f((e.freq > 1.0f ? e.freq : 1.0f) / 440.0f), whole = heavyWhole(key);
      s->key = fabsf(key - whole) < 0.01f ? whole : key;      // a note of the keyboard; else what lies between two
    }
    heavySendList(s, HEAVY_NOTEIN, s->key, e.gate > 0.0f ? heavyMax(1.0f, heavyWhole(127.0f * e.gain)) : 0.0f);
  }
  s->notes = 0;
}
}  // namespace

uint32_t HEAVY_MODULE::stateBytes() { return sizeof(HeavyState); }
uint32_t HEAVY_MODULE::arenaUsed(void* h) { return static_cast<HeavyState*>(h)->arena.used; }
uint32_t HEAVY_MODULE::dropped(void* h) {
  uint32_t n = 0;
  for (int i = 0; i < HEAVY_COPIES; i++) n += heavyDropped(static_cast<HeavyState*>(h)->ctx(i)->messages().mp);
  return n;
}
uint32_t HEAVY_MODULE::messagesUsed(void* h) { return (uint32_t)static_cast<HeavyState*>(h)->ctx(0)->messages().mp.bufferIndex; }
void HEAVY_MODULE::advanceClock(void* h, uint32_t samples) {
  HeavyState* s = static_cast<HeavyState*>(h);
  for (int i = 0; i < HEAVY_COPIES; i++) {
    HeavyCtx* c = s->ctx(i);
    c->setClock(c->clock() + samples);
    for (MessageNode* n = c->messages().head; n; n = n->next) msg_setTimestamp(n->m, msg_getTimestamp(n->m) + samples);
  }
}

static_assert(sizeof(HeavyState) <= HEAVY_MODULE::BYTES, "import the patch again: its state outgrew BYTES");

void* HEAVY_MODULE::create(void* mem, int sampleRate, const Modules::Module& self) {
  if (!mem || sizeof(HeavyState) > BYTES) return nullptr;
  HeavyState* s = new (mem) HeavyState;
  s->arena = {s->memory, HEAVY_ARENA, 0, false};
  s->notes = 0;
  s->key = 60.0f;
  s->phase.store(0);
  for (float& b : s->bus) b = 0.0f;
  s->waitingIn = s->waitingOut = 0;
#if HEAVY_SENDS
  memset(s->held, 0, sizeof(s->held));
  s->pedals = 0;
  s->nStarts = 0;
  s->byteStatus = 0;
  s->byteCount = 0;
  s->making = true;
#endif
  for (int i = 0; i < HEAVY_NP; i++) {
    s->first[i] = s->value[i] = i < self.paramCount ? self.params[i].def : 0.0f;
    s->dirty[i] = !HEAVY_CODE[i];                             // MIDI: nothing is heard before a message comes
  }
  heavyFilling = &s->arena;
  for (int i = 0; i < HEAVY_COPIES; i++) {
    HeavyCtx* c = new (s->object[i]) HeavyCtx((double)sampleRate);
    c->setUserData(s);
    c->setSendHook(&heavyHook);
  }
  bool ok = !s->arena.failed;
  if (ok) {
    // Its loadbangs, its tables' sizes, its settings' defaults: one block, unheard.
    alignas(8) float quiet[128], left[128], right[128];
    memset(quiet, 0, sizeof(quiet));
    float* in[2] = {quiet, quiet};
    float* out[2] = {left, right};
    heavySendSettings(s);
    heavyRun(s, 128, in, out);
  }
  heavyFilling = nullptr;
  // A table that did not fit keeps its first size: said by arenaFailed (the importer), heard as a shorter delay.
  if (!ok) return nullptr;
  for (int i = 0; i < HEAVY_COPIES; i++) s->ctx(i)->emptyPipe();
#if HEAVY_SENDS
  s->making = false;
#endif
  s->phase.store(2);                                          // it starts at the first compute(), as after a clear
  return heavySave(s) ? s : nullptr;
}
bool HEAVY_MODULE::arenaFailed(void* h) { return static_cast<HeavyState*>(h)->arena.failed; }

void HEAVY_MODULE::compute(void* h, int frames, float** in, float** out) {
  HeavyState* s = static_cast<HeavyState*>(h);
  int phase = s->phase.load(std::memory_order_acquire);
  if (phase == 1 || frames <= 0) {                            // the background has not wiped it yet
    for (int o = 0; o < OUTS && frames > 0; o++) memset(out[o], 0, (size_t)frames * sizeof(float));
    return;
  }
  if (phase == 2) {
    for (int i = 0; i < HEAVY_NP; i++) s->dirty[i] = s->value[i] != s->first[i];
    s->phase.store(0, std::memory_order_relaxed);
#if HEAVY_SENDS
    for (int i = 0; i < s->nStarts; i++) heavyEmit(s, (int)(s->starts[i] >> 16), (int)(s->starts[i] >> 8) & 255, (int)s->starts[i] & 255);
#endif
  }
  for (int i = 0; i < HEAVY_COPIES; i++) s->ctx(i)->rebase();
  heavySendSettings(s);
  heavySendNotes(s);
  for (int at = 0; at < frames; at += 128) {
    const int n = frames - at < 128 ? frames - at : 128;
    float* i2[2] = {nullptr, nullptr};
    float* o2[2] = {out[0] + at, OUTS > 1 ? out[1] + at : nullptr};
    if (HEAVY_RAW) heavySendWaiting(s);
    if (HEAVY_INS > 0) { i2[0] = in[0] + at; i2[1] = in[1] + at; }
    heavyRun(s, n, i2, o2);
#if HEAVY_OUTS == 1 && HEAVY_COPIES == 1
    if (OUTS > 1) memcpy(o2[1], o2[0], (size_t)n * sizeof(float));   // an effect with one dac~: both sides
#endif
  }
}

void HEAVY_MODULE::clear(void* h) {
  HeavyState* s = static_cast<HeavyState*>(h);
  s->notes = 0;
  s->waitingOut = s->waitingIn;
#if HEAVY_SENDS
  heavyRelease(s);
#endif
  if (s->phase.load(std::memory_order_acquire) != 0) return;  // nothing has sounded since
  if (BACKGROUND) { s->phase.store(1, std::memory_order_release); return; }
  heavyRestore(s);
  s->phase.store(2, std::memory_order_relaxed);
}
void HEAVY_MODULE::idle(void* h) {
  HeavyState* s = static_cast<HeavyState*>(h);
  if (s->phase.load(std::memory_order_acquire) != 1) return;
  heavyRestore(s);
  s->phase.store(2, std::memory_order_release);
}
void HEAVY_MODULE::set(void* h, uint8_t i, float v) {
  HeavyState* s = static_cast<HeavyState*>(h);
  if (i >= HEAVY_NP) return;
  if (HEAVY_CODE[i] == 10) {                                  // one message, each time
    const uint32_t m = v >= 1.0f ? (uint32_t)v : 0, waits = s->waitingIn - s->waitingOut;
    const bool off = (m >> 20) == 8 || ((m >> 20) == 9 && !(m & 127));
    if ((m >> 16) >= 0x80 && waits < (off ? HEAVY_WAITING : HEAVY_WAITING - HEAVY_KEPT)) s->waiting[s->waitingIn++ % HEAVY_WAITING] = m;
    return;
  }
  if (s->value[i] == v && !s->dirty[i]) return;               // an unchanged value is no message
  s->value[i] = v;
  s->dirty[i] = true;
}
void HEAVY_MODULE::note(void* h, float freq, float gate, float gain) {
  HeavyState* s = static_cast<HeavyState*>(h);
  const int k = s->notes < HEAVY_NOTES ? s->notes++ : HEAVY_NOTES - 1;
  s->note[k] = {freq, gate, gain};
}
float HEAVY_MODULE::read(void* h, uint8_t i) { return i < Modules::BUS_MAX ? static_cast<HeavyState*>(h)->bus[i] : 0.0f; }
