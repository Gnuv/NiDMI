// SfzStore — see SfzStore.h. The store (PSRAM, deduplicated samples) and the
// engine glue (deposit / serve / adopt); the DSP itself is sfz16.c.
//
// WHO TOUCHES WHAT (the one-task-per-part rule of the project):
//   - the POOL (_sons, _instrs, _octets, _nbPris) belongs to the sd-card task:
//     servir() is its only writer. Other tasks read single words of it for
//     the status, never a structure they would follow for long;
//   - the WISH of each engine (_voeux, _erreur) is written by whoever deposits
//     (any task) and by the sd-card task when it concludes, always under _mux (a
//     spinlock held for a few instructions, never around I/O);
//   - the HANDOFF to the audio task is _proposition[engine] (-1 none, -2 silence,
//     else an _instrs index), written under _mux and taken with an atomic exchange;
//   - the ENGINES (_engs, two since §212, four since §234) belong to the audio task.
#include "SfzStore.h"
#include "sfz16.h"
#include <strings.h>                    // strcasecmp
#include "SampleStore.h"
#include "ProcessCosts.h"
#include "BlockLoads.h"
#include "AudioEngine.h"                  // SAMPLE_RATE: the board's (44.1 kHz on the AMYboard)
#include "../config/SdCard.h"
#include "../server/ServerCore.h"       // nidmi_ws_pousser: the board ANNOUNCES what it loads
#include "../server/WebDebugConsole.h"
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace SfzStore {

// ── the pool ────────────────────────────────────────────────────────────────
constexpr int    SONS_PAS   = 64;          // distinct sample files, all instruments: the table grows by this many
constexpr int    TEXTE_MAX  = 512 * 1024;  // a .sfz text bigger than this is refused
constexpr size_t CHUNK      = 16384;       // SD reads yield between chunks
constexpr uint32_t RETRAIT_MARGIN_MS = 150; // drain margin before PSRAM is freed

// "/sfz/" + the .sfz's folder + "/" + the kernel's longest sample path (160): never cut.

struct SonSfz   { char chemin[5 + CHEMIN_MAX + 1 + 160 + 1]; int16_t* pcm; uint32_t octets;
                  uint32_t trames; uint8_t canaux; float freq; bool pris;
                  bool folded;               // a stereo file kept in mono
                  uint8_t codec;             // sfz16_codec
                  float   scale;             // kept frames per frame of the file (_ratio)
                  bool    half;              // at half its rate (SFZ16_HALF)
                  bool    fileRate; };       // looped where it is played: left faster than the board
struct InstrSfz { char chemin[CHEMIN_MAX]; sfz16_instrument* inst; bool pris;
                  uint32_t libererApres;     // 0: kept; else the free deadline (millis)
                  uint32_t octets;           // its samples' PCM (shared ones counted in each kit) and its regions
                  bool     asked;            // folded because its .sfz says width=0
                  Form     form; };          // what the memory made of it

static SonSfz*  _sons = nullptr;            // in PSRAM; only the sd-card task touches it: it may move as it grows
static int      _sonsMax = 0;
static InstrSfz _instrs[SIMULTANES];
static volatile uint32_t _octets = 0;
static volatile int      _nbPris = 0;       // instruments held (retiring included)
static volatile uint32_t _dernierMs = 0;    // the last load, from the wish taken to the instrument ready

// ── the wishes, and the handoff to the audio task — one per engine (§212) ────
static portMUX_TYPE     _mux = portMUX_INITIALIZER_UNLOCKED;
struct Voeu {
  char     veut[CHEMIN_MAX];                 // what the cue asked ("" = silence)
  uint32_t ticket;                           // bumps on every deposit
  uint32_t servi;                            // the last ticket the task concluded
  bool     ok;                               // ... and it succeeded
  int8_t   fit;                              // asked by hand: the furthest Form accepted; -1: as the composition says
};
static_assert(MOTEURS == 4, "the engines' initializers below are written out for four");
static Voeu             _voeux[MOTEURS] = {};
static char             _erreur[160] = "";   // the last refusal
static char* volatile   _employes = nullptr; // the playing cue's kits (sfz=, sfzpre=), malloc'd, taken by the task
static volatile int32_t _proposition[MOTEURS] = {-1, -1, -1, -1};   // -1 none, -2 silence, else an _instrs index
static char* volatile   _plan = nullptr;     // the kits of every cue and what they accept (planKits), malloc'd
static char*            _planMemo = nullptr; // ... the sd-card task's own copy
static char*            _csvMemo = nullptr;  // the last employed list (sd-card task's own copy)

// ── the engines, the audio task's alone ─────────────────────────────────────
static sfz16_engine     _eng0;               // ~3 ko, voices inside: INTERNAL RAM
static sfz16_engine* volatile _engs[MOTEURS] = {&_eng0};   // the others in PSRAM, the first time a cue asks
static volatile bool    _notesArmees[MOTEURS] = {};        // a cue routes notes to it
static volatile int8_t  _actif[MOTEURS] = {-1, -1, -1, -1};        // _instrs index the engine plays
static uint32_t         _gen = 0;
static volatile uint32_t _notesRecues = 0;   // diagnostic: how far the notes travel (§208)
static volatile uint32_t _blocsRendus = 0;    // the audio loop's heartbeat (§208)
static volatile uint32_t _evenementsVus = 0; // events popped from the queue (§208)
static volatile uint32_t _blocId[MOTEURS] = {};           // the app's block that asked for the kit (0: none)
static volatile float    _gain[MOTEURS] = {1.0f, 1.0f, 1.0f, 1.0f};   // the target gain, any task writes it
static float             _gainLisse[MOTEURS] = {1.0f, 1.0f, 1.0f, 1.0f};   // the audio task's smoothed copy
static volatile uint8_t  _ccEntrant[MOTEURS][128];   // the Control Change tables, written by the MIDI side (§212: per engine)
static volatile uint32_t _ccRecus = 0;       // diagnostic: CC that reached the table

// ── what a note and a block COST, measured on the audio task itself (§208) ───
// noteOn and rendreBloc both run there, one after the other, at the head of every block. A burst of notes pays
// sfz16_note_on in series, then its new voices read their samples cold: both are timed in CPU cycles, and the
// blocks are sorted by how many notes started in the last three of them. The block's budget is FRAMES x 5000
// cycles (240 MHz / 48 kHz); the firmware counts a block late only past 20 ms, after the notes were applied.
struct CostClass { uint32_t n, kcyc, max, tranche[5]; };  // blocks; sum of the kernel's cycles / 1024; its worst; by 1/2, 1, 2, 4 budgets
struct CostSlow   { uint32_t total, kernel, notes; uint8_t fresh, recent, voices; };
static CostClass _costClass[4];                  // notes started in the last 3 blocks: 0, 1-4, 5-15, 16 or more
static uint32_t   _costOnN = 0, _costOnKcyc = 0, _costOnMax = 0;   // sfz16_note_on calls: count, sum / 1024, worst
static uint32_t   _costBurstMax = 0, _costBurstNotes = 0;               // the worst note-on total paid in front of ONE block, and its notes
static uint32_t   _costBlockOn = 0;             // cycles spent in note-ons since the last render
static uint8_t    _costBlockNotes = 0;          // notes since the last render
static uint8_t    _costRecents[2] = {0, 0};    // notes of the two blocks before
static uint32_t   _costKernel = 0;              // the kernel's cycles in the block just rendered
static uint32_t   _costNotesCyc = 0;            // ... and the note-on cycles paid in front of it
static uint8_t    _costFresh = 0, _costRecent = 0;
static uint32_t   _costTotalN = 0, _costTotalMax = 0, _costTotalOver = 0;  // whole renders: count, worst, past one budget
static CostSlow   _costSlow[8];               // the last blocks that took more than a budget, whole render
static uint32_t   _costNSlow = 0;

// ── helpers (sd-card task) ──────────────────────────────────────────────────

enum Manque { RIEN = 0, PLACE, BUDGET };    // why a load failed, when MORE ROOM could cure it

/* HOW ONE SOUND IS KEPT when its kit is at `level` (§496): no further than the .sfz lets it (nidmi_form), in
 * mono if every region wants it, at the file's rate if it loops. */
struct Kept { bool mono, half, fileRate; uint8_t codec; };
static Kept _keptAt(const sfz16_instrument* inst, int sample, int level) {
  const sfz16_form f = sfz16_form_of(inst, sample, level);
  return { f != SFZ16_AS_ASKED || sfz16_wants_mono(inst, sample) != 0, f == SFZ16_HALF,
           sfz16_looped(inst, sample) != 0, (uint8_t)sfz16_form_codec(f) };
}

/* A sound FASTER THAN THE BOARD is brought to its rate as it is loaded, once (§496): 48 kHz files on the
 * AMYboard's 44.1. It takes less memory, and at its own pitch the voice reads it frame by frame, exactly.
 * False: kept as the file is. */
static bool _ratio(uint32_t freq, const Kept& k, uint32_t& up, uint32_t& down) {
  const uint32_t board = AudioEngine::SAMPLE_RATE;
  up = down = 1;
  const bool faster = !k.fileRate && sfz16_resample_ratio(freq, board, &up, &down);
  if (!k.half) return faster;
  if (!faster || !sfz16_resample_ratio(freq * 2, board, &up, &down)) { up = 1; down = 2; }
  return true;
}
static uint32_t _bytesKept(uint32_t trames, uint16_t canaux, uint32_t freq, const Kept& k) {
  uint32_t up, down;
  if (_ratio(freq, k, up, down)) trames = sfz16_resampled(trames, up, down);
  return sfz16_bytes((sfz16_codec)k.codec, trames, k.mono ? 1 : canaux);
}

/* The sample as this kit wants it: a stereo file kept folded is not the one of a kit that plays it in stereo,
 * nor a reduced one that of a kit that fits without. */
static int _sonDe(const char* chemin, const Kept& k) {
  if (!_sons) return -1;
  for (int i = 0; i < _sonsMax; i++)
    if (_sons[i].pris && _sons[i].codec == k.codec && !(k.mono ? _sons[i].canaux == 2 : _sons[i].folded)
        && _sons[i].half == k.half && (k.fileRate ? _sons[i].scale == 1.0f : !_sons[i].fileRate)
        && !strcmp(_sons[i].chemin, chemin)) return i;
  return -1;
}

/* The resampler of the load in progress: its table kept from a sound to the next of the same rates (computing
 * it takes tenths of a second), given back when the kit is in. PSRAM, the sd-card task alone. */
static struct { sfz16_resampler* rs; float* table; uint32_t up, down; } _resampling = {};
static void _endResampling() {
  heap_caps_free(_resampling.rs); heap_caps_free(_resampling.table);
  _resampling = {};
}
static bool _beginResampling(uint32_t up, uint32_t down) {
  if (_resampling.up != up || _resampling.down != down) {
    _endResampling();
    _resampling.rs = (sfz16_resampler*)heap_caps_malloc(2 * sizeof(sfz16_resampler), MALLOC_CAP_SPIRAM);
    _resampling.table = (float*)heap_caps_malloc(sfz16_resample_table(up, down), MALLOC_CAP_SPIRAM);
    if (!_resampling.rs || !_resampling.table) { _endResampling(); return false; }
    sfz16_resample_begin(&_resampling.rs[0], _resampling.table, up, down);
    _resampling.up = up; _resampling.down = down;
  }
  sfz16_resampler& r = _resampling.rs[0];
  r.in = r.out = 0;
  memset(r.past, 0, sizeof r.past);
  _resampling.rs[1] = r;
  return true;
}

static int _instrDe(const char* chemin) {
  for (int j = 0; j < SIMULTANES; j++)
    if (_instrs[j].pris && !strcmp(_instrs[j].chemin, chemin))
      return j;                                  // even one retiring: it is re-adopted
  return -1;
}

static void _compterPris() {
  int n = 0;
  for (int j = 0; j < SIMULTANES; j++) if (_instrs[j].pris) n++;
  _nbPris = n;
}

/* A sample no kept instrument refers to anymore: its PSRAM goes back. Called
 * after a failed load (the half-built instrument owns nothing yet) and after
 * an instrument is freed. */
static void _nettoyerSonsOrphelins() {
  if (!_sons) return;
  for (int i = 0; i < _sonsMax; i++) {
    if (!_sons[i].pris) continue;
    bool employe = false;
    for (int j = 0; j < SIMULTANES && !employe; j++)
      if (_instrs[j].pris) {
        const sfz16_instrument* in = _instrs[j].inst;
        for (int s = 0; s < in->sample_count; s++)
          if (in->samples[s].data == _sons[i].pcm) { employe = true; break; }
      }
    if (employe) continue;
    heap_caps_free(_sons[i].pcm);
    _octets = _octets - _sons[i].octets;
    _sons[i].pris = false;
    _sons[i].pcm = nullptr;
  }
}

static size_t _psramLibre() { return heap_caps_get_free_size(MALLOC_CAP_SPIRAM); }
static size_t _room() {
  const size_t left = _octets < budget() ? budget() - _octets : 0, free = _psramLibre();
  return left < free ? left : free;
}
static String _weightsText(const uint32_t w[FORMS]) {
  return String("{\"stereo\":") + String((unsigned)w[AS_ASKED]) + ",\"mono\":" + String((unsigned)w[MONO])
       + ",\"ulaw\":" + String((unsigned)w[ULAW]) + ",\"ima\":" + String((unsigned)w[IMA]) + "}";
}
static String _megabytes(size_t n) {
  String s(n / 1048576.0f, 1); s.replace('.', ',');
  return s + " Mo";
}

/* WHAT A KIT WEIGHS in each form, from the headers of its samples, before any of them is read: what is missing
 * from the pool — `whole`: all of it, held or not. False: a header refused it (`raison`). */
static bool _weigh(const sfz16_instrument* inst, const String& dossier, bool whole, size_t w[FORMS], String& raison) {
  memset(w, 0, FORMS * sizeof(size_t));
  for (int i = 0; i < inst->sample_count; i++) {
    const String chemin = dossier + "/" + inst->samples[i].path;
    Kept kept[FORMS];
    bool held[FORMS], all = true;
    for (int f = 0; f < FORMS; f++) {
      kept[f] = _keptAt(inst, i, f);
      held[f] = !whole && _sonDe(chemin.c_str(), kept[f]) >= 0;
      all = all && held[f];
    }
    if (all) continue;
    File f = SdCard::open(chemin.c_str());
    if (!f) { raison = "sample introuvable sur la SD : " + chemin; return false; }
    uint16_t canaux; uint32_t freq, octets;
    const bool ok = SampleStore::wavHeader(f, canaux, freq, octets, raison);
    f.close();
    if (!ok) return false;
    for (int k = 0; k < FORMS; k++)
      if (!held[k]) w[k] += _bytesKept(octets / (2 * canaux), canaux, freq, kept[k]);
  }
  return true;
}

/* Loads one WAV into the pool (or finds it there), as `k` says: folded, resampled, packed as it is read
 * (packed: always mono). The pool keeps
 * the metadata a second instrument reusing the file needs. False with `raison`
 * (SampleStore::wavHeader words it for bad WAVs). */
static bool _chargerSon(const char* chemin, const Kept& want, String& raison, Manque& manque, SonSfz** sortie) {
  const int existant = _sonDe(chemin, want);
  const uint8_t codec = want.codec;
  if (existant >= 0) { *sortie = &_sons[existant]; return true; }

  File f = SdCard::open(chemin);
  if (!f) { raison = "sample introuvable sur la SD : " + String(chemin); return false; }
  uint16_t canaux; uint32_t freq, octetsData;
  if (!SampleStore::wavHeader(f, canaux, freq, octetsData, raison)) { f.close(); return false; }
  const uint32_t trames = octetsData / (2 * canaux);
  if (!freq) freq = 48000;
  uint32_t up, down;
  const bool resampled = _ratio(freq, want, up, down);
  const bool fold = want.mono && canaux == 2, remade = fold || resampled || codec != SFZ16_PCM;
  const uint8_t voies = fold ? 1 : (uint8_t)canaux;
  octetsData = trames * 2 * canaux;
  const uint32_t kept = _bytesKept(trames, canaux, freq, want);
  int k = -1;
  for (int i = 0; i < _sonsMax; i++) if (!_sons[i].pris) { k = i; break; }
  if (k < 0) {
    SonSfz* plus = (SonSfz*)heap_caps_realloc(_sons, (_sonsMax + SONS_PAS) * sizeof(SonSfz), MALLOC_CAP_SPIRAM);
    if (!plus) { raison = "PSRAM insuffisante"; manque = BUDGET; f.close(); return false; }
    memset(plus + _sonsMax, 0, SONS_PAS * sizeof(SonSfz));
    k = _sonsMax;
    _sons = plus;
    _sonsMax += SONS_PAS;
  }
  int16_t carry[SFZ16_IMA_FRAMES];                // what is left of an IMA block, for the next chunk
  uint32_t carried = 0;
  uint8_t* pcm = (uint8_t*)heap_caps_malloc(kept, MALLOC_CAP_SPIRAM);
  int16_t* chunk = (pcm && remade) ? (int16_t*)heap_caps_malloc(CHUNK + sizeof carry, MALLOC_CAP_SPIRAM) : nullptr;
  if (!pcm || (remade && !chunk) || (resampled && !_beginResampling(up, down))) {
    heap_caps_free(pcm); heap_caps_free(chunk);
    raison = "PSRAM insuffisante"; manque = BUDGET; f.close(); return false;
  }
  size_t lus = 0, ecrits = 0;
  sfz16_ima_state ima = {};
  while (lus < octetsData) {                      // chunked, like SampleStore::_lire
    const size_t pas = (octetsData - lus < CHUNK) ? octetsData - lus : CHUNK;
    const size_t n = f.read(remade ? (uint8_t*)chunk : pcm + lus, pas);
    if (!n || (remade && n != pas)) break;        // a short read is the end: it is refused below
    if (remade) {
      const bool last = lus + n >= octetsData;
      uint32_t t = n / (2 * canaux);
      if (fold) sfz16_fold(chunk, chunk, t);
      if (resampled) {
        uint32_t w = 0;
        for (uint8_t c = 0; c < voies; c++)
          w = sfz16_resample(&_resampling.rs[c], _resampling.table, chunk + c, chunk + c, t, voies, last);
        t = w;
      }
      if (codec == SFZ16_IMA) {                   // whole blocks but at the end
        if (carried) { memmove(chunk + carried, chunk, t * 2); memcpy(chunk, carry, carried * 2); t += carried; }
        carried = last ? 0 : t % SFZ16_IMA_FRAMES;
        t -= carried;
        memcpy(carry, chunk + t, carried * 2);
        ecrits += sfz16_pack_ima(pcm + ecrits, chunk, t, &ima);
      }
      else if (codec == SFZ16_ULAW) { sfz16_pack_ulaw(pcm + ecrits, chunk, t); ecrits += t; }
      else { memcpy(pcm + ecrits, chunk, t * 2 * voies); ecrits += t * 2 * voies; }
    }
    lus += n;
    vTaskDelay(1);                                // the reading task must not starve IDLE
  }
  f.close();
  heap_caps_free(chunk);
  if (lus != octetsData) {
    heap_caps_free(pcm);
    raison = "lecture incomplete : " + String(chemin);
    return false;
  }
  strlcpy(_sons[k].chemin, chemin, sizeof(_sons[k].chemin));
  _sons[k].pcm = (int16_t*)pcm; _sons[k].octets = kept;
  _sons[k].trames = resampled ? sfz16_resampled(trames, up, down) : trames;
  _sons[k].canaux = voies;
  _sons[k].scale = resampled ? (float)up / (float)down : 1.0f;
  _sons[k].half = want.half;
  uint32_t u, d;
  _sons[k].fileRate = want.fileRate && sfz16_resample_ratio(freq, AudioEngine::SAMPLE_RATE, &u, &d);
  _sons[k].folded = fold;
  _sons[k].codec = codec;
  _sons[k].freq = resampled ? (float)((double)freq * up / down) : (float)freq;
  _sons[k].pris = true;
  _octets = _octets + kept;
  *sortie = &_sons[k];
  return true;
}

/* The text of `chemin` (relative to /sfz), parsed: regions and the sample table (paths relative to the
 * .sfz's folder `dossier`, already resolved by the kernel with default_path), no sample read. The caller
 * frees it; null with `raison`. */
static sfz16_instrument* _parser(const char* chemin, String& dossier, String& raison, Manque& manque) {
  const String fichier = String(DOSSIER) + "/" + chemin;
  dossier = fichier.substring(0, fichier.lastIndexOf('/'));
  File f = SdCard::open(fichier.c_str());
  if (!f) { raison = "introuvable sur la SD : " + fichier; return nullptr; }
  const size_t taille = f.size();
  if (taille == 0 || taille > TEXTE_MAX) {
    raison = "fichier .sfz de " + String(taille) + " o : vide ou trop gros ("
             + String(TEXTE_MAX / 1024) + " Ko au plus)";
    f.close(); return nullptr;
  }
  char* texte = (char*)heap_caps_malloc(taille + 1, MALLOC_CAP_SPIRAM);
  if (!texte) { raison = "PSRAM insuffisante"; manque = BUDGET; f.close(); return nullptr; }
  size_t lus = 0;
  while (lus < taille) {
    const size_t n = f.read((uint8_t*)texte + lus, taille - lus);
    if (!n) break;
    lus += n;
  }
  f.close();
  texte[lus < taille ? lus : taille] = 0;

  int regions, samples;
  sfz16_count(texte, strlen(texte), &regions, &samples);
  void* place = heap_caps_calloc(1, SFZ16_SIZE(regions, samples), MALLOC_CAP_SPIRAM);
  if (!place) { heap_caps_free(texte); raison = "PSRAM insuffisante"; manque = BUDGET; return nullptr; }
  sfz16_instrument* inst = sfz16_place(place, regions, samples, AudioEngine::SAMPLE_RATE);

  sfz16_report rep; char err[160] = "";
  if (sfz16_parse(inst, texte, strlen(texte), &rep, err, sizeof(err)) != 0) {
    heap_caps_free(inst); heap_caps_free(texte);
    raison = err[0] ? String(err) : String("parse impossible");
    return nullptr;
  }
  heap_caps_free(texte);
  if (rep.unknown_opcodes)
    NIDMI_WEB_LOG("[sfz] %s : %d opcode(s) inconnu(s) — le premier : %s",
                  chemin, rep.unknown_opcodes, rep.first_unknown);
  return inst;
}

/* The last kit refused for room, in figures: the app asks how far to reduce it. */
static struct { char path[CHEMIN_MAX]; uint32_t w[FORMS], room; } _refusal = {};
static void _noteRefusal(const char* chemin, const size_t w[FORMS], size_t room) {
  portENTER_CRITICAL(&_mux);
  strlcpy(_refusal.path, chemin, sizeof _refusal.path);
  for (int f = 0; f < FORMS; f++) _refusal.w[f] = w[f];
  _refusal.room = room;
  portEXIT_CRITICAL(&_mux);
}

/* Loads `chemin` (relative to /sfz) as an instrument slot: each sample is read into the pool; link refuses
 * a missing one BY NAME. `form`: what is made of its samples; `next`, when the kit does not fit: the first
 * lighter form that would (FORMS: none). */
static int _charger(const char* chemin, Form form, int& next, String& raison, Manque& manque) {
  next = FORMS;
  int j = -1;
  for (int i = 0; i < SIMULTANES; i++)
    if (!_instrs[i].pris) { j = i; break; }
  if (j < 0) {
    raison = "trop d'instruments SFZ charges (" + String(SIMULTANES) + " au plus)";
    manque = PLACE;
    return -1;
  }
  String dossier;
  sfz16_instrument* inst = _parser(chemin, dossier, raison, manque);
  if (!inst) return -1;

  /* Weighed before it is read: a kit that does not fit is refused at once, with its weight, and not after
   * seconds of SD and the PSRAM of the others. */
  size_t w[FORMS];
  if (!_weigh(inst, dossier, false, w, raison)) { heap_caps_free(inst); return -1; }
  if (w[form] > _room()) {
    for (int f = FORMS - 1; f > form; f--) if (w[f] <= _room()) next = f;
    raison = "pas assez de mémoire : ce kit demande " + _megabytes(w[form])
           + (form == AS_ASKED ? "" : form == MONO ? " même en mono" : " même en mono compressé");
    if (form == AS_ASKED && w[MONO] < w[form]) raison += ", " + _megabytes(w[MONO]) + " en mono";
    if (form < ULAW) raison += ", " + _megabytes(w[ULAW]) + " en mono 8 bits";
    if (form < IMA)  raison += ", " + _megabytes(w[IMA]) + " en mono 4 bits";
    raison += " ; il en reste " + _megabytes(_room());
    manque = BUDGET;
    _noteRefusal(chemin, w, _room());
    heap_caps_free(inst);
    return -1;
  }

  char err[160] = "";
  bool stereoFolded = false;
  for (int i = 0; i < inst->sample_count; i++) {
    SonSfz* son = nullptr;
    const String cheminSon = dossier + "/" + inst->samples[i].path;
    if (!_chargerSon(cheminSon.c_str(), _keptAt(inst, i, form), raison, manque, &son)) {
      _endResampling();
      for (int f = FORMS - 1; f > form; f--)      // the PSRAM in pieces: lighter, it may still fit
        if (w[f] < w[form]) next = f;
      if (manque != RIEN) _noteRefusal(chemin, w, _room());
      heap_caps_free(inst);
      _nettoyerSonsOrphelins();                   // a failed load owns nothing
      return -1;                                  // the refusal names the file
    }
    stereoFolded = stereoFolded || son->folded;
    inst->samples[i].data = son->pcm;
    inst->samples[i].codec = son->codec;
    inst->samples[i].frames = son->trames;
    inst->samples[i].channels = son->canaux;
    inst->samples[i].sample_rate = son->freq;
    inst->samples[i].scale = son->scale;
  }
  _endResampling();
  if (sfz16_link(inst, err, sizeof(err)) != 0) {
    heap_caps_free(inst);
    _nettoyerSonsOrphelins();
    raison = err;
    return -1;
  }

  uint32_t octets = SFZ16_SIZE(inst->region_cap, inst->sample_cap);
  for (int i = 0; i < inst->sample_count; i++)
    octets += sfz16_bytes((sfz16_codec)inst->samples[i].codec, inst->samples[i].frames, inst->samples[i].channels);
  strlcpy(_instrs[j].chemin, chemin, sizeof(_instrs[j].chemin));
  _instrs[j].inst = inst;
  _instrs[j].octets = octets;
  _instrs[j].form = form;
  _instrs[j].asked = form == AS_ASKED && stereoFolded;
  _instrs[j].libererApres = 0;
  _instrs[j].pris = true;
  _compterPris();
  NIDMI_WEB_LOG("[sfz] %s charge%s : %d regions, %d samples, %u Ko de PCM en PSRAM (pile libre mini %u o)",
                chemin, form == IMA ? " en mono 4 bits, il ne tient pas autrement" : form == ULAW ? " en mono 8 bits, il ne tient pas autrement"
                : form == MONO && stereoFolded ? " en MONO, en stéréo il ne tient pas" : _instrs[j].asked ? " en mono" : "",
                inst->region_count, inst->sample_count, (unsigned)(_octets / 1024),
                (unsigned)uxTaskGetStackHighWaterMark(nullptr));
  return j;
}

// ── housekeeping: which instruments does the cue that plays name? (§218) ─────

static bool _nomme(const char* csv, const char* chemin) {
  const size_t n = strlen(chemin);
  for (const char* p = csv; *p;) {
    const char* fin = strchr(p, ',');
    const size_t len = fin ? (size_t)(fin - p) : strlen(p);
    if (len == n && !strncmp(p, chemin, n)) return true;
    if (!fin) break;
    p = fin + 1;
  }
  return false;
}

/* The deadline is never 0 (0 means "kept"). Time is compared as a signed
 * difference: millis() wraps every 49 days. */
static uint32_t _echeance() { return (millis() + RETRAIT_MARGIN_MS) | 1; }
static bool     _echu(uint32_t t) { return (int32_t)(millis() - t) > 0; }

/* Marks the instruments the cue that plays does not name (and that are neither playing — the
 * leaving cue's, in its Release —, nor asked for, nor about to be adopted): they are freed
 * RETRAIT_MARGIN_MS later. */
/* An instrument an engine plays, or is about to adopt (§212: either engine). */
static bool _tenu(int j) {
  for (uint8_t m = 0; m < MOTEURS; m++) if (_actif[m] == j || _proposition[m] == j) return true;
  return false;
}

static void _marquer(const char* csv) {
  char voeux[MOTEURS][CHEMIN_MAX];
  portENTER_CRITICAL(&_mux);
  for (uint8_t m = 0; m < MOTEURS; m++) strlcpy(voeux[m], _voeux[m].veut, CHEMIN_MAX);
  portEXIT_CRITICAL(&_mux);
  for (int j = 0; j < SIMULTANES; j++) {
    if (!_instrs[j].pris || _instrs[j].libererApres) continue;
    if (_nomme(csv, _instrs[j].chemin)) continue;
    bool voulu = false;
    for (uint8_t m = 0; m < MOTEURS; m++) voulu = voulu || !strcmp(voeux[m], _instrs[j].chemin);
    if (voulu || _tenu(j)) continue;
    _instrs[j].libererApres = _echeance();
  }
}

/* Frees the retiring instruments whose drain margin has passed. True if any. */
static bool _liberer() {
  bool libere = false;
  for (int j = 0; j < SIMULTANES; j++) {
    if (!_instrs[j].pris || !_instrs[j].libererApres || !_echu(_instrs[j].libererApres)) continue;
    if (_tenu(j)) { _instrs[j].libererApres = 0; continue; }
    NIDMI_WEB_LOG("[sfz] decharge %s", _instrs[j].chemin);
    heap_caps_free(_instrs[j].inst);
    _instrs[j].inst = nullptr;
    _instrs[j].pris = false;
    libere = true;
  }
  if (libere) { _compterPris(); _nettoyerSonsOrphelins(); }
  return libere;
}

static bool _ilEnReste() {
  for (int j = 0; j < SIMULTANES; j++) if (_instrs[j].pris && _instrs[j].libererApres) return true;
  return false;
}

/* Waits (a few ms: the margin is 150) for the retiring instruments to be
 * freeable, then frees them. True if any room came back. */
static bool _attendreLesRetraits() {
  bool libere = false;
  for (int tour = 0; tour < 40; tour++) {
    if (_liberer()) libere = true;
    if (!_ilEnReste()) break;
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  return libere;
}

static bool _placeAVenir();

/* ── LIGHTER, WHEN THE COMPOSITION ACCEPTS IT (§493, §495) ────────────────────
 * Never by itself: `sfzfit=<form>:<path>,…` on the cue line, or the app's hand (Voeu::fit), says how FAR one may
 * go — mono, then 8 bits, then 4. The card then takes the lightest loss that fits, decided by what it IS — its
 * budget() — and by the cues: the kits one of them names together. Never by the memory free at that moment:
 * the same composition on the same model of card always sounds the same. */
/* The plan: line 1 what is accepted (<form>:<path>), then a line per cue, its kits. Each a comma list. */
int8_t formNamed(const char* name, size_t n) {
  static const char* const names[FORMS] = { "", "mono", "ulaw", "ima" };
  for (int f = 0; f < FORMS; f++) if (strlen(names[f]) == n && !strncmp(names[f], name, n)) return f;
  return -1;
}
static Form _accepts(const char* chemin, int8_t fit) {
  if (fit >= 0) return (Form)(fit < FORMS ? fit : FORMS - 1);
  int furthest = AS_ASKED;
  const size_t n = strlen(chemin);
  for (const char* p = _planMemo; p && *p && *p != '\n';) {
    const size_t len = strcspn(p, ",\n");
    const char* colon = (const char*)memchr(p, ':', len);
    if (colon && len - (colon + 1 - p) == n && !strncmp(colon + 1, chemin, n)) {
      const int f = formNamed(p, colon - p);       // two cues may say it: the furthest
      if (f > furthest) furthest = f;
    }
    p += len; if (*p == ',') p++;
  }
  return (Form)furthest;
}

/* What a whole kit weighs in each form. Read once (its text and its WAV headers), kept until a file of
 * the SD changes or the card goes. Zeros: it could not be read — its own load will say why. */
struct KitWeight { char path[CHEMIN_MAX]; uint32_t w[FORMS]; };
constexpr int WEIGHTS = 32;
static KitWeight* _weights = nullptr;
static uint8_t    _nextWeight = 0;
static void _forgetWeights() {
  if (!_weights) return;
  portENTER_CRITICAL(&_mux);
  for (int i = 0; i < WEIGHTS; i++) _weights[i].path[0] = 0;
  portEXIT_CRITICAL(&_mux);
}
static bool _weightOf(const char* chemin, uint32_t w[FORMS]) {
  memset(w, 0, FORMS * sizeof(uint32_t));
  if (!_weights) _weights = (KitWeight*)heap_caps_calloc(WEIGHTS, sizeof(KitWeight), MALLOC_CAP_SPIRAM);
  if (!_weights) return false;
  for (int i = 0; i < WEIGHTS; i++) if (!strcmp(_weights[i].path, chemin)) { memcpy(w, _weights[i].w, sizeof _weights[i].w); return true; }
  String dossier, raison; Manque manque = RIEN;
  sfz16_instrument* inst = _parser(chemin, dossier, raison, manque);
  if (!inst) return false;
  size_t all[FORMS];
  const bool ok = _weigh(inst, dossier, true, all, raison);
  heap_caps_free(inst);
  if (!ok) return false;
  for (int f = 0; f < FORMS; f++) w[f] = all[f];
  KitWeight& k = _weights[_nextWeight++ % WEIGHTS];
  portENTER_CRITICAL(&_mux);                     // the web reads them (weightsJson)
  strlcpy(k.path, chemin, sizeof k.path); memcpy(k.w, w, sizeof k.w);
  portEXIT_CRITICAL(&_mux);
  return true;
}

/* THE FORM OF A KIT, `accepted` being how far it may go: on each cue that names it, every kit goes down together,
 * one form at a time, each no further than it accepts, until they fit the budget; the lightest of its cues —
 * a kit held from one to the next is not read twice. */
static Form _formFor(const char* chemin, Form accepted) {
  if (accepted == AS_ASKED) return AS_ASKED;
  uint32_t w[FORMS];
  if (!_weightOf(chemin, w)) return AS_ASKED;
  int form = AS_ASKED;
  while (form < accepted && w[form] > budget()) form++;
  for (const char* line = _planMemo ? strchr(_planMemo, '\n') : nullptr; line && form < accepted; line = strchr(line, '\n')) {
    line++;
    const size_t len = strcspn(line, "\n");
    char* cue = (char*)heap_caps_malloc(len + 1, MALLOC_CAP_SPIRAM);
    if (!cue) break;
    memcpy(cue, line, len); cue[len] = 0;
    if (_nomme(cue, chemin)) {
      size_t sum[FORMS] = {};                    // the cue's kits, each at most at this form
      char* save = nullptr;
      for (char* p = strtok_r(cue, ",", &save); p; p = strtok_r(nullptr, ",", &save)) {
        const bool self = !strcmp(p, chemin);
        const Form far = self ? accepted : _accepts(p, -1);
        uint32_t other[FORMS];
        if (!self) _weightOf(p, other);
        for (int f = 0; f < FORMS; f++) sum[f] += (self ? w : other)[f < far ? f : far];
      }
      while (form < accepted && sum[form] > budget()) form++;
    }
    heap_caps_free(cue);
  }
  return (Form)form;
}

/* A kit in memory in another form than it should have now: a cue or its acceptance changed, or it was loaded
 * lighter than planned for want of room and the room is back. */
static bool _outdated(int j, int8_t fit) {
  const char* chemin = _instrs[j].chemin;
  const Form want = _formFor(chemin, _accepts(chemin, fit)), is = _instrs[j].form;
  if (want == is) return false;
  if (want > is) return true;
  uint32_t w[FORMS];
  return _weightOf(chemin, w) && w[want] + 256 * 1024 <= _room() + _instrs[j].octets;
}

/* The instrument for `voeu`: already held (even retiring — it is kept again; read anew in its right form if
 * no engine plays it), or loaded now. When the load failed for lack of room and some instrument is
 * on its way out, wait for it and try once more. A lighter form accepted (`fit`: the wish's own word) is
 * taken when the cues need it, or when the memory left says so after all — sounding with a loss rather
 * than silent, and it is said. */
static int _obtenir(const char* voeu, int8_t fit, String& raison, Manque& manque) {
  const int deja = _instrDe(voeu);
  if (deja >= 0) {
    if (_tenu(deja) || !_outdated(deja, fit)) { _instrs[deja].libererApres = 0; return deja; }
    _instrs[deja].chemin[0] = 0;                 // never found again by name; freed below
    _instrs[deja].libererApres = _echeance();
    _attendreLesRetraits();
  }
  int next;
  const Form accepted = _accepts(voeu, fit), form = _formFor(voeu, accepted);
  int j = _charger(voeu, form, next, raison, manque);
  if (j < 0 && manque != RIEN && _attendreLesRetraits()) {
    raison = ""; manque = RIEN;
    j = _charger(voeu, form, next, raison, manque);
  }
  while (j < 0 && next <= accepted && !_placeAVenir()) {
    const String refused = raison;
    const Form lighter = (Form)next;
    raison = ""; manque = RIEN;
    j = _charger(voeu, lighter, next, raison, manque);
    if (j >= 0) NIDMI_WEB_LOG("[sfz] %s : %s — joué en %s", voeu, refused.c_str(),
                              lighter == MONO ? "mono" : lighter == ULAW ? "mono 8 bits" : "mono 4 bits");
  }
  return j;
}

// ── the wish (any task) ─────────────────────────────────────────────────────

static void _poserErreur(const String& s) {
  portENTER_CRITICAL(&_mux);
  strlcpy(_erreur, s.c_str(), sizeof _erreur);
  portEXIT_CRITICAL(&_mux);
}

static void _annoncer(const char* etat, const char* chemin) {
  char trame[CHEMIN_MAX + 24];
  snprintf(trame, sizeof trame, "NIDMI_SFZ:%s:%s", etat, chemin);
  nidmi_ws_pousser(trame);
}

/* Engines 1 to 3 in PSRAM, the first time a cue asks for each (§212, §234): ~3 ko each that the
 * internal RAM does not carry for kits it may never play. Inited here, published last. */
static bool _assurerMoteur(uint8_t m, String& raison) {
  if (m >= MOTEURS) { raison = "moteur SFZ inconnu"; return false; }
  if (_engs[m]) return true;
  sfz16_engine* e = (sfz16_engine*)heap_caps_calloc(1, sizeof(sfz16_engine), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!e) { raison = String("moteur SFZ ") + m + " : " + sizeof(sfz16_engine) + " o de PSRAM indisponibles"; return false; }
  sfz16_engine_init(e, float(AudioEngine::SAMPLE_RATE));
  __sync_synchronize();
  _engs[m] = e;
  return true;
}

bool proposer(uint8_t m, const char* chemin, String& raison, int8_t fit) {
  if (!chemin) chemin = "";
  if (m >= MOTEURS) { raison = "moteur SFZ inconnu"; return false; }
  if (!chemin[0]) {                              // silence: nothing to read, no task needed
    portENTER_CRITICAL(&_mux);
    Voeu& v = _voeux[m];
    v.veut[0] = 0; v.ticket++; v.servi = v.ticket; v.ok = true; _erreur[0] = 0;
    _proposition[m] = -2;
    portEXIT_CRITICAL(&_mux);
    return true;
  }
  if (!_assurerMoteur(m, raison)) { _poserErreur(raison); return false; }
  if (strlen(chemin) >= (size_t)CHEMIN_MAX) {
    raison = "chemin SFZ trop long (" + String(CHEMIN_MAX - 1) + " caracteres au plus)";
    _poserErreur(raison);
    return false;
  }
  if (strstr(chemin, "..")) {
    raison = "chemin SFZ non permis (\"..\") : il se lit sous " + String(DOSSIER);
    _poserErreur(raison);
    return false;
  }
  bool dejaSert = false;
  portENTER_CRITICAL(&_mux);
  /* The same instrument asked again after it was served (consecutive cues of
   * one kit): nothing to deposit, and the engine is left alone. A refused one
   * IS asked again — the card may have come back. */
  Voeu& v = _voeux[m];
  dejaSert = (v.servi == v.ticket && v.ok && !strcmp(v.veut, chemin) && (fit < 0 || fit == v.fit));
  if (!dejaSert) { v.fit = fit; strlcpy(v.veut, chemin, sizeof v.veut); v.ticket++; }
  portEXIT_CRITICAL(&_mux);
  if (!dejaSert) SdCard::requestSfz();
  return true;
}

void planKits(const String& plan) {
  char* copie = (char*)heap_caps_malloc(plan.length() + 1, MALLOC_CAP_SPIRAM);
  if (!copie) return;
  memcpy(copie, plan.c_str(), plan.length() + 1);
  char* ancienne = __atomic_exchange_n(&_plan, copie, __ATOMIC_ACQ_REL);
  if (ancienne) heap_caps_free(ancienne);
  SdCard::requestSfz();
}

void entretenir(const String& employesCsv) {
  char* copie = (char*)heap_caps_malloc(employesCsv.length() + 1, MALLOC_CAP_SPIRAM);
  if (!copie) return;                            // missed: the next cue does it again
  memcpy(copie, employesCsv.c_str(), employesCsv.length() + 1);
  char* ancienne = __atomic_exchange_n(&_employes, copie, __ATOMIC_ACQ_REL);
  if (ancienne) heap_caps_free(ancienne);        // a newer list replaces one not taken yet
  SdCard::requestSfz();
}

// ── the sd-card task ────────────────────────────────────────────────────────

/* Takes a wish if one is waiting — the first engine that has one, but those of `sauf` (a bit per
 * engine: already tried in this round, and left waiting). */
static bool _prendreVoeu(uint8_t& m, char* sortie, uint32_t& ticket, int8_t& fit, uint8_t sauf) {
  bool attend = false;
  portENTER_CRITICAL(&_mux);
  for (uint8_t k = 0; k < MOTEURS && !attend; k++) {
    const Voeu& v = _voeux[k];
    if (v.servi == v.ticket || (sauf & (1u << k))) continue;
    attend = true; m = k;
    strlcpy(sortie, v.veut, CHEMIN_MAX); ticket = v.ticket; fit = v.fit;
  }
  portEXIT_CRITICAL(&_mux);
  return attend;
}

/* Concludes ticket `ticket`: an instrument (j >= 0) goes to the audio task, or
 * a refusal is kept. Only if the wish did not change meanwhile — a newer one
 * is served next. `definitif` false: the wish stays pending (no card yet). */
static bool _conclure(uint8_t m, uint32_t ticket, int j, const String& raison, bool definitif) {
  bool courant;
  portENTER_CRITICAL(&_mux);
  Voeu& v = _voeux[m];
  courant = (ticket == v.ticket);
  if (courant) {
    if (j >= 0) { _proposition[m] = j; _erreur[0] = 0; v.servi = ticket; v.ok = true; }
    else {
      strlcpy(_erreur, raison.c_str(), sizeof _erreur);
      if (definitif) { v.servi = ticket; v.ok = false; }
    }
  }
  portEXIT_CRITICAL(&_mux);
  return courant;
}

/* Room may come back: a kit in memory the playing cue does not name — the leaving cue's, in its
 * Release, or one its engine has not let go yet (§218). */
static bool _placeAVenir() {
  for (int j = 0; j < SIMULTANES; j++)
    if (_instrs[j].pris && !(_csvMemo && _nomme(_csvMemo, _instrs[j].chemin))) return true;
  return false;
}

/* THE KITS OF THE PLAYING CUE THAT ARE NOT IN MEMORY (§218): the sfzpre= ones (a kit block muted on
 * that cue), given to no engine — and the one it plays, when its list is said before its wish (the
 * cue says it first: CueStore). Loaded here, after the wishes and after what left freed its room.
 * No room while a leaving kit is still in memory: it waits, like a wish (said "attente", tried at
 * the next ask); any other refusal is said like the others (status `erreur`, NIDMI_SFZ:refus).
 * One refused for room is not read again until there is more room than then (§490): every ask of any
 * kit read it anew — 4 s of SD, and the PSRAM it took meanwhile refused the sounds of the kit edited. */
static char   _unweighed[CHEMIN_MAX] = "";   // the kit that could not be weighed, until it is said
static char   _sansPlace[CHEMIN_MAX] = "";
static size_t _librePourLui = 0;
static void _noterSansPlace(const char* chemin, Manque manque, size_t libre) {
  if (manque == RIEN) return;
  strlcpy(_sansPlace, chemin, sizeof _sansPlace); _librePourLui = libre;
}
static bool _toujoursSansPlace(const char* chemin) {
  return !strcmp(chemin, _sansPlace) && _psramLibre() < _librePourLui + 64 * 1024;
}
static void _prechargerEmployes() {
  if (!_csvMemo || !_csvMemo[0] || !SdCard::mounted()) return;
  const char* p = _csvMemo;
  while (*p) {
    const char* fin = strchr(p, ',');
    const size_t n = fin ? (size_t)(fin - p) : strlen(p);
    char chemin[CHEMIN_MAX];
    if (n > 0 && n < sizeof chemin) {
      memcpy(chemin, p, n); chemin[n] = 0;
      if (_instrDe(chemin) < 0 && !strstr(chemin, "..") && !_toujoursSansPlace(chemin)) {
        _annoncer("charge", chemin);
        String raison; Manque manque = RIEN;
        const uint32_t t0 = millis();
        const size_t libre = _psramLibre();
        if (_obtenir(chemin, -1, raison, manque) >= 0) {
          _dernierMs = millis() - t0;
          NIDMI_WEB_LOG("[sfz] %s pret en %lu ms (kit de la cue)", chemin, (unsigned long)_dernierMs);
          _annoncer("pret", chemin);
        } else if (manque != RIEN && _placeAVenir()) {
          NIDMI_WEB_LOG("[sfz] %s en attente de place : %s", chemin, raison.c_str());
          _annoncer("attente", chemin);
        } else {
          NIDMI_WEB_LOG("[sfz] %s refuse : %s", chemin, raison.c_str());
          _noterSansPlace(chemin, manque, libre);
          _poserErreur(raison);
          _annoncer("refus", chemin);
        }
      }
    }
    if (!fin) break;
    p = fin + 1;
  }
}

/* A kit lighter than it accepts now: read again, even while it plays. */
static bool _unaccepted(const char* chemin, int8_t fit) {
  const int j = _instrDe(chemin);
  if (j < 0 || _instrs[j].form <= _accepts(chemin, fit)) return false;
  char kit[CHEMIN_MAX + 8];
  snprintf(kit, sizeof kit, "%s/%s", DOSSIER, chemin);
  refresh(kit);
  return true;
}

/* THE KIT THE APP WANTS WEIGHED (weightsJson): one at a time, the last asked. Any task posts it. */
static char _toWeigh[CHEMIN_MAX] = "";
static void _weighAsked() {
  char chemin[CHEMIN_MAX];
  portENTER_CRITICAL(&_mux);
  strlcpy(chemin, _toWeigh, sizeof chemin);
  portEXIT_CRITICAL(&_mux);
  uint32_t w[FORMS];
  const bool read = chemin[0] && _weightOf(chemin, w);
  portENTER_CRITICAL(&_mux);
  if (!strcmp(chemin, _toWeigh)) {
    _toWeigh[0] = 0;
    strlcpy(_unweighed, read ? "" : chemin, sizeof _unweighed);
  }
  portEXIT_CRITICAL(&_mux);
}
String weightsJson(const char* chemin) {
  uint32_t w[FORMS]; bool known = false, bad;
  portENTER_CRITICAL(&_mux);
  for (int i = 0; _weights && i < WEIGHTS && !known; i++)
    if (!strcmp(_weights[i].path, chemin)) { memcpy(w, _weights[i].w, sizeof w); known = true; }
  bad = !known && chemin[0] && !strcmp(_unweighed, chemin);
  if (bad) _unweighed[0] = 0;                    // said once: asked again, it is read again
  if (!known && !bad) strlcpy(_toWeigh, chemin, sizeof _toWeigh);
  portEXIT_CRITICAL(&_mux);
  if (!known && !bad) { SdCard::requestSfz(); return String(); }
  return String("{\"path\":\"") + echapper(chemin) + "\",\"budget\":" + String((unsigned)budget())
       + (known ? ",\"weights\":" + _weightsText(w) : String(",\"weights\":null")) + "}";
}

void servir() {
  _weighAsked();
  if (!SdCard::mounted()) _forgetWeights();      // another card may come back
  char* plan = __atomic_exchange_n(&_plan, (char*)nullptr, __ATOMIC_ACQ_REL);
  if (plan) {
    heap_caps_free(_planMemo);
    _planMemo = plan;
    _sansPlace[0] = 0;                           // what was refused may be accepted now
    if (SdCard::mounted())
      for (int j = 0; j < SIMULTANES; j++) if (_instrs[j].pris && _instrs[j].chemin[0]) {
        char chemin[CHEMIN_MAX];
        strlcpy(chemin, _instrs[j].chemin, sizeof chemin);
        if (_unaccepted(chemin, -1) || _tenu(j) || !_outdated(j, -1)) continue;
        _instrs[j].chemin[0] = 0;                // held in advance in another form than the cues want now: read
        _instrs[j].libererApres = _echeance();   // again below (_prechargerEmployes)
      }
  }
  char* emp = __atomic_exchange_n(&_employes, (char*)nullptr, __ATOMIC_ACQ_REL);
  if (emp) {
    if (_csvMemo) heap_caps_free(_csvMemo);
    _csvMemo = emp;                              // kept: the wish below retires with it too
    _marquer(_csvMemo);
  }

  /* Two rounds at most: a wish refused for ROOM waits (§218) — the leaving cue's kit still sounds,
   * or its engine has not let it go yet. When the housekeeping below frees room, the waiting wishes
   * are tried once more; otherwise the next ask (a slot drained, a cue) tries them. */
  for (int tour = 0; tour < 2; tour++) {
    char voeu[CHEMIN_MAX]; uint32_t ticket; int8_t fit = -1; uint8_t m = 0, enAttente = 0;
    while (_prendreVoeu(m, voeu, ticket, fit, enAttente)) {
      if (!SdCard::mounted()) {                  // wait for the card: SdCard calls us again when it is back
        _conclure(m, ticket, -1, "carte SD absente ou perdue : le chargement reprendra a son retour", false);
        break;
      }
      if (fit >= 0 && _unaccepted(voeu, fit)) continue;   // its wish is deposited again: the next turn takes it
      const bool froid = _instrDe(voeu) < 0;     // read now; else already in memory (held, preloaded)
      if (froid) _annoncer("charge", voeu);
      String raison; Manque manque = RIEN;
      const uint32_t t0 = millis();
      const size_t libre = _psramLibre();
      const int j = _obtenir(voeu, fit, raison, manque);
      if (j >= 0 && froid) _dernierMs = millis() - t0;   // a kit found in memory says nothing of a load
      /* NO ROOM while a kit that is leaving is still in memory: the wish waits, said "attente" (not
       * a refusal: no alert in the app). Too big beside the playing cue's own kits, or any other
       * cause: refused, final. */
      const bool attendre = (j < 0 && manque != RIEN && _placeAVenir());
      if (attendre) { enAttente |= (uint8_t)(1u << m); raison = "en attente de place : " + raison; }
      const bool courant = _conclure(m, ticket, j, raison, !attendre);
      if (j >= 0) {
        NIDMI_WEB_LOG("[sfz] %s pret en %lu ms%s", voeu, (unsigned long)(millis() - t0),
                      courant ? "" : " (remplace entre-temps : garde en reserve)");
        if (courant) _annoncer("pret", voeu);
      } else if (attendre) {
        NIDMI_WEB_LOG("[sfz] %s %s", voeu, raison.c_str());
        if (courant) _annoncer("attente", voeu);
      } else {
        NIDMI_WEB_LOG("[sfz] %s refuse : %s", voeu, raison.c_str());
        if (courant) _annoncer("refus", voeu);
        _noterSansPlace(voeu, manque, libre);
      }
    }
    /* The housekeeping skips the PLAYING instrument, and the audio task adopts a
     * proposition (a new kit, or silence) within a block (2.5 ms): once it did,
     * the kit it replaced is retirable. Wait for the adoption, then sort again
     * with the playing cue's kits — otherwise it would stay until the next cue. */
    auto propose = [] { for (uint8_t k = 0; k < MOTEURS; k++) if (_proposition[k] != -1) return true; return false; };
    for (int t = 0; t < 20 && propose(); t++) vTaskDelay(pdMS_TO_TICKS(5));
    vTaskDelay(pdMS_TO_TICKS(5));                // the audio task sets _actif right after taking it
    if (_csvMemo) _marquer(_csvMemo);
    const bool libere = _attendreLesRetraits();  // frees what the housekeeping marked (a few ms)
    if (!enAttente || !libere) break;
  }
  _prechargerEmployes();                         // the kits a cue holds without playing them (§218)
}

/* A path as FAT compares it: "./" dropped, "x/../" folded, letters case-free (the kernel's sample
 * paths keep what the .sfz wrote — `default_path=../samples/`). */
static void _normaliser(const char* in, char* out, size_t cap) {
  size_t n = 0;
  for (const char* p = in; *p && n + 1 < cap;) {
    if (p[0] == '.' && p[1] == '/' && (p == in || p[-1] == '/')) { p += 2; continue; }
    if (p[0] == '.' && p[1] == '.' && p[2] == '/' && n > 1 && out[n - 1] == '/') {
      size_t k = n - 1;                            // back over "seg/"
      while (k > 0 && out[k - 1] != '/') k--;
      n = k; p += 3; continue;
    }
    out[n++] = (char)tolower((unsigned char)*p++);
  }
  out[n] = 0;
}

int refresh(const char* fichier) {
  _forgetWeights();
  if (!fichier || !_sons) return 0;
  char cible[sizeof(SonSfz::chemin)], vu[sizeof(SonSfz::chemin)];
  _normaliser(fichier, cible, sizeof cible);
  /* The samples it is: forgotten by name (a new load reads the file again); their PCM goes when
   * no kit holds it. */
  bool sonChange = false;
  for (int i = 0; i < _sonsMax; i++) {
    if (!_sons[i].pris || !_sons[i].chemin[0]) continue;
    _normaliser(_sons[i].chemin, vu, sizeof vu);
    if (!strcmp(vu, cible)) { _sons[i].chemin[0] = 0; sonChange = true; }
  }
  char rafraichis[SIMULTANES][CHEMIN_MAX];
  int n = 0;
  for (int j = 0; j < SIMULTANES; j++) {
    if (!_instrs[j].pris || !_instrs[j].chemin[0]) continue;
    snprintf(vu, sizeof vu, "%s/%s", DOSSIER, _instrs[j].chemin);
    char kit[sizeof vu];
    _normaliser(vu, kit, sizeof kit);
    bool lit = !strcmp(kit, cible);
    for (int k = 0; k < _instrs[j].inst->sample_count && !lit && sonChange; k++)
      for (int i = 0; i < _sonsMax && !lit; i++)
        lit = _sons[i].pris && !_sons[i].chemin[0] && _sons[i].pcm == _instrs[j].inst->samples[k].data;
    if (!lit) continue;
    strlcpy(rafraichis[n++], _instrs[j].chemin, CHEMIN_MAX);
    /* The engines that play it go silent first: the old kit must leave memory before the new one
     * comes (both may not fit the budget). */
    portENTER_CRITICAL(&_mux);
    for (uint8_t m = 0; m < MOTEURS; m++) if (_actif[m] == j || _proposition[m] == j) _proposition[m] = -2;
    portEXIT_CRITICAL(&_mux);
    _instrs[j].chemin[0] = 0;                      // never found again by name
    _instrs[j].libererApres = _echeance();
  }
  if (!n) { _nettoyerSonsOrphelins(); return 0; }
  for (int t = 0; t < 20; t++) {                   // the audio task adopts the silence (a block: 2.5 ms)
    bool attend = false;
    for (uint8_t m = 0; m < MOTEURS; m++) attend = attend || _proposition[m] == -2;
    if (!attend) break;
    vTaskDelay(pdMS_TO_TICKS(5));
  }
  _attendreLesRetraits();
  /* The wishes that named it are deposited again: servir() loads it anew and gives it back to
   * its engines; a kit held for the next cue is found missing and loaded again (_prechargerEmployes). */
  portENTER_CRITICAL(&_mux);
  for (uint8_t m = 0; m < MOTEURS; m++)
    for (int r = 0; r < n; r++)
      if (!strcmp(_voeux[m].veut, rafraichis[r])) { _voeux[m].ticket++; break; }
  portEXIT_CRITICAL(&_mux);
  for (int r = 0; r < n; r++) NIDMI_WEB_LOG("[sfz] %s relu : %s a change sur la SD", rafraichis[r], fichier);
  servir();
  return n;
}

// ── audio task ──────────────────────────────────────────────────────────────

static void _adopter(uint8_t m) {
  sfz16_engine* eng = _engs[m];
  if (!eng) return;
  /* THE FORGOTTEN INIT (§208, found by the voice photograph: inc_int was the
   * 1e9 clamp catching 44100/0 — a static engine starts zeroed, and nothing
   * had ever set its rate). The host tests all called sfz16_engine_init;
   * the card's loader never did. (The others are inited where they are allocated.) */
  static bool eng0Init = false;
  if (m == 0 && !eng0Init) { sfz16_engine_init(eng, float(AudioEngine::SAMPLE_RATE)); eng0Init = true; }
  /* Taken AND cleared in one step: a proposition deposited between a read and
   * a clear would be lost. */
  const int32_t p = __atomic_exchange_n(&_proposition[m], (int32_t)-1, __ATOMIC_ACQ_REL);
  if (p == -1) return;
  if (p == -2) {
    if (eng->inst) sfz16_set_instrument(eng, nullptr);
    _actif[m] = -1;
    if (_notesArmees[m]) _gen++;
    _notesArmees[m] = false;
    return;
  }
  if (p == _actif[m] && eng->inst == _instrs[p].inst) {   // the same kit again: its voices are not touched
    _notesArmees[m] = true;
    return;
  }
  sfz16_set_instrument(eng, _instrs[p].inst);   // fast-releases against the old one
  _actif[m] = (int8_t)p;
  _notesArmees[m] = true;
  _gen++;
}

void adopter() { for (uint8_t m = 0; m < MOTEURS; m++) _adopter(m); }

bool notesArmees(uint8_t m) { return m < MOTEURS && _notesArmees[m]; }

static inline float _borne(float gain) { return (gain < 0.0f) ? 0.0f : (gain > 4.0f ? 4.0f : gain); }

void fixerBloc(uint8_t m, uint32_t bloc, float gain) {
  if (m >= MOTEURS) return;
  _blocId[m] = bloc;
  _gain[m] = _borne(gain);
}

/* The kit's polyphony (§220): one byte per engine, copied into the kernel at each note — an engine
 * allocated later (the second, in PSRAM) takes it too. */
static volatile uint8_t _maxVoix[MOTEURS] = {0};
void setMaxVoices(uint8_t m, uint8_t n) {
  if (m < MOTEURS) _maxVoix[m] = (n >= SFZ16_MAX_VOICES) ? 0 : n;
}
uint8_t maxVoices(uint8_t m) { return (m < MOTEURS) ? _maxVoix[m] : 0; }

uint8_t fixerGainBloc(uint32_t bloc, float gain) {
  if (!bloc) return 0;
  uint8_t n = 0;
  for (uint8_t m = 0; m < MOTEURS; m++) if (_blocId[m] == bloc) { _gain[m] = _borne(gain); n++; }
  return n ? 1 : 0;
}

void fixerGainMoteur(uint8_t m, float gain) { if (m < MOTEURS) _gain[m] = _borne(gain); }

uint32_t blocId(uint8_t m)    { return m < MOTEURS ? _blocId[m] : 0; }
float    gainCible(uint8_t m) { return m < MOTEURS ? _gain[m] : 0.0f; }

float gainLisse(uint8_t m) {
  if (m >= MOTEURS) return 0.0f;
  _gainLisse[m] += (_gain[m] - _gainLisse[m]) * 0.25f;     // ~10 ms to get there at 2.5 ms a block
  if (fabsf(_gain[m] - _gainLisse[m]) < 0.0005f) _gainLisse[m] = _gain[m];
  return _gainLisse[m];
}

void controle(uint8_t m, uint8_t cc, uint8_t valeur) {
  if (m >= MOTEURS) return;
  _ccEntrant[m][cc & 127] = valeur;
  _ccRecus++;
}

static uint8_t sfzChannel(uint8_t canal) { return canal ? (uint8_t)(canal - 1) : 0; }

void noteOn(uint8_t m, uint8_t note, uint8_t velo, uint8_t canal) {
  sfz16_engine* eng = (m < MOTEURS) ? _engs[m] : nullptr;
  if (!velo || !eng) return;
  _notesRecues++;
  /* The CC state the regions' locc/hicc gates read: copied now, the one moment
   * they do (a CC that came before this note, in the order the MIDI arrived —
   * it was stored before the note was queued). */
  for (int i = 0; i < 128; i++) eng->cc[i] = _ccEntrant[m][i];
  eng->max_voices = _maxVoix[m];          // the kit's polyphony (§220)
  const uint32_t c0 = ESP.getCycleCount();
  sfz16_note_on_ch(eng, sfzChannel(canal), note, velo);
  const uint32_t dc = ESP.getCycleCount() - c0;
  BlockLoads::add(1, _blocId[m], dc);     // its block's load, live (§235): the audio task plays the notes
  _costOnN++; _costOnKcyc += dc >> 10; if (dc > _costOnMax) _costOnMax = dc;
  _costBlockOn += dc; if (_costBlockNotes < 255) _costBlockNotes++;
}
void noteOff(uint8_t m, uint8_t note, uint8_t canal) {
  sfz16_engine* e = (m < MOTEURS) ? _engs[m] : nullptr;
  if (e) sfz16_note_off_ch(e, sfzChannel(canal), note);
}

void expression(uint8_t m, uint8_t canal, uint8_t note, uint8_t kind, uint8_t value) {
  sfz16_engine* e = (m < MOTEURS) ? _engs[m] : nullptr;
  if (!e) return;
  const uint8_t ch = sfzChannel(canal);
  if (kind == 2) sfz16_midi(e, 0xB0 | ch, 74, value);
  else if (note == AudioEngine::TOUCH_CHANNEL) sfz16_midi(e, 0xD0 | ch, value, 0);
  else sfz16_midi(e, 0xA0 | ch, note, value);
}
/* Its cue slot is emptied, its output already silent (§212): the voices stop NOW — a release
 * tail left in the engine would ring in the next cue that takes it. */
void toutEteindre(uint8_t m) {
  sfz16_engine* e = (m < MOTEURS) ? _engs[m] : nullptr;
  if (!e) return;
  sfz16_all_notes_off(e);
  for (int i = 0; i < SFZ16_MAX_VOICES; i++) e->voices[i].active = 0;
}

bool rendreBloc(uint8_t m, float* g, float* d, uint32_t trames) {
  sfz16_engine* eng = (m < MOTEURS) ? _engs[m] : nullptr;
  if (!eng) return false;
  /* A NULL instrument still has voices to drain (sfz16_needs_render): skipping
   * the render left them active for good, holding pointers into an instrument
   * freed 150 ms later — reproduced on the card: a ringing crash, the
   * instrument unloaded, "voix: 1" forever. */
  const uint8_t fresh = _costBlockNotes;
  const uint32_t recents = (uint32_t)fresh + _costRecents[0] + _costRecents[1];   // this block and the two before
  _costRecents[1] = _costRecents[0]; _costRecents[0] = fresh;
  if (_costBlockOn > _costBurstMax) { _costBurstMax = _costBlockOn; _costBurstNotes = fresh; }
  _costNotesCyc = _costBlockOn;
  _costBlockOn = 0; _costBlockNotes = 0;
  if (!sfz16_needs_render(eng)) { _costKernel = 0; return false; }
  uint32_t voices = 0;                    // what the block renders: a kit voice's cost is its share (§231)
  for (int i = 0; i < SFZ16_MAX_VOICES; i++) voices += eng->voices[i].active ? 1 : 0;
  /* The CC crossfades (§433) follow the controller while a voice sounds: the
   * kernel reads the CC state at each render too, not only at the note. */
  for (int i = 0; i < 128; i++) eng->cc[i] = _ccEntrant[m][i];
  const uint32_t c0 = ESP.getCycleCount();
  memset(g, 0, trames * sizeof(float));
  memset(d, 0, trames * sizeof(float));
  sfz16_render(eng, g, d, trames);
  const uint32_t dc = ESP.getCycleCount() - c0;
  if (voices) ProcessCosts::note(ProcessCosts::PLAY_SFZ, dc / voices, trames);
  BlockLoads::add(1, _blocId[m], dc);     // its block's load, live (§235)
  const uint32_t budget = trames * 5000u;
  CostClass& c = _costClass[recents == 0 ? 0 : recents < 5 ? 1 : recents < 16 ? 2 : 3];
  c.n++; c.kcyc += dc >> 10; if (dc > c.max) c.max = dc;
  c.tranche[dc < budget / 2 ? 0 : dc < budget ? 1 : dc < 2 * budget ? 2 : dc < 4 * budget ? 3 : 4]++;
  _costKernel = dc; _costRecent = (uint8_t)(recents > 255 ? 255 : recents); _costFresh = fresh;
  return true;
}

void costBlock(uint32_t cyclesTotal) {
  _costTotalN++;
  if (cyclesTotal > _costTotalMax) _costTotalMax = cyclesTotal;
  if (cyclesTotal > 120u * 5000u) {                 // past one budget (FRAMES = 120): remember who it was
    _costTotalOver++;
    CostSlow& l = _costSlow[_costNSlow++ & 7];
    l.total = cyclesTotal; l.kernel = _costKernel; l.notes = _costNotesCyc;
    int voices = 0;
    for (uint8_t m = 0; m < MOTEURS; m++) voices += voixActives(m);
    l.fresh = _costFresh; l.recent = _costRecent; l.voices = (uint8_t)voices;
  }
}

void resetCost() {
  memset(_costClass, 0, sizeof _costClass); memset(_costSlow, 0, sizeof _costSlow);
  _costOnN = _costOnKcyc = _costOnMax = _costBurstMax = _costBurstNotes = 0;
  _costTotalN = _costTotalMax = _costTotalOver = _costNSlow = 0;
}

String cost() {
  String j = String("{\"budget\":") + String((unsigned)(120u * 5000u)) + ",\"note_on\":{\"n\":" + String((unsigned)_costOnN)
           + ",\"avg\":" + String((unsigned)(_costOnN ? (uint64_t)_costOnKcyc * 1024u / _costOnN : 0))
           + ",\"max\":" + String((unsigned)_costOnMax) + "},\"burst\":{\"max\":" + String((unsigned)_costBurstMax)
           + ",\"notes\":" + String((unsigned)_costBurstNotes) + "},\"classes\":[";
  for (int k = 0; k < 4; k++) {
    const CostClass& c = _costClass[k];
    j += String(k ? "," : "") + "{\"n\":" + String((unsigned)c.n) + ",\"avg\":" + String((unsigned)(c.n ? (uint64_t)c.kcyc * 1024u / c.n : 0))
       + ",\"max\":" + String((unsigned)c.max) + ",\"buckets\":[" + String((unsigned)c.tranche[0]);
    for (int t = 1; t < 5; t++) j += "," + String((unsigned)c.tranche[t]);
    j += "]}";
  }
  j += String("],\"total\":{\"n\":") + String((unsigned)_costTotalN) + ",\"max\":" + String((unsigned)_costTotalMax)
     + ",\"over_budget\":" + String((unsigned)_costTotalOver) + "},\"slow\":[";
  const uint32_t nl = _costNSlow < 8 ? _costNSlow : 8;
  for (uint32_t i = 0; i < nl; i++) {
    const CostSlow& l = _costSlow[(_costNSlow - nl + i) & 7];
    j += String(i ? "," : "") + "{\"total\":" + String((unsigned)l.total) + ",\"kernel\":" + String((unsigned)l.kernel)
       + ",\"notes\":" + String((unsigned)l.notes) + ",\"fresh\":" + String((unsigned)l.fresh)
       + ",\"recent\":" + String((unsigned)l.recent) + ",\"voices\":" + String((unsigned)l.voices) + "}";
  }
  return j + "]}";
}

// ── status ──────────────────────────────────────────────────────────────────

String lister(const char* dossier) {
  File d = SdCard::openForWeb(dossier);          // the web never walks a card in doubt
  if (!d) return String("{\"erreur\":\"introuvable : ") + echapper(dossier) + "\"}";
  if (!d.isDirectory()) return String("{\"erreur\":\"pas un dossier : ") + echapper(dossier) + "\"}";
  String j = "[";
  int n = 0;
  for (File f = d.openNextFile(); f; f = d.openNextFile()) {
    if (n++) j += ",";
    j += String("{\"nom\":\"") + echapper(f.name()) + "\",\"octets\":" + String((unsigned)f.size())
       + ",\"dossier\":" + (f.isDirectory() ? "true" : "false") + "}";
    if (n >= 48) break;
  }
  return j + "]";
}

/* Each kit held and what it holds, for the blocks of the grid (§235): single words, as below.
 * A kit leaving (its free deadline set) is said: it still holds its memory. `mono`: its stereo samples are
 * folded — "asked" (the .sfz: width=0), "no_room" (in stereo it does not fit). */
String memoryJson() {
  String j = "[";
  for (int i = 0; i < SIMULTANES; i++) {
    if (!_instrs[i].pris) continue;
    if (j.length() > 1) j += ",";
    j += String("{\"path\":\"") + echapper(_instrs[i].chemin) + "\",\"bytes\":" + String((unsigned)_instrs[i].octets)
       + ",\"leaving\":" + (_instrs[i].libererApres ? "true" : "false")
       + ",\"form\":\"" + (_instrs[i].form == IMA ? "ima" : _instrs[i].form == ULAW ? "ulaw"
                          : _instrs[i].form == MONO || _instrs[i].asked ? "mono" : "")
       + "\",\"why\":\"" + (_instrs[i].form != AS_ASKED ? "no_room" : _instrs[i].asked ? "asked" : "") + "\"}";
  }
  return j + "]";
}

/* What the pool holds, for the bench and for the day the app asks "what does
 * this cue cost": single words only (the sd-card task may be mid-load). */
String diagnostic() {
  String j = String("{\"dossier\":\"") + DOSSIER + "\",\"budget\":" + String((unsigned)budget())
           + ",\"octets\":" + String((unsigned)_octets) + ",\"en_memoire\":" + String(_nbPris)
           + ",\"dernier_ms\":" + String((unsigned)_dernierMs) + ",\"cc_recus\":" + String((unsigned)_ccRecus)
           + ",\"instruments\":[";
  bool premier = true;
  for (int i = 0; i < SIMULTANES; i++) {
    if (!_instrs[i].pris) continue;
    if (!premier) j += ",";
    premier = false;
    j += String("{\"chemin\":\"") + echapper(_instrs[i].chemin) + "\",\"actif\":"
       + (_tenu(i) ? "true" : "false") + ",\"retire\":" + (_instrs[i].libererApres ? "true" : "false") + "}";
  }
  /* The Control Changes held (the ones that are not 0): what a locc/hicc gate sees — engine 0's
   * under "cc", the others' under "cc1", "cc2", "cc3". */
  j += "]";
  for (uint8_t m = 0; m < MOTEURS; m++) {
    j += m ? String(",\"cc") + m + "\":{" : String(",\"cc\":{");
    bool premierCc = true;
    for (int i = 0; i < 128; i++) {
      if (!_ccEntrant[m][i]) continue;
      if (!premierCc) j += ",";
      premierCc = false;
      j += String("\"") + i + "\":" + (unsigned)_ccEntrant[m][i];
    }
    j += "}";
  }
  return j + "}";
}

static bool _finit(const char* nom, const char* ext) {
  const size_t n = strlen(nom), e = strlen(ext);
  return n >= e && !strcasecmp(nom + n - e, ext);
}

/* THE KITS OF /sfz, read as DIRECTORY ENTRIES (SdCard::listForWeb, §216): nothing is opened. Opening
 * every file to weigh it cost ~7 ms each, the "._" twins a Mac leaves beside every file included, and
 * the list ran out of its 900 ms before the last kit. A kit is a folder holding .sfz files; its WAV
 * files may sit one folder below (samples/), their weight is their size minus a 44-byte header (a
 * majorant of the PSRAM they take). Names starting with '.' are skipped: ._kit.sfz, .DS_Store,
 * .Spotlight-V100. */
namespace {
struct KitWalk {
  String   sfz[8];
  uint32_t sizes[8] = {0};
  int      ns = 0, wavCount = 0, seen = 0, depth = 0;
  uint32_t wavBytes = 0, t0 = 0;
  bool     truncated = false;
  String   folder;
};
bool visitKit(const char* name, bool dir, uint32_t size, void* ctx) {
  KitWalk& k = *(KitWalk*)ctx;
  if (++k.seen > 800 || millis() - k.t0 > 900) { k.truncated = true; return false; }
  if (name[0] == '.') return true;
  if (dir) {
    if (k.depth < 1) {
      const String back = k.folder;
      k.folder = back + "/" + name;
      k.depth++;
      SdCard::listForWeb(k.folder.c_str(), visitKit, ctx);
      k.depth--;
      k.folder = back;
    }
    return !k.truncated;
  }
  if (_finit(name, ".wav")) { k.wavBytes += (size > 44) ? size - 44 : 0; k.wavCount++; }
  else if (k.depth == 0 && _finit(name, ".sfz") && k.ns < 8) { k.sfz[k.ns] = name; k.sizes[k.ns] = size; k.ns++; }
  return true;
}
struct RootWalk {
  String*  json;
  int      kits = 0, seen = 0;
  uint32_t t0 = 0;
  bool     truncated = false;
};
bool visitRoot(const char* name, bool dir, uint32_t size, void* ctx) {
  RootWalk& r = *(RootWalk*)ctx;
  if (name[0] == '.') return true;             // hidden entries are not kits (nor folders of kits)
  if (++r.seen > 64 || r.kits >= 64 || millis() - r.t0 > 900) { r.truncated = true; return false; }
  String& j = *r.json;
  if (!dir) {                                  // a .sfz at the root of /sfz: no folder, no WAV to weigh
    if (_finit(name, ".sfz")) {
      if (r.kits++) j += ",";
      j += String("{\"path\":\"") + echapper(name) + "\",\"bytes\":" + String((unsigned)size)
         + ",\"wav_bytes\":0,\"wav_count\":0}";
    }
    return true;
  }
  KitWalk k;
  k.t0 = r.t0;
  k.folder = String(DOSSIER) + "/" + name;
  SdCard::listForWeb(k.folder.c_str(), visitKit, &k);
  for (int i = 0; i < k.ns && r.kits < 64; i++) {
    if (r.kits++) j += ",";
    j += String("{\"path\":\"") + echapper(String(name) + "/" + k.sfz[i]) + "\",\"bytes\":"
       + String((unsigned)k.sizes[i]) + ",\"wav_bytes\":" + String((unsigned)k.wavBytes)
       + ",\"wav_count\":" + String(k.wavCount) + "}";
  }
  if (k.truncated) { r.truncated = true; return false; }
  return true;
}
}  // namespace

String listerKits() {
  String j = String("{\"sd\":\"") + SdCard::state() + "\",\"folder\":\"" + DOSSIER
           + "\",\"budget\":" + String((unsigned)budget()) + ",\"kits\":[";
  RootWalk r;
  r.json = &j;
  r.t0 = millis();
  SdCard::listForWeb(DOSSIER, visitRoot, &r);
  return j + "],\"truncated\":" + (r.truncated ? "true" : "false") + "}";
}

String echapper(const String& s) {
  String o; o.reserve(s.length() + 8);
  for (size_t i = 0; i < s.length(); i++) {
    const char c = s[i];
    if (c == '"' || c == '\\') { o += '\\'; o += c; }
    else if ((uint8_t)c < 0x20) o += ' ';
    else o += c;
  }
  return o;
}

/* The status reads single words of the pool. A slot being read is the playing
 * one: it is freed only after it stopped being (and RETRAIT_MARGIN_MS more),
 * which is long next to a status call. */
static const InstrSfz* _jouant(uint8_t m) {
  const int a = (m < MOTEURS) ? _actif[m] : -1;
  return (a >= 0 && _instrs[a].pris && _instrs[a].inst) ? &_instrs[a] : nullptr;
}

bool    charge(uint8_t m)  { return m < MOTEURS && (_actif[m] >= 0 || _proposition[m] >= 0); }
bool    actif() {
  for (uint8_t m = 0; m < MOTEURS; m++) if (_engs[m] && sfz16_needs_render(_engs[m])) return true;
  return false;
}
bool    chargement() {
  bool b = false;
  portENTER_CRITICAL(&_mux);
  for (uint8_t m = 0; m < MOTEURS; m++) b = b || (_voeux[m].servi != _voeux[m].ticket);
  portEXIT_CRITICAL(&_mux);
  return b;
}
int     enMemoire()        { return _nbPris; }
String  refusalJson() {
  char path[CHEMIN_MAX]; uint32_t w[FORMS], room;
  portENTER_CRITICAL(&_mux);
  strlcpy(path, _refusal.path, sizeof path); memcpy(w, _refusal.w, sizeof w); room = _refusal.room;
  portEXIT_CRITICAL(&_mux);
  return "{\"path\":\"" + echapper(path) + "\",\"weights\":" + _weightsText(w) + ",\"room\":" + String((unsigned)room) + "}";
}
/* WHAT THIS CARD GIVES ITS KITS, from the PSRAM it has: all but 4 MB (the sounds, the heads, the externals, the
 * composition), and never less than half — 4 MB of 8, 12 of 16, 28 of 32. */
size_t  budget() {
  static size_t b = 0;
  if (!b) {
    const size_t total = heap_caps_get_total_size(MALLOC_CAP_SPIRAM), rest = 4u * 1024 * 1024;
    b = total > 2 * rest ? total - rest : total / 2;
  }
  return b;
}
String  demande(uint8_t m) {
  if (m >= MOTEURS) return String();
  char s[CHEMIN_MAX]; portENTER_CRITICAL(&_mux); strlcpy(s, _voeux[m].veut, sizeof s); portEXIT_CRITICAL(&_mux);
  return String(s);
}
String  chemin(uint8_t m)  { const InstrSfz* i = _jouant(m); return i ? String(i->chemin) : String(""); }
int     regions(uint8_t m) { const InstrSfz* i = _jouant(m); return i ? i->inst->region_count : 0; }
int     samples(uint8_t m) { const InstrSfz* i = _jouant(m); return i ? i->inst->sample_count : 0; }
size_t  octets()           { return _octets; }
int     voixActives(uint8_t m) { return (m < MOTEURS && _engs[m]) ? sfz16_active_voices(_engs[m]) : 0; }
uint32_t generation()   { return _gen; }
uint32_t notesRecues()  { return _notesRecues; }
/* DIAGNOSTIC (§208) : le moteur tient-il un instrument, et que vaut sa
 * premiere region ? Dit par la carte, pas devine. */
bool moteurInstValide(uint8_t m) {
  const sfz16_instrument* in = (m < MOTEURS && _engs[m]) ? _engs[m]->inst : nullptr;
  return in && _actif[m] >= 0 && in->region_count >= 1;
}
String regionPremiere(uint8_t m) {
  const InstrSfz* i = _jouant(m);
  if (!i || i->inst->region_count < 1) return String("{}");
  const sfz16_region* r = &i->inst->regions[0];
  return String("{\"lo\":") + r->lokey + ",\"hi\":" + r->hikey
       + ",\"lovel\":" + r->lovel + ",\"hivel\":" + r->hivel
       + ",\"sample_index\":" + r->sample_index + ",\"cc\":" + r->cc_count + "}";
}
void blocRendu()       { _blocsRendus++; }
void evenementVu()     { _evenementsVus++; }
uint32_t blocsRendus()    { return _blocsRendus; }
uint32_t evenementsVus()  { return _evenementsVus; }
String  erreur()        { char s[sizeof _erreur]; portENTER_CRITICAL(&_mux); strlcpy(s, _erreur, sizeof s); portEXIT_CRITICAL(&_mux); return String(s); }

}  // namespace SfzStore
