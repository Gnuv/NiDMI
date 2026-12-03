#include "CueStore.h"
#include "../sync/Beat.h"
#include "../config/Stockage.h"
#include "ScriptStore.h"
#include "../midi/MidiRouter.h"
#include "../Globals.h"
#include "../audio/AudioEngine.h"
#include "../audio/SfzStore.h"
#include "../audio/SynthVoice.h"   // the synth voice beside the sampler (§210)
#include "../audio/Effects.h"      // the low-pass and the reverb (§210)
#include "../audio/Instruments.h"  // the instrument modules (§378)
#include "../audio/AudioIn.h"      // the AMYboard's audio input (MESURES §348)
#include "../server/ServerCore.h"     // nidmi_ws_pousser : la carte ANNONCE son etat
#include "../config/EcrituresDifferees.h"
#include "Repertoire.h"
#include <LittleFS.h>
#include <memory>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "../diag/Chronos.h"     // le retard des cues minutees, et ce que coute une cue (§172)
#include <Preferences.h>          // les options du transport (§181)
#include <esp_timer.h>            // the measured cue counts in microseconds (§329)

namespace Cues {
namespace {

/* ── LE VERROU DU SEQUENCEUR (MESURES §172) ────────────────────────────────
 * Deux taches le pilotent : la boucle, qui fait avancer les cues minutees, et
 * le serveur web, par qui arrivent PLAY, STOP, GO, goto. Rien ne les separait,
 * et appliquer une cue prend 30 a 50 ms (scripts lus en flash, echantillons
 * armes) : une commande pouvait s'intercaler au milieu d'une autre. Toute
 * fonction publique le prend ; recursif, car elles s'appellent entre elles
 * (demarrer -> aller). Cree a l'initialisation statique, avant toute tache. */
StaticSemaphore_t _tamponVerrouSeq;
SemaphoreHandle_t _verrouSeq = xSemaphoreCreateRecursiveMutexStatic(&_tamponVerrouSeq);
struct VerrouSeq {
  VerrouSeq()  { if (_verrouSeq) xSemaphoreTakeRecursive(_verrouSeq, portMAX_DELAY); }
  ~VerrouSeq() { if (_verrouSeq) xSemaphoreGiveRecursive(_verrouSeq); }
};

constexpr const char* PARTITION = Stockage::PARTITION;
constexpr const char* BASE      = Stockage::BASE;

bool  _monte    = false;
bool  _lecture  = false;
int   _index    = 0;
/* Les options du transport (§181) et qui veut connaitre son etat. */
bool  _boucle       = false;
bool  _auDemarrage  = false;
void (*_rappelEtat)(const Etat&) = nullptr;
constexpr const char* NVS_OPTIONS = "nidmi-cues";
uint32_t _debutMs = 0;      // instant d'activation de la cue courante
/* THE RELEASE OF THE CUE THAT PLAYS, in seconds (§211): its sounds fall in it when the
 * next cue arrives. 0: they are cut, as before. Written by _appliquer, read at the next. */
float    _releaseSortant = 0.0f;
/* ── LA PAUSE APPARTIENT A LA CARTE, ELLE AUSSI ─────────────────────────────
 * L'app avait la sienne, purement locale : appuyer sur STOP en lecture la
 * mettait en pause pendant que la carte CONTINUAIT. L'ecran disait « arrete »,
 * le son continuait — un mensonge d'etat, exactement ce que le sequenceur
 * unique doit supprimer.
 * Une pause n'est pas un arret : elle GELE le decompte la ou il en est. On
 * retient donc l'ecoule, et la reprise recule l'origine d'autant au lieu de
 * repartir de zero. */
bool     _enPause  = false;
uint32_t _ecouleMs = 0;     // ce qui s'etait ecoule au moment de la pause
float _dureeCourante = 0.0f;

/* ── THE MEASURED CUE (MESURES §329) ──────────────────────────────────────────
 * A cue's parameters may say `bars=8;sig=7/8;bpm=168` — a number of bars, a time signature, and
 * the tempo of the signature's DENOMINATOR note (the app converts: the card needs no notion of a
 * dotted quarter). The card then counts from the cue's first barline, in microseconds, each
 * barline computed from that origin (never added up: nothing drifts) :
 *   barend=follow  the next cue at the last barline (the line's duration says so too)
 *   barend=hold    the bars go on, it waits for a GO
 *   barend=loop    the count starts again at bar 1 until a GO
 *   goat=bar|turn  a GO (the app's, a pedal's, s("sys.nextcue")) is HELD and leaves at the next
 *                  barline, or at the end of the turn; absent, at once. A second GO while one is
 *                  held leaves at once: the way out. A jump (goto, previous) is never held.
 *   mclock=1       MIDI clock, 24 per quarter note, Start when it begins and Stop when it ends
 *   click=1        a click on each beat, the first of the bar accented
 * On each beat the bus says where the count is (r("sys.bar"), r("sys.beat"), r("sys.bpm") in
 * quarter notes). All of it runs in the loop (1 ms a turn): the clock's ticks are right to the
 * millisecond, no finer. */
struct Meter {
  bool     on = false;
  uint16_t bars = 0;
  uint8_t  num = 4, den = 4;
  uint8_t  end = 0;        // 0 hold · 1 follow · 2 loop
  uint8_t  goAt = 0;       // 0 at once · 1 the next barline · 2 the end of the turn
  bool     clock = false, click = false;
  double   beatUs = 0.0;   // one beat of the signature
};
Meter    _meter;
int64_t  _meterT0Us = 0;         // the first barline
int64_t  _meterPausedUs = 0;     // what had elapsed when the pause froze it
int64_t  _beatSeen = -1;         // the last beat said (click, bus)
int64_t  _clockSent = 0;         // MIDI clock ticks sent since the first barline
bool     _clockRunning = false;  // Start was sent, Stop is owed
int      _goHeld = -1;           // the cue a held GO goes to; -1: none
int64_t  _goAtUs = 0;            // when it leaves
/* THE DATED GO (gotoAt, PROPOSITION_HORLOGE.md §6.4): the cue (-1: the next), whether it plays,
 * the instant in local µs. -2: none. */
int      _datedTarget = -2;
bool     _datedPlay = false;
int64_t  _datedAtUs = 0;

// Decoupe "a|b|c" sans allouer de tableau : on avance de separateur en
// separateur. Retourne le champ n (vide si absent).
String _champ(const String& ligne, int n) {
  int debut = 0;
  for (int i = 0; i < n; i++) {
    const int p = ligne.indexOf('|', debut);
    if (p < 0) return String("");
    debut = p + 1;
  }
  const int fin = ligne.indexOf('|', debut);
  String v = (fin < 0) ? ligne.substring(debut) : ligne.substring(debut, fin);
  v.trim();
  return v;
}

bool _ligneUtile(const String& l) {
  String t = l; t.trim();
  return t.length() && !t.startsWith("#");
}

/* Le premier son d'une liste « a.wav,b.wav » : celui que le clavier jouera —
 * a l'arrivee sur la cue (_appliquer) comme au demarrage (moteurEmploye). */
String _premierSon(const String& noms) {
  const int v = noms.indexOf(',');
  String p = (v < 0) ? noms : noms.substring(0, v);
  p.trim();
  return p;
}

/* La valeur de `cle` dans « cle=valeur;cle=valeur » ; "" si elle n'y est pas. */
String _valeurDe(const String& params, const char* cle) {
  int debut = 0;
  while (debut < (int)params.length()) {
    int fin = params.indexOf(';', debut);
    if (fin < 0) fin = params.length();
    const String kv = params.substring(debut, fin);
    debut = fin + 1;
    const int eq = kv.indexOf('=');
    if (eq <= 0) continue;
    String k = kv.substring(0, eq); k.trim();
    if (k != cle) continue;
    String v = kv.substring(eq + 1); v.trim();
    return v;
  }
  return String("");
}

/* ── AUTOMATION : LES COURBES DE LA CUE COURANTE ───────────────────────────
 * Reechantillonnees par l'app (voir CueStore.h), donc ici : un tableau de
 * nombres par parametre, et une interpolation lineaire sur la duree de la cue.
 * Borne, and in PSRAM (§271): the card's internal RAM is the scarce resource, and only the loop
 * reads them, every 20 ms. Plaits' continuous params and volume, then a block's: "gain@<block>"
 * (a player's, a list's, a kit's volume) and an effect's "lp_cutoff@<block>"… */
namespace {
  constexpr uint8_t kMaxCourbes = 12;
  constexpr uint8_t kMaxPoints  = 128;   // one every 0.25 s, the app sends 32 to 128 (§274)
  struct Courbe {
    char     param[12] = {0};
    uint32_t bloc = 0;                   // after "@": the block it drives, 0 = Plaits' own names
    uint8_t  n = 0;
    float    v[kMaxPoints] = {0};
  };
  Courbe* _courbes = nullptr;            // kMaxCourbes, allocated at the first cue that has any
  uint8_t _nCourbes = 0;
  uint32_t _dernierAppliqueMs = 0;
  /* THE LEAVING CUE'S (§274): its curves go on through its Release, in its slot only, on its own
   * clock — they froze at the GO. The two tables swap at each cue: no copy, no allocation. */
  Courbe* _sortantes = nullptr;
  uint8_t _nSortantes = 0;
  int8_t   _slotSortantes = -1;
  uint32_t _debutSortantesMs = 0;
  float    _dureeSortantes = 0.0f;
  uint32_t _debutAvantMs = 0;            // the clock of the cue that played, kept by aller()
  float    _dureeAvant = 0.0f;
  uint32_t _dernierSortantesMs = 0;
  /* The curves' duration: the cue's, or for one that waits for a GO with a duration (« halt »),
   * its `autodur=` — the browser plays them over it, then holds their end (§274). */
  float    _dureeCourbes = 0.0f;

  void _oublierCourbes() { _nCourbes = 0; _nSortantes = 0; }

  /* The cue that played is about to leave: its curves become the leaving ones, from its slot. */
  void _retirerCourbes() {
    Courbe* t = _sortantes; _sortantes = _courbes; _courbes = t;
    _nSortantes = _nCourbes; _nCourbes = 0;
    _slotSortantes = AudioEngine::slotCourant();
    _debutSortantesMs = _debutAvantMs;
    _dureeSortantes = _dureeAvant;
    if (_slotSortantes < 0 || _dureeSortantes <= 0.0f) _nSortantes = 0;
  }

  /* "harmonics:0.1,0.2;volume:1.0,0.9" — analyse a l'ACTIVATION de la cue,
   * jamais dans la boucle : un changement de cue est rare, la boucle ne l'est
   * pas. */
  void _analyserCourbes(const String& spec) {
    _nCourbes = 0;
    if (!spec.length()) return;
    if (!_courbes) {
      _courbes = (Courbe*)heap_caps_calloc(kMaxCourbes, sizeof(Courbe), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
      if (!_courbes) { Serial.println("[cues] automation : pas de PSRAM pour les courbes"); return; }
    }
    if (!_sortantes)   // the second table, for the cue that leaves next (§274)
      _sortantes = (Courbe*)heap_caps_calloc(kMaxCourbes, sizeof(Courbe), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    int debut = 0;
    while (debut < (int)spec.length() && _nCourbes < kMaxCourbes) {
      int fin = spec.indexOf(';', debut);
      if (fin < 0) fin = spec.length();
      String bloc = spec.substring(debut, fin);
      debut = fin + 1;
      const int deuxPoints = bloc.indexOf(':');
      if (deuxPoints <= 0) continue;
      String nom = bloc.substring(0, deuxPoints); nom.trim();
      uint32_t cible = 0;
      const int at = nom.indexOf('@');
      if (at > 0) { cible = (uint32_t)strtoul(nom.c_str() + at + 1, nullptr, 10); nom = nom.substring(0, at); }
      if (!nom.length() || nom.length() >= (int)sizeof(Courbe::param)) continue;
      Courbe& co = _courbes[_nCourbes];
      co = Courbe{};
      strlcpy(co.param, nom.c_str(), sizeof co.param);
      co.bloc = cible;
      String liste = bloc.substring(deuxPoints + 1);
      int d2 = 0;
      while (d2 < (int)liste.length() && co.n < kMaxPoints) {
        int f2 = liste.indexOf(',', d2);
        if (f2 < 0) f2 = liste.length();
        co.v[co.n++] = liste.substring(d2, f2).toFloat();
        d2 = f2 + 1;
      }
      if (co.n) _nCourbes++;
    }
  }

  /* Valeur de la courbe a l'avancement t (0..1), par interpolation lineaire.
   * Un seul point = une constante ; hors bornes = les extremites. */
  float _valeurA(const Courbe& co, float t) {
    if (co.n == 0) return 0.f;
    if (co.n == 1) return co.v[0];
    if (t <= 0.f)  return co.v[0];
    if (t >= 1.f)  return co.v[co.n - 1];
    const float x = t * (co.n - 1);
    const uint8_t i = (uint8_t)x;
    const float f = x - (float)i;
    return co.v[i] + (co.v[i + 1] - co.v[i]) * f;
  }

  /* A set of curves at its progress t, in ITS slot (§274): the cue that plays, or the one leaving
   * in its Release. A block's gain and an effect's parameter reach that slot's only — a block that
   * goes on has passed into the arriving slot (switchSlots), the leaving curve no longer drives it.
   * `instant`: at the cue's start, the voices take the curve's value at once, without the 10 ms
   * glide — a curve from 0 began with a burst at the cue's own gain. The output volume
   * (Plaits' old « volume ») is the cue that plays', never the leaving one's. */
  void _appliquerAutomation(const Courbe* courbes, uint8_t nCourbes, int8_t slot, float t, bool instant) {
    if (!nCourbes || slot < 0) return;
    const int8_t sv = AudioEngine::synthDuSlot((uint8_t)slot), sv2 = AudioEngine::synth2DuSlot((uint8_t)slot);
    AudioEngine::Params p = (sv >= 0) ? SynthVoice::params((uint8_t)sv) : AudioEngine::params();
    bool toucheParams = false;
    for (uint8_t k = 0; k < nCourbes; k++) {
      const float v = _valeurA(courbes[k], t);
      const char* n = courbes[k].param;
      if (const uint32_t bl = courbes[k].bloc) {
        /* A block's (§271): its gain by the fader's living path, an effect's parameter — that
         * block's, in that slot. */
        if (!strcmp(n, "gain")) AudioEngine::fixerGainBloc(bl, v, slot, instant);
        else if (Effects::isParam(n)) Effects::setParam(n, v, (uint8_t)(1u << slot), 0, bl);
        else if (Instruments::isParam(n)) Instruments::setParam(n, v, (uint8_t)(1u << slot), 0, bl);   // §378
        continue;
      }
      if      (!strcmp(n, "harmonics"))  { p.harmonics = v; toucheParams = true; }
      else if (!strcmp(n, "timbre"))     { p.timbre    = v; toucheParams = true; }
      else if (!strcmp(n, "morph"))      { p.morph     = v; toucheParams = true; }
      else if (!strcmp(n, "decay"))      { p.decay     = v; toucheParams = true; }
      else if (!strcmp(n, "lpg_colour")) { p.lpgColour = v; toucheParams = true; }
      else if (!strcmp(n, "drone"))      { p.drone     = v; toucheParams = true; }
      else if (!strcmp(n, "volume"))     { if (slot == AudioEngine::slotCourant()) AudioEngine::setVolume(v); }
      else if (!strcmp(n, "synthgain")) {                                                       // §210
        for (const int8_t s : {sv, sv2})
          if (s >= 0) SynthVoice::setVoiceGain((uint8_t)s, v);
      }
    }
    if (!toucheParams) return;
    if (slot == AudioEngine::slotCourant()) { AudioEngine::setParams(p); return; }
    for (const int8_t s : {sv, sv2})
      if (s >= 0) SynthVoice::setParams((uint8_t)s, p);
  }
}

// Applique a la carte ce que la cue decrit. C'est ICI que « changer de cue »
// prend un sens materiel — et nulle part dans le navigateur.
/* Les chemins sfz= que la LISTE ENTIÈRE nomme encore (§207, décision du 6
 * octobre) : l'entretien décharge un instrument chargé qu'aucune cue ne
 * nomme plus. Passe par lire() : _pourChaqueLigne est défini plus bas. */
/* THE KITS OF THE CUE THAT PLAYS (§218): the one it plays (sfz=) and the ones it holds without
 * playing them (sfzpre=: a kit block muted on that cue, loaded ahead). Gael: a kit loads with the
 * cue that names it and leaves with the first one that does not — to keep it loaded, the block
 * spans the cues; to load it ahead, it is muted on the cue before. The leaving cue's kit stays
 * while its slot sounds (an engine holds it, SfzStore). It was "every kit the LIST names": with
 * two big kits in a list, the second never found room. */
static String _kitsCue;
static String _sfzEmployes() { return _kitsCue; }

/* ── THE CUE SLOTS (MESURES §212) ─────────────────────────────────────────
 * Gael: "the departure case and the arrival case must be active at the same time during the
 * fade; only two; a jump while a release is not over cuts the sound with a very brief
 * fade-out". The arriving cue takes the OTHER slot; the cue that played leaves in its Release
 * (its instruments, its effects and its scripts keep playing) or is cut in 10 ms; a slot still
 * busy when a cue needs it is cut and waited for (10 ms and a block). */
int8_t _slotScriptsSortants = -1;      // the slot whose cue links are the leaving branch (MidiRouter)

/* The audio task drained the slot: the loop disarms what it armed there, and frees it. */
static void _nettoyerSlot(uint8_t s) {
  if (_slotScriptsSortants == (int8_t)s) { g_midiRouter.fermerSortie(); _slotScriptsSortants = -1; }
  for (const int8_t sv : {AudioEngine::synthDuSlot(s), AudioEngine::synth2DuSlot(s)})
    if (sv >= 0) { String r; SynthVoice::configure((uint8_t)sv, -1, 0, 0, 1.0f, r); }
  bool kits = false;
  for (uint8_t i = 0; i < AudioEngine::KITS_PER_SLOT; i++) {
    const int8_t k = AudioEngine::kitDuSlot(s, i);
    if (k >= 0) { String r; SfzStore::proposer((uint8_t)k, "", r); kits = true; }   // the engine lets go of its kit
  }
  Effects::off(s);
  Instruments::off(s);
  AudioEngine::libererSlot(s);
  if (kits && SfzStore::enMemoire()) SfzStore::entretenir(_sfzEmployes());
}

/* The slot a cue is about to take: whatever still plays in it is cut, and waited for. */
static void _viderSlot(uint8_t s) {
  const uint8_t e = AudioEngine::etatSlot(s);
  if (e == AudioEngine::SLOT_LIBRE) return;
  if (e != AudioEngine::SLOT_VIDE) {
    AudioEngine::couperSlot(s);
    for (int i = 0; i < 60 && AudioEngine::etatSlot(s) != AudioEngine::SLOT_VIDE; i++) vTaskDelay(1);
    if (AudioEngine::etatSlot(s) != AudioEngine::SLOT_VIDE)
      Serial.printf("[cues] slot %u not drained in 60 ms: freed all the same\n", (unsigned)s);
  }
  _nettoyerSlot(s);
}

/* Field `i` of a comma list ("" past its end), trimmed: the cue's lists go by position. */
static String _field(const String& list, uint8_t i) {
  int start = 0;
  for (uint8_t k = 0; k < i; k++) {
    const int comma = list.indexOf(',', start);
    if (comma < 0) return String();
    start = comma + 1;
  }
  const int end = list.indexOf(',', start);
  String f = list.substring(start, end < 0 ? list.length() : end);
  f.trim();
  return f;
}

/* THE ARRIVING SLOT'S ROUTING (§221, §230), posted before it plays (§238): the group of each
 * instrument block — grp=<bloc>:<group>,…, a block it does not place is in group 0 — and the
 * cue's effects. What goes on finds them at the switch: a note of its group, its effects. */
static void _routerSlot(uint8_t s, const String& params) {
  uint32_t blocs[AudioEngine::GROUPS_PER_SLOT]; uint8_t groupes[AudioEngine::GROUPS_PER_SLOT];
  uint8_t n = 0;
  const String grp = _valeurDe(params, "grp");
  for (int d = 0; d < (int)grp.length() && n < AudioEngine::GROUPS_PER_SLOT;) {
    const int v = grp.indexOf(',', d);
    const String paire = grp.substring(d, v < 0 ? grp.length() : v);
    const int dp = paire.indexOf(':');
    if (dp > 0) {
      blocs[n] = (uint32_t)paire.substring(0, dp).toInt();
      groupes[n] = (uint8_t)constrain(paire.substring(dp + 1).toInt(), 0, AudioEngine::GROUP_MAX);
      n++;
    }
    if (v < 0) break;
    d = v + 1;
  }
  AudioEngine::setBlockGroups(s, blocs, groupes, n);
  String raison;
  if (!Effects::configureFromCue(s, params, raison))
    Serial.printf("[cues] effects refused: %s\n", raison.c_str());
  raison = "";
  if (!Instruments::configureFromCue(s, params, raison))
    Serial.printf("[cues] instruments refused: %s\n", raison.c_str());
}

/* WHAT GOES ON (§212, §238): what the leaving slot plays that the arriving cue plays too — a kit
 * (the same kit for the same block), the synth voice (the same block), a play list (the same
 * block). Handed over at the switch, with its ringing voices. */
static AudioEngine::HandOver _continued(uint8_t from, const Cue& c) {
  AudioEngine::HandOver h;
  if (c.engine != -2) return h;
  const String sfz = _valeurDe(c.params, "sfz"), sfzBloc = _valeurDe(c.params, "sfzbloc"),
               sfzCh = _valeurDe(c.params, "sfzch");
  for (uint8_t i = 0; i < AudioEngine::KITS_PER_SLOT; i++) {
    const String chemin = _field(sfz, i);
    const uint32_t bloc = (uint32_t)_field(sfzBloc, i).toInt();
    if (!chemin.length() || !bloc) continue;
    for (uint8_t j = 0; j < AudioEngine::KITS_PER_SLOT; j++) {
      const int8_t m = AudioEngine::kitDuSlot(from, j);
      bool pris = false;                    // an engine goes to one position
      for (uint8_t p = 0; p < i; p++) pris = pris || h.kit[p] == m;
      if (m < 0 || pris) continue;
      if (SfzStore::blocId((uint8_t)m) == bloc && SfzStore::demande((uint8_t)m) == chemin) {
        h.kit[i] = m;
        h.kitChannel[i] = (uint8_t)_field(sfzCh, i).toInt();
        break;
      }
    }
  }
  const uint32_t bs = (uint32_t)_valeurDe(c.params, "synthbloc").toInt();
  const int8_t a1 = AudioEngine::synthDuSlot(from);
  h.synth = _valeurDe(c.params, "synth").length() && bs && a1 >= 0 && SynthVoice::bloc((uint8_t)a1) == bs;
  if (_valeurDe(c.params, "liste").length()) {
    const String blocs = _valeurDe(c.params, "lbloc");
    for (uint8_t i = 0; i < AudioEngine::LISTES_MAX; i++) h.lists[i] = (uint32_t)_field(blocs, i).toInt();
  }
  return h;
}

/* A cue's block envelopes (§272, `benv=`): how many, into `out`; the ones beyond BLOCK_ENVS said. */
static uint8_t _blockEnvs(const Cue& c, AudioEngine::BlockEnvSpec* out) {
  uint8_t dropped = 0;
  const uint8_t n = AudioEngine::parseBlockEnvs(_valeurDe(c.params, "benv"), out, AudioEngine::BLOCK_ENVS, dropped);
  if (dropped)
    Serial.printf("[cues] %u block envelope(s) left out: a cue holds %u\n", (unsigned)dropped, (unsigned)AudioEngine::BLOCK_ENVS);
  return n;
}

/* THE CUE ARRIVES (§211-212): in the other slot, emptied first; the one that played leaves —
 * in its case Release, or in its blocks' (§272) — its scripts becoming the leaving branch, or is
 * cut. Its Delay, Attack and Sustain shape the new slot's output, its blocks' envelopes their
 * own. WHAT GOES ON passes to it at the switch itself, its
 * groups and effects posted just before (§238): the rest of the cue — its scripts first — takes
 * tens of ms, and a slot being cut is silent in 10, then stops what it still holds. `suite` says
 * what was handed over. Returns the new slot. */
static uint8_t _changerDeSlot(const Cue& c, float releaseSortant, AudioEngine::HandOver& suite) {
  const int8_t avant = AudioEngine::slotCourant();
  const uint8_t nouveau = (avant == 0) ? 1 : 0;
  _viderSlot(nouveau);
  if (c.engine == -2) _routerSlot(nouveau, c.params);
  const bool joue = avant >= 0 && AudioEngine::etatSlot((uint8_t)avant) == AudioEngine::SLOT_COURANT;
  suite = joue ? _continued((uint8_t)avant, c) : AudioEngine::HandOver{};
  AudioEngine::BlockEnvSpec envs[AudioEngine::BLOCK_ENVS];
  const uint8_t nEnvs = _blockEnvs(c, envs);
  AudioEngine::armBlockPans(nouveau, _valeurDe(c.params, "pan"));   // its blocks' pans (§391)
  AudioEngine::switchSlots(joue ? avant : -1, nouveau, suite, releaseSortant,
                           _valeurDe(c.params, "cdelay").toFloat() / 1000.0f,
                           _valeurDe(c.params, "cattack").toFloat() / 1000.0f,
                           _valeurDe(c.params, "csustain").length() ? _valeurDe(c.params, "csustain").toFloat() : 1.0f,
                           envs, nEnvs, c.duree);
  if (joue && AudioEngine::etatSlot((uint8_t)avant) == AudioEngine::SLOT_SORTANT) {
    g_midiRouter.ouvrirSortie();
    _slotScriptsSortants = avant;
  } else {
    g_midiRouter.fermerSortie();
    _slotScriptsSortants = -1;
  }
  return nouveau;
}

void _appliquer(const Cue& c) {
  /* Les courbes d'abord : analysees ICI, a l'activation, jamais dans la boucle.
   * Une cue sans automation en vide la table — sinon la courbe de la cue
   * precedente continuerait de tirer les parametres, exactement le comportement
   * fantome corrige ailleurs (§89.1). The ones of the cue that played go on in its slot (§274). */
  _retirerCourbes();
  _analyserCourbes(c.env);
  _dureeCourbes = (c.duree > 0.0f) ? c.duree : _valeurDe(c.params, "autodur").toFloat();
  /* 0. THE SLOT (§212) — before the scripts: the links that played become the leaving branch.
   * The Release that applies is the LEAVING cue's, kept when it arrived, capped by this cue's
   * duration as in the browser (D17): releases never pile up across cues. */
  const float releaseSortant = (c.duree > 0.0f && _releaseSortant > c.duree) ? c.duree : _releaseSortant;
  _releaseSortant = _valeurDe(c.params, "crelease").toFloat() / 1000.0f;
  /* THE KITS (§218), on EVERY cue — a cue without sound unloads them too: the ones it names are
   * loaded (sfzpre= ones without playing), the others leave once no slot sounds with them. Said
   * BEFORE the cue's kit is asked for: the SD task judges a lack of room against this list (a
   * kit that is leaving frees room: the wish waits; one the cue keeps does not). */
  {
    const String tenus = _valeurDe(c.params, "sfzpre");
    const String joues = _valeurDe(c.params, "sfz");
    _kitsCue = "";
    for (uint8_t i = 0; i < AudioEngine::KITS_PER_SLOT; i++) {   // the ones it plays: a third is not loaded (§234)
      const String k = _field(joues, i);
      if (k.length()) _kitsCue += (_kitsCue.length() ? "," : "") + k;
    }
    if (tenus.length()) _kitsCue += (_kitsCue.length() ? "," : "") + tenus;
    if (_kitsCue.length() || SfzStore::enMemoire()) SfzStore::entretenir(_kitsCue);
  }
  AudioEngine::HandOver suite;
  const uint8_t ns = _changerDeSlot(c, releaseSortant, suite);
  const uint8_t autre = ns ^ 1;
  const uint8_t etatAutre = AudioEngine::etatSlot(autre);
  /* 1. LES SCRIPTS .nms d'abord : ils transforment le MIDI, donc ils doivent
   *    etre en place avant que la moindre note n'arrive.
   *
   *    UNE CUE EN PORTE PLUSIEURS, un par maillon de la chaine, separes par des
   *    virgules — la position DIT le maillon, et une position vide le libere.
   *    Elle n'en portait qu'UN, charge dans l'emplacement 0 par le defaut de
   *    `chargerScriptNomme` : une composition a plusieurs pistes map jouait donc
   *    dans le navigateur et pas sur la carte, et la cue ecrasait au passage le
   *    premier maillon de la chaine — celui qui est cense tourner tout le temps.
   *
   *    Les maillons qu'aucun script n'occupe sont VIDES, pas laisses tels
   *    quels : sinon le script de la cue precedente continuerait de transformer
   *    les evenements, exactement le comportement fantome corrige ailleurs. */
  {
    const uint8_t n = g_midiRouter.nEmplacements();
    /* LES MAILLONS DE LA ZONE MAIN SONT HORS DE PORTEE D'UNE CUE. Ils tournent
     * tout le temps, quelle que soit la cue — donc ni chargement ni vidage ici.
     * Les positions de la liste restent ABSOLUES : ce qu'une cue ecrit pour un
     * maillon permanent est simplement ignore, et le format ne depend pas de la
     * frontiere. */
    const uint8_t perm = g_midiRouter.nMaillonsPermanents();
    int debut = 0;
    for (uint8_t e = 0; e < n; e++) {
      String nom;
      if (debut >= 0 && debut <= (int)c.script.length()) {
        const int virgule = c.script.indexOf(',', debut);
        nom   = (virgule < 0) ? c.script.substring(debut) : c.script.substring(debut, virgule);
        debut = (virgule < 0) ? -1 : virgule + 1;
      }
      nom.trim();
      if (e < perm) continue;          // zone MAIN : la cue passe son chemin
      g_midiRouter.chargerScriptNomme(nom.c_str(), false, e);
    }
    /* THE GROUP OF EVERY LINK (§221), by position like the scripts, MAIN included: a link's
     * notes go to its group's instruments only. Absent: every link in group 0. `i` (§280): a
     * link of the INPUT zone — walked once before the groups, its output to every group. */
    uint8_t groupes[MidiRouter::PLAFOND_SCRIPTS_MAP] = {0};
    const String sgrp = _valeurDe(c.params, "sgrp");
    uint8_t ng = 0;
    for (int d = 0; d < (int)sgrp.length() && ng < MidiRouter::PLAFOND_SCRIPTS_MAP;) {
      const int v = sgrp.indexOf(',', d);
      String jeton = sgrp.substring(d, v < 0 ? sgrp.length() : v); jeton.trim();
      groupes[ng++] = (jeton == "i") ? AudioEngine::GROUP_INPUT
                                     : (uint8_t)constrain(jeton.toInt(), 0, AudioEngine::GROUP_MAX);
      if (v < 0) break;
      d = v + 1;
    }
    g_midiRouter.setLinkGroups(groupes, ng);
  }
  if (c.paramsScript.length()) g_midiRouter.setParamsScript(c.paramsScript);

  /* 2 bis. L'ECHANTILLON. `engine = -2` veut dire « lecteur d'echantillons » —
   * l'equivalent embarque de play-sf. Le fichier voyage dans les params, sous
   * `sample=<nom>` : pas de champ nouveau dans la ligne de cue, et le nom est
   * celui de storage (le panier de la carte), pas le chemin du poste.
   *
   * C'ETAIT LE MAILLON MANQUANT. Le lecteur existait et marchait ; rien ne lui
   * disait quoi jouer depuis une composition. Un bloc play-sf laissait donc la
   * carte sur son moteur precedent, et une note y sonnait en SINUS — constate
   * par l'utilisateur, « j'entends un sinus quand je joue trig wav ». */
  if (c.engine == -2) {
    /* PLUSIEURS SONS A LA FOIS. Une cue peut porter DEUX pistes instrument avec
     * deux sons — c'etait impossible : le magasin ne tenait qu'un echantillon et
     * le lecteur n'avait qu'une voix. Les deux sont leves (SampleStore.h,
     * AudioEngine.h).
     *
     * FORMAT : les valeurs multiples sont separees par des VIRGULES, et la
     * POSITION fait la correspondance — exactement comme la chaine de scripts
     * d'une cue. « sample=a.wav,b.wav ; loop=1,0 » lance a.wav en boucle et
     * b.wav en coup unique. Une liste `loop` plus courte que `sample` complete
     * avec sa derniere valeur : ecrire « loop=0 » une fois vaut pour tous.
     * `bloc=` porte l'identifiant du bloc de chaque son (MESURES §165), sans
     * completion : c'est par lui que le volume retrouve une voix qui joue. */
    String noms, boucles, gains, blocs, cheminSfz, blocSfz, gainSfz;
    /* §210: the channels of the keyboard and of the kit, and the synth voice. */
    String canalClavier, canalSfz, synth, synthBloc, synthCanal, synthGain;
    /* The audio input (AudioIn.h): its block, its gain, its side. */
    String ainBloc, ainGain, ainSrc;
    /* Module instruments (`inst=`, §378): they play only once the audio runs (§404). */
    bool instruments = false;
    /* §214: the synth voice's options — two voices taking turns, the velocity gain. */
    uint8_t synthPoly = 1;
    bool    synthVelo = false;
    AudioEngine::Params synthParams = AudioEngine::params();
    bool synthParamsVus = false;
    bool surCue = true;      // defaut : le comportement d'origine de play-sf
    uint8_t polyClavier = AudioEngine::KEYBOARD_POLY_DEFAULT;   // the keyboard's polyphony (§219)
    String polysSfz;                                            // each kit's, 0 = every voice (§220)
    int debut = 0;
    while (debut < (int)c.params.length()) {
      int fin = c.params.indexOf(';', debut);
      if (fin < 0) fin = c.params.length();
      String kv = c.params.substring(debut, fin);
      const int eq = kv.indexOf('=');
      if (eq > 0) {
        String cle = kv.substring(0, eq); cle.trim();
        if      (cle == "sample") { noms = kv.substring(eq + 1); noms.trim(); }
        else if (cle == "loop")   { boucles = kv.substring(eq + 1); boucles.trim(); }
        else if (cle == "gain")   { gains   = kv.substring(eq + 1); gains.trim(); }
        else if (cle == "bloc")   { blocs   = kv.substring(eq + 1); blocs.trim(); }
        else if (cle == "sfz")    { cheminSfz = kv.substring(eq + 1); cheminSfz.trim(); }
        else if (cle == "sfzbloc") { blocSfz = kv.substring(eq + 1); blocSfz.trim(); }
        else if (cle == "sfzgain") { gainSfz = kv.substring(eq + 1); gainSfz.trim(); }
        else if (cle == "sfzch")   { canalSfz = kv.substring(eq + 1); canalSfz.trim(); }
        else if (cle == "sfzpoly") { polysSfz = kv.substring(eq + 1); polysSfz.trim(); }     // §220
        else if (cle == "keych")   { canalClavier = kv.substring(eq + 1); canalClavier.trim(); }
        else if (cle == "keypoly") polyClavier = (uint8_t)kv.substring(eq + 1).toInt();      // §219
        else if (cle == "synth")     { synth = kv.substring(eq + 1); synth.trim(); }
        else if (cle == "synthbloc") { synthBloc = kv.substring(eq + 1); synthBloc.trim(); }
        else if (cle == "synthch")   { synthCanal = kv.substring(eq + 1); synthCanal.trim(); }
        else if (cle == "synthgain") { synthGain = kv.substring(eq + 1); synthGain.trim(); }
        else if (cle == "synthpoly") synthPoly = (uint8_t)kv.substring(eq + 1).toInt();     // §214
        else if (cle == "synthvelo") synthVelo = kv.substring(eq + 1).toInt() != 0;         // §214
        else if (cle == "inst")    { String v = kv.substring(eq + 1); v.trim(); instruments = v.length() > 0; }
        else if (cle == "ain")     { ainBloc = kv.substring(eq + 1); ainBloc.trim(); }
        else if (cle == "aingain") { ainGain = kv.substring(eq + 1); ainGain.trim(); }
        else if (cle == "ainsrc")  { ainSrc  = kv.substring(eq + 1); ainSrc.trim(); }
        else if (cle == "harmonics" || cle == "timbre" || cle == "morph" || cle == "decay"
                 || cle == "lpg_colour" || cle == "drone") {
          const float v = kv.substring(eq + 1).toFloat();
          if      (cle == "harmonics")  synthParams.harmonics = v;
          else if (cle == "timbre")     synthParams.timbre    = v;
          else if (cle == "morph")      synthParams.morph     = v;
          else if (cle == "decay")      synthParams.decay     = v;
          else if (cle == "lpg_colour") synthParams.lpgColour = v;
          else                          synthParams.drone     = v;
          synthParamsVus = true;
        }
        else if (cle == "oncue")  surCue = (kv.substring(eq + 1).toFloat() >= 0.5f);
        else if (cle == "volume") AudioEngine::setVolume(kv.substring(eq + 1).toFloat());
      }
      debut = fin + 1;
    }

    /* CE QUE LA CUE PRECEDENTE TENAIT n'est plus coupe ici (§211-212) : elle joue dans SON
     * emplacement, dans son Release, ou se tait en 10 ms (_changerDeSlot). Cette cue arme le
     * sien — ns —, ou les reglages ci-dessous (clavier, canaux) s'appliquent. */
    AudioEngine::fixerDeclenchementSurCue(surCue);
    /* LES PLAY LIST de la cue : `liste=…` et ses champs (AudioEngine.h). */
    const bool listes = _valeurDe(c.params, "liste").length() > 0;
    uint8_t canauxKits[AudioEngine::KITS_PER_SLOT];             // each kit's, by position (§234)
    for (uint8_t i = 0; i < AudioEngine::KITS_PER_SLOT; i++) canauxKits[i] = (uint8_t)_field(canalSfz, i).toInt();
    AudioEngine::fixerCanaux((uint8_t)canalClavier.toInt(), canauxKits);
    AudioEngine::setKeyboardPoly(polyClavier);
    /* THE AUDIO INPUT of the cue (AudioIn.h): a block plays it, or none (0). Without the input
     * open (the option off, or not the AMYboard) it is armed all the same and adds nothing. */
    AudioEngine::setSlotInput(ns, (uint32_t)ainBloc.toInt(), ainGain.length() ? ainGain.toFloat() : 1.0f,
                              (uint8_t)ainSrc.toInt());
    if (ainBloc.length() && !AudioIn::present())
      Serial.println("[cues] entree audio nommee, mais l'entree n'est pas ouverte (option, ou carte sans entree)");
    /* (The group of every instrument block, and the effects: posted with the slot, before it
     * arrived — _routerSlot, §238.) */

    /* THE SYNTH VOICE OF THE CUE (§210): beside the sampler, no longer instead of
     * it. A cue without `synth=` silences the voice (its state stays in PSRAM).
     * Before the sampler: a cue with only a synth arms the reader too
     * (lecteurPret). */
    {
      String raison;
      if (synth.length()) {
        /* The slot's voices: the leaving cue's if it is the same block (handed over at the
         * switch, they go on — §238); else a free one — or the leaving cue's SECOND voice, which
         * it gives up (§212, §214). */
        const uint32_t bs = (uint32_t)synthBloc.toInt();
        int8_t v1 = -1, v2 = -1;
        if (suite.synth) {
          v1 = AudioEngine::synthDuSlot(ns);
          v2 = AudioEngine::synth2DuSlot(ns);
        } else {
          const int8_t a2 = AudioEngine::synth2DuSlot(autre);
          v1 = AudioEngine::voixSynthLibre();
          if (v1 < 0 && a2 >= 0) { v1 = a2; AudioEngine::fixerSynth2Slot(autre, -1); }
        }
        if (v1 >= 0) {
          AudioEngine::fixerSynthSlot(ns, v1);
          AudioEngine::fixerSynth2Slot(ns, v2);
          if (!SynthVoice::configure((uint8_t)v1, synth.toInt(), bs, (uint8_t)synthCanal.toInt(),
                                     synthGain.length() ? synthGain.toFloat() : 1.0f, raison))
            Serial.printf("[cues] synth voice refused: %s\n", raison.c_str());
          /* After configure: the voice's first allocation puts its patch to the defaults. */
          if (synthParamsVus) AudioEngine::setParams(synthParams);   // the slot's voices, now its own
          SynthVoice::setVelocityGain((uint8_t)v1, synthVelo);
          /* Two voices: the second a clone of the first — taken now if one is free, else when the
           * leaving cue lets its voice go (_servirReleases). A handed-over second voice is cloned
           * again: the engine or the parameters may have changed. */
          AudioEngine::fixerVoixVoulues(ns, synthPoly);
          if (v2 >= 0 && synthPoly >= 2) { String r; SynthVoice::clone((uint8_t)v1, (uint8_t)v2, r); }
          AudioEngine::ajusterVoix(ns);
        } else {
          Serial.println("[cues] synth voice refused: both voices are held");
        }
      }
    }

    if (!noms.length() && !listes && !cheminSfz.length() && !synth.length() && !ainBloc.length()
        && !instruments) {
      Serial.println("[cues] aucun echantillon nomme");
    } else {
      /* Armer le lecteur une fois — il ne charge rien, tout est deja en PSRAM.
       * Le premier nom sert d'echantillon par defaut au clavier ; une cue qui
       * n'a que des play list arme le lecteur sans clavier. */
      const String premier = _premierSon(noms);
      String raison;
      if (!AudioEngine::setSampler(premier.c_str(), raison))
        Serial.printf("[cues] lecteur non arme : %s\n", raison.c_str());

      int dn = 0, db = 0, dg = 0, dk = 0, rang = 0;
      bool  derniereBoucle = false;
      float dernierGain    = 1.0f;
      while (dn < (int)noms.length()) {
        int fn = noms.indexOf(',', dn); if (fn < 0) fn = noms.length();
        String nom = noms.substring(dn, fn); nom.trim();

        /* La boucle de MEME RANG, ou la derniere lue si la liste est plus
         * courte. Une seule valeur vaut donc pour tous les sons. */
        if (db < (int)boucles.length()) {
          int fb = boucles.indexOf(',', db); if (fb < 0) fb = boucles.length();
          derniereBoucle = (boucles.substring(db, fb).toFloat() >= 0.5f);
          db = fb + 1;
        }
        /* LE GAIN DE MEME RANG. Sans lui, deux sons a plein volume SATURENT :
         * mesure, nappe seule 22 503 et balayage seul 24 575, mais les deux
         * ensemble 32 768 — le plafond. Chaque voix porte donc le volume de SON
         * bloc, comme chaque piste a le sien dans le navigateur. Meme regle de
         * completion : une seule valeur vaut pour tous. */
        if (dg < (int)gains.length()) {
          int fg = gains.indexOf(',', dg); if (fg < 0) fg = gains.length();
          dernierGain = gains.substring(dg, fg).toFloat();
          dg = fg + 1;
        }

        /* LE BLOC DE MEME RANG : l'etiquette de la voix, par laquelle le volume
         * la retrouve pendant qu'elle joue (MESURES §165). Pas de completion :
         * un bloc par son, ou aucun (0). */
        uint32_t bloc = 0;
        if (dk < (int)blocs.length()) {
          int fk = blocs.indexOf(',', dk); if (fk < 0) fk = blocs.length();
          bloc = (uint32_t)blocs.substring(dk, fk).toInt();
          dk = fk + 1;
        }
        /* Le clavier joue le PREMIER son (setSampler ci-dessus) : il prend
         * aussi son bloc et son volume. */
        if (rang == 0) AudioEngine::fixerClavier(bloc, dernierGain);

        /* EN MODE CLAVIER on ne declenche pas : arriver sur la cue ARME et
         * attend la premiere touche — sinon le bloc partirait tout seul. */
        if (nom.length() && surCue) {
          if (!AudioEngine::declencherEchantillon(nom.c_str(), derniereBoucle, dernierGain,
                                                  0.0f, bloc, 1.0f, (int8_t)ns))
            Serial.printf("[cues] echantillon « %s » absent de storage\n", nom.c_str());
        }
        dn = fn + 1; rang++;
      }
      if (rang) Serial.printf("[cues] %d echantillon(s) %s\n", rang,
                              surCue ? "lances" : "armes pour le clavier");
    }
    /* Apres le lecteur : ses clips se cherchent dans le magasin qu'il a
       charge. Une cue sans liste les retire (une banque vide). */
    /* Its lists in its slot; those of the cue in its Release stay in theirs (§212). */
    AudioEngine::poserListes(c.params, (int8_t)ns,
                             etatAutre == AudioEngine::SLOT_SORTANT ? (int8_t)autre : (int8_t)-1);
    /* L'INSTRUMENT SFZ DE LA CUE (§207-208) : la cue DEPOSE son voeu et passe
       son chemin. La lecture du kit est le travail de la tache sd-card (environ
       une seconde par Mo : ni la boucle ni async_tcp n'attendent la SD), puis la
       tache audio l'adopte ; en attendant, l'ancien instrument garde le clavier.
       Une cue sans sfz= tait celui qui jouait. Puis l'entretien : un instrument
       qu'AUCUNE cue ne nomme plus se decharge (decision du 6 octobre). */
    /* TWO KITS AT MOST (§234), by position in sfz=, sfzbloc=, sfzgain=, sfzch=, sfzpoly=. Each its
     * engine: the leaving cue's if it plays the same kit for the same block (handed over at the
     * switch with its ringing voices, §238), else one no slot holds (§212). Which block asked for
     * the kit, and its fader: a cue without them leaves the kit at unity. A third is left out (the
     * app says so). */
    for (uint8_t i = 0; i < AudioEngine::KITS_PER_SLOT; i++) {
      const String chemin = _field(cheminSfz, i);
      if (!chemin.length()) continue;
      const uint32_t bk = (uint32_t)_field(blocSfz, i).toInt();
      const int8_t k = (suite.kit[i] >= 0) ? suite.kit[i] : AudioEngine::moteurKitLibre();
      if (k < 0) { Serial.printf("[cues] sfz %s: no engine left\n", chemin.c_str()); continue; }
      AudioEngine::fixerKitSlot(ns, i, k);
      const String gain = _field(gainSfz, i);
      SfzStore::fixerBloc((uint8_t)k, bk, gain.length() ? gain.toFloat() : 1.0f);
      SfzStore::setMaxVoices((uint8_t)k, (uint8_t)_field(polysSfz, i).toInt());
      String raisonSfz;
      if (!SfzStore::proposer((uint8_t)k, chemin.c_str(), raisonSfz))
        Serial.printf("[cues] sfz refuse : %s\n", raisonSfz.c_str());
    }
    if (_field(cheminSfz, AudioEngine::KITS_PER_SLOT).length())
      Serial.printf("[cues] more than %u kits in the cue: the others are left out\n",
                    (unsigned)AudioEngine::KITS_PER_SLOT);
    /* PAS de `return` : la ligne de journal en fin de fonction vaut pour toutes
     * les cues, et la brancher ici la ferait disparaitre pour celles-ci. Le
     * bloc suivant ne peut pas se declencher — -2 n'est pas >= 0. */
  }

  /* Et une cue qui ne parle plus d'echantillon du tout (engine != -2) arrete
   * celui qui tournait : quitter la cue coupe le son, comme le `dispose()` du
   * BufferSource cote navigateur. */
  if (c.engine != -2) {
    /* A cue without sound: its slot stays empty — what played falls in its Release in its own,
     * or was cut (_changerDeSlot, §211-212). Its lists, there, stay playable. */
    AudioEngine::poserListes(String(), (int8_t)ns,
                             etatAutre == AudioEngine::SLOT_SORTANT ? (int8_t)autre : (int8_t)-1);
  }

  /* "PRELOAD" (a playlist block's option), on EVERY cue — a silent cue prepares the next
   * one too. The NEXT cue — the one GO would play, the first after the last if the list
   * loops — gets the heads of its marked lists read ahead. We do not know where the user
   * will go (jumps are free): it is an OPTION, per block, for linear compositions. The
   * budget bounds it (SdStream.h); if we jump elsewhere, these heads evict themselves. */
  {
    const int n = nombre();
    const int nextIndex = (n <= 0) ? -1 : ((_index + 1 < n) ? _index + 1 : (_boucle ? 0 : -1));
    /* ALWAYS called: a next cue that wants none CLEARS the previous preload. */
    Cue next;
    if (nextIndex >= 0 && nextIndex != _index && lire(nextIndex, next) && next.engine == -2)
      AudioEngine::preloadLists(next.params);
    else
      AudioEngine::preloadLists(String());
  }

  // 2. L'audio, s'il y en a. Une carte sans moteur audio ecrit engine = -1 et
  //    ne paye rien de tout ceci.
  if (c.engine >= 0) {
    AudioEngine::setEngine(c.engine);
    if (c.params.length()) {
      AudioEngine::Params p = AudioEngine::params();
      /* Le VOLUME voyage dans la meme chaine de parametres mais ne vit pas dans
       * `Params` : c'est un gain de SORTIE, pas un reglage de Plaits. On le
       * retient a part, et on ne l'applique que s'il etait present — une cue
       * qui n'en parle pas ne doit pas remettre le gain a une valeur par
       * defaut, elle doit laisser celui d'avant. */
      float volumeCue = -1.f;
      int debut = 0;
      while (debut < (int)c.params.length()) {
        int fin = c.params.indexOf(';', debut);
        if (fin < 0) fin = c.params.length();
        String kv = c.params.substring(debut, fin);
        const int eq = kv.indexOf('=');
        if (eq > 0) {
          String cle = kv.substring(0, eq);       cle.trim();
          const float v = kv.substring(eq + 1).toFloat();
          if      (cle == "harmonics")  p.harmonics = v;
          else if (cle == "timbre")     p.timbre    = v;
          else if (cle == "morph")      p.morph     = v;
          else if (cle == "decay")      p.decay     = v;
          else if (cle == "lpg_colour") p.lpgColour = v;
          else if (cle == "volume")     volumeCue   = v;
        }
        debut = fin + 1;
      }
      AudioEngine::setParams(p);
      if (volumeCue >= 0.f) AudioEngine::setVolume(volumeCue);
    }
  }
  /* THE CURVES AT t = 0 (§274), once the cue's voices, kits and effects are there: they began at
   * the cue's own values until the loop's first tick, 20 ms later. */
  if (_dureeCourbes > 0.0f) _appliquerAutomation(_courbes, _nCourbes, AudioEngine::slotCourant(), 0.0f, true);
  /* The leaving slot is the one that played, now in its Release; cut, it has no curves to follow. */
  if (_nSortantes && AudioEngine::etatSlot((uint8_t)_slotSortantes) != AudioEngine::SLOT_SORTANT) _nSortantes = 0;
  Serial.printf("[cues] %d « %s » duree=%.1fs script=%s engine=%d\n",
                _index, c.nom.c_str(), c.duree,
                c.script.length() ? c.script.c_str() : "(aucun)", c.engine);
}

}  // namespace

namespace {

/* ── LA LISTE EN PSRAM (MESURES §157) ──────────────────────────────────────
 * Elle ne vivait que dans storage, relue a chaque changement de cue — par budget :
 * le tas INTERNE ne pouvait pas la porter. La PSRAM, si (8 Mo, §152). Lue de la
 * memoire a chaque GO, ecrite en flash au premier silence (Differe) : cinq
 * reecritures de cues.txt pendant le jeu avaient coute un bloc audio de 26 ms. */
SemaphoreHandle_t _verrouTexte = nullptr;
std::shared_ptr<char> _texte;
size_t _octets = 0;
/* LE COMPTE DES CUES, GARDE (§181). nombre() parcourait toute la liste — une
 * String par ligne — et il est appele a chaque GO, et desormais a chaque
 * annonce de l'etat du transport. Garde par generation du texte : une liste
 * adoptee pendant un comptage ne laisse jamais un compte perime. */
uint32_t _generationTexte = 0;
uint32_t _generationCompte = 0;
int      _compte = -1;

std::shared_ptr<char> _texteCourant(size_t& n, uint32_t* generation = nullptr) {
  if (!_verrouTexte) { n = 0; return nullptr; }
  xSemaphoreTake(_verrouTexte, portMAX_DELAY);
  auto t = _texte;
  n = _octets;
  if (generation) *generation = _generationTexte;
  xSemaphoreGive(_verrouTexte);
  return t;
}
void _adopterTexte(std::shared_ptr<char> t, size_t n) {
  xSemaphoreTake(_verrouTexte, portMAX_DELAY);
  _texte = t;
  _octets = n;
  _generationTexte++;
  xSemaphoreGive(_verrouTexte);
}
std::shared_ptr<char> _tamponPsram(size_t n) {
  char* p = (char*)heap_caps_malloc(n ? n : 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!p) return nullptr;
  return std::shared_ptr<char>(p, [](char* q) { heap_caps_free(q); });
}

// Chaque ligne du texte ; `f` rend false pour s'arreter.
template <typename F>
void _pourChaqueLigne(const char* d, size_t n, F f) {
  size_t i = 0;
  while (i < n) {
    size_t j = i;
    while (j < n && d[j] != '\n') j++;
    String l;
    l.concat(d + i, (unsigned)(j - i));
    if (!f(l)) return;
    i = j + 1;
  }
}

}  // namespace

/* « la liste boucle », lue dans options.txt de la composition ouverte
 * (« boucle=1 ») — absent : elle s'arrete a la derniere cue. */
static void _annoncer();          // plus bas : l'etat du transport, a qui l'ecoute

static bool _boucleDeLaComposition() {
  const String fichier = Repertoire::chemin(Repertoire::OPTIONS);
  std::shared_ptr<char> t; size_t n = 0;
  if (!fichier.length() || !Differe::lire(fichier.c_str(), t, n)) return false;
  String texte;
  texte.concat(t.get(), (unsigned)n);
  return texte.indexOf("boucle=1") >= 0;
}

/* La liste de la composition ouverte, en PSRAM : ce qui attend le silence
 * d'abord, la flash sinon. Aucune composition, ou pas de liste : vide. */
static void _lireLaListe() {
  std::shared_ptr<char> t; size_t n = 0;
  const String fichier = Repertoire::chemin(Repertoire::CUES);
  if (!fichier.length() || !Differe::lire(fichier.c_str(), t, n)) { t = _tamponPsram(0); n = 0; }
  if (t) _adopterTexte(t, n);
}

bool monter() {
  if (_monte) return true;
  if (!LittleFS.begin(true, BASE, 10, PARTITION)) return false;
  if (!_verrouTexte) _verrouTexte = xSemaphoreCreateMutex();
  _lireLaListe();                 // une fois, en PSRAM
  _monte = true;
  return true;
}

void recharger() {
  if (!monter()) return;
  _lireLaListe();
  const bool b = _boucleDeLaComposition();
  VerrouSeq verrou;
  _boucle = b;
  _index = 0;
  _enPause = false;
  _lecture = false;
  _dureeCourante = 0.0f;
  _oublierCourbes();
  _annoncer();
}

int nombre() {
  if (!monter()) return 0;
  size_t n = 0;
  uint32_t g = 0;
  auto t = _texteCourant(n, &g);
  if (!t) return 0;
  xSemaphoreTake(_verrouTexte, portMAX_DELAY);
  const int garde = (_compte >= 0 && _generationCompte == g) ? _compte : -1;
  xSemaphoreGive(_verrouTexte);
  if (garde >= 0) return garde;
  int k = 0;
  _pourChaqueLigne(t.get(), n, [&](const String& l) { if (_ligneUtile(l)) k++; return true; });
  xSemaphoreTake(_verrouTexte, portMAX_DELAY);
  if (g == _generationTexte) { _compte = k; _generationCompte = g; }
  xSemaphoreGive(_verrouTexte);
  return k;
}

bool lire(int index, Cue& sortie) {
  if (index < 0 || !monter()) return false;
  size_t n = 0;
  auto t = _texteCourant(n);
  if (!t) return false;
  int k = 0;
  bool trouve = false;
  _pourChaqueLigne(t.get(), n, [&](const String& l) {
    if (!_ligneUtile(l)) return true;
    if (k++ != index) return true;
    sortie.nom    = _champ(l, 0);
    sortie.duree  = _champ(l, 1).toFloat();
    sortie.script = _champ(l, 2);
    const String e = _champ(l, 3);
    sortie.engine = e.length() ? e.toInt() : -1;
    sortie.params = _champ(l, 4);
    sortie.paramsScript = _champ(l, 5);
    sortie.env          = _champ(l, 6);   // absent sur une cue sans automation
    trouve = true;
    return false;
  });
  return trouve;
}

int moteurEmploye(String& son) {
  son = "";
  if (!monter()) return -1;
  size_t n = 0;
  auto t = _texteCourant(n);
  if (!t) return -1;
  int moteur = -1;
  _pourChaqueLigne(t.get(), n, [&](const String& l) {
    if (!_ligneUtile(l)) return true;
    const String e = _champ(l, 3);
    const int m = e.length() ? e.toInt() : -1;
    if (m >= 0) { moteur = m; return false; }
    if (m != -2) return true;
    const String params = _champ(l, 4);
    const String premier = _premierSon(_valeurDe(params, "sample"));
    /* Un son de play-sf, une play list (§196) ou un instrument SFZ (§207) —
       sans clavier pour le sfz : son vide. */
    /* Or an instrument of its own: a synth voice, module instruments (§404) — without them a
       composition of instruments only started bare after a restart, and played mute. */
    if (!premier.length() && !_valeurDe(params, "liste").length()
        && !_valeurDe(params, "sfz").length() && !_valeurDe(params, "synth").length()
        && !_valeurDe(params, "inst").length())
      return true;                               // un bloc sans son : la suivante
    son = premier;
    moteur = -2;
    return false;
  });
  return moteur;
}

bool ecrireTout(const String& contenuTexte) {
  if (!monter()) return false;
  const size_t n = contenuTexte.length();
  auto t = _tamponPsram(n);
  if (!t) return false;
  if (n) memcpy(t.get(), contenuTexte.c_str(), n);
  /* Une liste va dans une composition : sur un repertoire vide, la premiere
   * se cree (MESURES §186). */
  String raison;
  if (!Repertoire::assurerOuverte("", raison)) {
    Serial.printf("[cues] liste refusee : %s\n", raison.c_str());
    return false;
  }
  // Rendue tout de suite ; en flash au premier silence.
  if (!Differe::poserFichier(Repertoire::chemin(Repertoire::CUES).c_str(), t, n)) return false;
  _adopterTexte(t, n);
  /* UNE LISTE PLUS COURTE NE LAISSE PAS LA TETE DEHORS. L'index memorise
   * pouvait depasser la nouvelle fin — installer une composition plus courte
   * laissait alors le transport bloque : `demarrer()` ne trouvait plus sa cue et
   * abandonnait, porte de silence fermee, pendant qu'un `goto` declenchait des
   * sons dans le vide. Trouve par le banc play-sf (MESURES §136). */
  const int total = nombre();
  {
    VerrouSeq verrou;
    if (_index >= total) _index = (total > 0) ? total - 1 : 0;
    /* THE RELEASE OF THE CUE THAT PLAYS, as the new list says it (§239). Kept when the cue
     * arrived, it ignored an edit made while it played: a Release set on the cue being played
     * only counted once that cue was played again, and the next GO still cut it in 10 ms. */
    Cue c;
    if ((_lecture || _enPause) && lire(_index, c)) {
      _releaseSortant = _valeurDe(c.params, "crelease").toFloat() / 1000.0f;
      /* Its blocks' Sustain and Release too (§272): what the slot already holds. */
      AudioEngine::BlockEnvSpec envs[AudioEngine::BLOCK_ENVS];
      const uint8_t n = _blockEnvs(c, envs);
      if (n) AudioEngine::retargetBlockEnvs(envs, n);
      /* And their pans (§391), gliding from where they are. */
      const int8_t sc = AudioEngine::slotCourant();
      if (sc >= 0) AudioEngine::armBlockPans((uint8_t)sc, _valeurDe(c.params, "pan"));
    }
  }
  Serial.printf("[cues] liste recue : %u o, %d cues (flash au premier silence)\n", (unsigned)n, total);
  annoncerEtat();                 // le compte et la cue suivante ont pu changer (§181)
  return true;
}

String contenu() {
  if (!monter()) return String("");
  size_t n = 0;
  auto t = _texteCourant(n);
  String out;
  if (t && n) out.concat(t.get(), (unsigned)n);
  return out;
}

/* ── LA CARTE ANNONCE SON TRANSPORT ────────────────────────────────────────
 *
 * UN SEUL SEQUENCEUR, et il est ici. L'app n'en tient plus : elle envoie des
 * instructions (play, stop, go, goto) et REFLETE ce que la carte lui dit. C'est
 * la regle du projet — « tout s'execute sur la carte ; le navigateur ne fait que
 * preparer » — appliquee au transport, ou elle ne l'etait pas : le navigateur
 * avait son propre tick, decidait des changements de cue, et poussait ensuite le
 * contenu. Deux sequenceurs pour une composition.
 *
 * ON POUSSE UN EVENEMENT, ON NE SE FAIT PAS SONDER. Sonder est precisement ce
 * qui fait giguer la carte (MESURES §82 : ce qui coute, c'est le nombre de
 * paquets recus). Un changement de cue est rare ; entre deux, l'app interpole
 * sa barre de progression — elle connait la duree — et se resynchronise a
 * chaque annonce.
 *
 * Appele sous le verrou du sequenceur, depuis la boucle ou le serveur web :
 * `nidmi_ws_pousser` ne fait qu'empiler dans une file, loopTask envoie. */
/* ── The measured cue: its parameters, its count ─────────────────────────── */
static void _readMeter(const Cue& c) {
  Meter m;
  const int   bars = _valeurDe(c.params, "bars").toInt();
  const float bpm  = _valeurDe(c.params, "bpm").toFloat();
  const String sig = _valeurDe(c.params, "sig");
  const int slash  = sig.indexOf('/');
  const int num = slash > 0 ? sig.substring(0, slash).toInt() : 0;
  const int den = slash > 0 ? sig.substring(slash + 1).toInt() : 0;
  if (bars > 0 && bars <= 9999 && num > 0 && num <= 64 && den > 0 && den <= 64 && bpm >= 5.0f && bpm <= 2000.0f) {
    m.on = true; m.bars = (uint16_t)bars; m.num = (uint8_t)num; m.den = (uint8_t)den;
    m.beatUs = 60000000.0 / (double)bpm;
    const String end = _valeurDe(c.params, "barend"), goat = _valeurDe(c.params, "goat");
    m.end  = (end == "follow") ? 1 : (end == "loop") ? 2 : 0;
    m.goAt = (goat == "bar") ? 1 : (goat == "turn") ? 2 : 0;
    m.clock = _valeurDe(c.params, "mclock").toInt() > 0;
    m.click = _valeurDe(c.params, "click").toInt() > 0;
  }
  _meter = m;
}
/* Microseconds since the first barline; frozen by a pause. */
static int64_t _meterElapsedUs() {
  if (!_meter.on) return 0;
  if (_enPause) return _meterPausedUs;
  return _lecture ? esp_timer_get_time() - _meterT0Us : 0;
}
/* A GO on the measured cue that plays: true when it is HELD for its barline. */
static bool _holdGo(int target) {
  if (!_lecture || !_meter.on || _meter.goAt == 0) return false;
  if (_goHeld >= 0) { _goHeld = -1; return false; }             // the second GO leaves at once
  const double el = (double)(esp_timer_get_time() - _meterT0Us);
  const double unit = _meter.beatUs * _meter.num * (_meter.goAt == 2 ? _meter.bars : 1);
  const double at = ceil(el / unit - 1e-6) * unit;
  if (at - el < 20000.0) return false;                          // on the barline
  _goHeld = target;
  _goAtUs = _meterT0Us + (int64_t)at;
  Serial.printf("[cues] GO tenu : la cue %d part a la barre, dans %.0f ms\n", target, (at - el) / 1000.0);
  return true;
}

static void _fillEtat(Etat& e) {
  const int n = nombre();
  e.lecture = _lecture; e.pause = _enPause; e.boucle = _boucle; e.auDemarrage = _auDemarrage;
  e.index = _index; e.nombre = n;
  e.suivante = (n <= 0) ? -1 : ((_index + 1 < n) ? _index + 1 : (_boucle ? 0 : -1));
  e.bpm = 0.0f; e.beatMs = 0.0f; e.bar = 0; e.beat = 0;
  if (_meter.on && (_lecture || _enPause)) {
    const int64_t beats = (int64_t)((double)_meterElapsedUs() / _meter.beatUs);
    int64_t bar = beats / _meter.num;
    if (_meter.end == 2) bar %= _meter.bars;
    else if (_meter.end == 1 && bar >= _meter.bars) bar = _meter.bars - 1;
    e.bar = (int)bar + 1; e.beat = (int)(beats % _meter.num) + 1;
    e.beatMs = (float)(_meter.beatUs / 1000.0);
    e.bpm = (float)(60000000.0 / _meter.beatUs * 4.0 / _meter.den);   // in quarter notes
  }
}

static void _annoncer() {
  const int n = nombre();
  /* L'ETAT POUR LE BUS (§181), TOUJOURS : un bouton lit r("sys.cue") qu'un
   * onglet ecoute ou non. */
  if (_rappelEtat) {
    Etat e;
    _fillEtat(e);
    _rappelEtat(e);
  }
  if (!nidmi_ws_quelqu_un_ecoute()) return;   // personne n'ecoute : rien a dire
  char trame[112];
  /* CINQ CHAMPS : le dernier dit GELEE. Ajoute en queue — l'app destructure,
   * une trame a quatre champs reste donc lisible par une app a jour.
   * SIX AND SEVEN (§329): a measured cue's seconds since its first barline, and the GO it holds. */
  snprintf(trame, sizeof trame, "NIDMI_CUE:%d\x1f%s\x1f%.2f\x1f%d\x1f%s\x1f%.3f\x1f%s",
           _index, _lecture ? "1" : "0", restantSec(), n,
           _enPause ? "1" : "0", (double)_meterElapsedUs() / 1000000.0, _goHeld >= 0 ? "1" : "0");
  nidmi_ws_pousser(trame);
}

bool aller(int index) {
  VerrouSeq verrou;
  Cue c;
  if (!lire(index, c)) return false;
  _index = index;
  /* The clock of the cue that played, for its curves in its Release (§274); paused, it stood still. */
  _debutAvantMs = _enPause ? millis() - _ecouleMs : _debutMs;
  _dureeAvant = _lecture ? _dureeCourbes : 0.0f;
  _dureeCourante = c.duree;
  _debutMs = millis();
  /* Its measure, if it has one: the first barline is now (§329). A held GO dies with the cue. */
  _readMeter(c);
  _meterT0Us = esp_timer_get_time();
  _beatSeen = -1; _clockSent = 0; _goHeld = -1;
  _enPause = false;          // changer de cue annule une pause en cours
  const uint32_t t0 = micros();
  _appliquer(c);
  Chronos::applicationCue.noter(micros() - t0);
  _annoncer();
  return true;
}

bool placeHead(int index) {
  VerrouSeq verrou;
  if (index < 0 || index >= nombre()) return false;
  _index = index;
  _enPause = false;
  _annoncer();
  return true;
}

void demarrer() {
  VerrouSeq verrou;
  /* REPRISE : on ne recharge pas la cue, on rend son temps. La recharger
   * relancerait son script (loadbang, etats remis a plat) et son moteur — une
   * reprise qui recommence n'est pas une reprise. */
  if (_enPause) {
    _enPause = false;
    _debutMs = millis() - _ecouleMs;
    _meterT0Us = esp_timer_get_time() - _meterPausedUs;   // the count goes on from where it froze
    _lecture = true;
    /* La porte est deja ouverte — la pause n'y touche plus. On la rouvre
     * quand meme : /api/audio/stop peut l'avoir fermee pendant la pause, et
     * une reprise muette serait le meme mensonge d'etat a l'envers. */
    AudioEngine::ouvrirSon();
    g_midiRouter.fixerTransport(true);
    _annoncer();
    Serial.println("[cues] reprise");
    return;
  }
  /* ON RAMENE LA TETE DANS LA LISTE plutot que d'abandonner. L'index vient de la
   * session precedente ou d'une composition plus longue : s'il depasse, la bonne
   * reponse est de jouer la premiere cue, pas de refuser de demarrer en silence. */
  const int total = nombre();
  if (total <= 0) { Serial.println("[cues] aucune cue a jouer"); return; }
  if (_index < 0 || _index >= total) {
    Serial.printf("[cues] index %d hors de la liste (%d cues) — ramene a 0\n", _index, total);
    _index = 0;
  }
  if (!aller(_index)) { Serial.println("[cues] cue illisible"); return; }
  _lecture = true;
  AudioEngine::ouvrirSon();     // PLAY ouvre la porte : c'est le transport qui decide
  /* ET L'HORLOGE DES SCRIPTS. Le sequenceur embarque et le transport de l'app
   * menent au meme drapeau : une carte headless ne doit pas avoir sa propre
   * idee de « en lecture ». */
  g_midiRouter.fixerTransport(true);
  _annoncer();
  Serial.println("[cues] lecture");
}

/* PAUSE : on gele le DEROULE TEMPOREL de la cue — son decompte, son automation
 * d'enveloppe, son enchainement, l'horloge de ses scripts — et RIEN D'AUTRE.
 *
 * LA PORTE DE SILENCE NE BOUGE PAS. C'est toute la difference entre pause et
 * arret, et la carte n'en faisait pas : elle appelait couperSon() ici, si bien
 * que « pause » etait un arret qui se souvenait de l'heure. Ce qui sonne
 * continue donc de sonner — une note tenue, un echantillon en cours, la sortie
 * continue de Plaits. La regle est celle du navigateur, ecrite depuis
 * longtemps : « la pause suspend le deroule temporel d'une case, pas le son ».
 *
 * L'HORLOGE DES SCRIPTS S'ARRETE, elle : un metro() est du temps qui passe.
 * Les DIFFERES, en revanche, continuent d'etre pompes par loopTask — ils ne
 * sont pas gates par le transport. C'est ce qu'il faut : le note-off d'un
 * makenote() parti avant la pause arrive quand meme, au lieu de laisser une
 * note coincee jusqu'a la reprise. Une pause ne fabrique pas de notes
 * fantomes.
 *
 * LE MIDI ENTRANT continue aussi d'etre traite — c'est du jeu live, il n'a
 * jamais dependu du transport. */
void pauser() {
  VerrouSeq verrou;
  if (!_lecture) return;
  _ecouleMs = millis() - _debutMs;
  _meterPausedUs = esp_timer_get_time() - _meterT0Us;
  _goHeld = -1;              // a GO held for a barline does not wait through a pause
  _enPause = true;
  _lecture = false;
  g_midiRouter.fixerTransport(false);
  _annoncer();
  Serial.printf("[cues] pause a %.2f s — le son continue\n", _ecouleMs / 1000.0f);
}

/* ARRET : lui ferme la porte. Depuis qu'il est le SEUL a la fermer, c'est ce
 * qui le distingue de la pause — pas une nuance de decompte. */
void arreter() {
  _datedTarget = -2;          // a dated GO dies with STOP
  VerrouSeq verrou;
  _enPause = false;          // un arret franc oublie la position gelee
  _lecture = false;
  _goHeld = -1;
  _releaseSortant = 0.0f;    // STOP fades out in 10 ms: the next PLAY releases nothing (§211)
  AudioEngine::couperSon();
  g_midiRouter.fixerTransport(false);   // idem : l'horloge des scripts s'arrete
  _annoncer();
  Serial.println("[cues] arret");
}

/* LA CUE SUIVANTE. Rend vrai si une cue a ete (re)appliquee. En fin de liste
 * (§181) : la premiere si la liste boucle ; sinon, un GO a la main ne fait
 * RIEN — il n'y a pas de suivante, et l'arret a son propre bouton —, et la fin
 * d'une derniere cue minutee ARRETE, comme toujours : la liste est jouee. */
static bool _avancer(bool aLaMain) {
  const int n = nombre();
  if (n <= 0) return false;
  int suiv = _index + 1;
  if (suiv >= n) {
    if (!_boucle) {
      Serial.println(aLaMain ? "[cues] fin de liste : pas de suivante" : "[cues] fin de liste");
      if (!aLaMain) arreter();
      return false;
    }
    suiv = 0;
    Serial.println("[cues] fin de liste : retour a la premiere (la liste boucle)");
  }
  aller(suiv);
  if (_lecture) AudioEngine::ouvrirSon();
  return true;
}

void suivant() {
  VerrouSeq verrou;
  /* A GO on a measured cue leaves at its barline when it asks for it (§329). */
  const int n = nombre();
  const int target = (n <= 0) ? -1 : ((_index + 1 < n) ? _index + 1 : (_boucle ? 0 : -1));
  if (target >= 0 && _holdGo(target)) { _annoncer(); return; }
  _avancer(/*aLaMain=*/true);
}

bool go(int index) {
  VerrouSeq verrou;
  if (index < 0 || index >= nombre()) return false;
  if (_holdGo(index)) { _annoncer(); return true; }
  return aller(index);
}

/* La cue precedente. A la premiere : la derniere si la liste boucle, rien sinon
 * — revenir « avant le debut » n'a pas de sens. */
void precedent() {
  VerrouSeq verrou;
  const int n = nombre();
  if (n <= 0) return;
  int prec = _index - 1;
  if (prec < 0) {
    if (!_boucle) return;
    prec = n - 1;
  }
  aller(prec);
  if (_lecture) AudioEngine::ouvrirSon();
}

/* A SLOT DRAINED (§212) — its Release over, a cut, STOP: the loop disarms what it armed there
 * (its synth voice, its kit, its effects, its scripts) and frees it. Never the audio task. */
static void _servirReleases() {
  for (uint8_t s = 0; s < AudioEngine::CUE_SLOTS; s++)
    if (AudioEngine::etatSlot(s) == AudioEngine::SLOT_VIDE) {
      _nettoyerSlot(s);
      /* The cue that plays asked for two voices and had one: the voice the leaving cue let go
       * becomes its second (§214). Not in _viderSlot: there, a cue is about to arrive. */
      const int8_t sc = AudioEngine::slotCourant();
      if (sc >= 0 && sc != (int8_t)s) AudioEngine::ajusterVoix((uint8_t)sc);
    }
}

/* The new cue's clocks start at the instant the one before was DUE, not when the loop saw it:
 * no lateness adds up from cue to cue (§172). */
static void _rebase(int64_t dueUs) {
  const int64_t late = esp_timer_get_time() - dueUs;
  _meterT0Us = dueUs;
  _debutMs = millis() - (uint32_t)(late / 1000);
}

/* THE MEASURED CUE, each turn of the loop (§329): its beats (the click, the bus), its MIDI clock,
 * the GO it holds, its last barline. */
static void _serveMeter() {
  const int64_t nowUs = esp_timer_get_time();
  const double el = (double)(nowUs - _meterT0Us);
  /* THE CLICK AND THE MIDI CLOCK FOLLOW THE GRID THAT RULES (PROPOSITION_HORLOGE.md §3): the
   * master's measured cue when the card follows one, otherwise this cue's own. The cue's own
   * structure — its bars, its last barline, a held GO — stays its own. A change of grid (the master
   * heard, or lost) starts the count where it is: no click, no burst of MIDI clock. */
  Beat::Grid g;
  if (!Beat::grid(nowUs, g)) { g.bar0Us = _meterT0Us; g.beatUs = _meter.beatUs; g.num = _meter.num; g.den = _meter.den; g.master = false; }
  static bool gridMaster = false;
  const double gel = (double)(nowUs - g.bar0Us);
  const int64_t beat = gel >= 0 ? (int64_t)(gel / g.beatUs) : -1;
  const double tickUs = g.beatUs * g.den / 96.0;                // 24 per quarter note
  if (g.master != gridMaster) {
    gridMaster = g.master; _beatSeen = beat;
    _clockSent = gel >= 0 ? (int64_t)(gel / tickUs) + 1 : 0;
    Serial.printf("[sync] le clic suit %s\n", g.master ? "le maitre" : "la cue de la carte");
  }
  if (beat >= 0 && beat != _beatSeen) {
    _beatSeen = beat;
    if (_meter.click) AudioEngine::click(beat % g.num == 0);
    if (_rappelEtat) { Etat e; _fillEtat(e); _rappelEtat(e); }
  }
  if (_meter.clock && gel >= 0) {
    const int64_t tick = (int64_t)(gel / tickUs);
    if (tick - _clockSent > 12) _clockSent = tick;              // the loop was held: no burst to catch up
    while (_clockSent <= tick) { g_midiRouter.sendClock(); _clockSent++; }
  }
  if (_goHeld >= 0 && nowUs >= _goAtUs) {
    const int target = _goHeld;
    const int64_t due = _goAtUs;
    _goHeld = -1;
    Chronos::retardCue.noter((uint32_t)(nowUs - due));
    if (aller(target)) {
      if (_lecture) AudioEngine::ouvrirSon();
      if (nowUs - due < 250000) _rebase(due);
    }
    return;
  }
  const double totalUs = _meter.beatUs * _meter.num * _meter.bars;
  if (_meter.end == 1 && el >= totalUs) {
    const int64_t due = _meterT0Us + (int64_t)totalUs;
    Chronos::retardCue.noter((uint32_t)(nowUs - due));
    const bool avance = _avancer(/*aLaMain=*/false);
    if (_lecture && avance && nowUs - due < 250000) _rebase(due);
  }
}

bool gotoAt(int index, bool play, int64_t dueLocalUs) {
  VerrouSeq verrou;
  if (index >= nombre() || index < -1) return false;
  _datedTarget = index; _datedPlay = play; _datedAtUs = dueLocalUs;
  return true;
}
static void _serveDated() {
  if (_datedTarget < -1) return;
  const int64_t nowUs = esp_timer_get_time();
  if (nowUs < _datedAtUs) return;
  const int target = _datedTarget; const bool play = _datedPlay; const int64_t due = _datedAtUs;
  _datedTarget = -2;
  const int64_t late = nowUs - due;
  Chronos::retardCue.noter((uint32_t)late);
  bool ok;
  if (target == -1) { suivant(); ok = _lecture; }
  else if (play && !_lecture) { ok = placeHead(target); if (ok) demarrer(); }
  else { ok = aller(target); if (ok && _lecture) AudioEngine::ouvrirSon(); }
  /* The count starts on the instant asked for, not when the loop saw it: every card the same. */
  if (ok && _lecture && late < 250000) _rebase(due);
  Serial.printf("[cues] GO date : %s, %lld us apres l'heure\n", target < 0 ? "cue suivante" : "cue choisie", (long long)late);
}
static void _publishGrid();
void boucle() {
  VerrouSeq verrou;
  _publishGrid();
  _serveDated();
  _servirReleases();
  /* The MIDI clock of a measured cue (§329): Start when one begins to play, Stop when none does
   * — a pause, a STOP, a cue that has none. From one clocked cue to the next it only changes pace. */
  {
    const bool want = _lecture && _meter.on && _meter.clock;
    if (want && !_clockRunning)      { g_midiRouter.sendStart(); _clockRunning = true; _clockSent = (int64_t)((double)(esp_timer_get_time() - _meterT0Us) / (_meter.beatUs * _meter.den / 96.0)); }
    else if (!want && _clockRunning) { g_midiRouter.sendStop();  _clockRunning = false; }
  }
  if (!_lecture) return;
  const uint32_t maintenant = millis();
  /* L'AUTOMATION, bridee a 50 Hz. `boucle()` tourne a chaque tour de
   * nidmi_loop — soit des milliers de fois par seconde. Appliquer a ce
   * rythme-la reecrirait le patch de Plaits pour rien : 20 ms suffisent
   * largement a l'oreille, et c'est deja plus fin que le tick du sequenceur du
   * navigateur.
   * THE LEAVING CUE'S CURVES (§274), on its clock, while its slot is in its Release — whatever the
   * cue that plays (an untimed one too). */
  if (_nSortantes && (maintenant - _dernierSortantesMs) >= 20) {
    _dernierSortantesMs = maintenant;
    if (AudioEngine::etatSlot((uint8_t)_slotSortantes) != AudioEngine::SLOT_SORTANT) _nSortantes = 0;
    else {
      const float t = (float)(maintenant - _debutSortantesMs) / (_dureeSortantes * 1000.0f);
      _appliquerAutomation(_sortantes, _nSortantes, _slotSortantes, t > 1.f ? 1.f : t, false);
    }
  }
  if (_nCourbes && _dureeCourbes > 0.0f && (maintenant - _dernierAppliqueMs) >= 20) {
    _dernierAppliqueMs = maintenant;
    const float t = (float)(maintenant - _debutMs) / (_dureeCourbes * 1000.0f);
    _appliquerAutomation(_courbes, _nCourbes, AudioEngine::slotCourant(), t < 0.f ? 0.f : (t > 1.f ? 1.f : t), false);
  }
  if (_meter.on) { _serveMeter(); return; }   // a measured cue counts its own bars
  if (_dureeCourante <= 0.0f) return;   // 0 = infinie, on attend un GO


  const uint32_t duree = (uint32_t)(_dureeCourante * 1000.0f);
  if ((maintenant - _debutMs) >= duree) {
    /* LE RETARD SUR L'ECHEANCE (§172) : ce que la boucle a mis a voir que la
     * cue etait finie. Il atteignait 0,5 s quand le serveur web l'affamait. */
    const uint32_t echeance = _debutMs + duree;
    const uint32_t retard = maintenant - echeance;
    Chronos::retardCue.noter(retard * 1000u);
    const bool avance = _avancer(/*aLaMain=*/false);
    /* SANS DERIVE : la cue suivante part de l'ECHEANCE, pas de l'instant ou la
     * boucle l'a vue — sinon chaque retard s'ajoutait aux suivants et une
     * liste minutee derivait. Au-dela d'un quart de seconde (la carte etait
     * arretee), on repart de maintenant : rattraper enchainerait des cues.
     * `avance` et non « l'index a change » : une liste d'UNE cue qui boucle
     * se rejoue sur elle-meme (§181). */
    if (_lecture && avance && retard < 250) _debutMs = echeance;
  }
}

bool  enLecture()   { VerrouSeq verrou; return _lecture; }
/* GELEE, ET PAS ARRETEE. Trois etats de transport, pas deux : sans ce drapeau
 * l'app deduisait la pause d'un decompte non nul — inference fausse pour une
 * cue infinie, qui ne decompte rien et paraissait donc arretee alors qu'elle
 * sonnait. La carte le DIT au lieu de le laisser deviner. */
bool  enPause()     { VerrouSeq verrou; return _enPause; }
int   indexCourant(){ VerrouSeq verrou; return _index; }
float elapsedSec() { VerrouSeq verrou; return (float)((double)_meterElapsedUs() / 1000000.0); }
bool  goHeld()     { VerrouSeq verrou; return _goHeld >= 0; }
namespace {
portMUX_TYPE _gridMux = portMUX_INITIALIZER_UNLOCKED;
struct GridSnap { bool on; int64_t t0; double beatUs; uint8_t num, den; } _gridSnap = { false, 0, 0.0, 4, 4 };
}
/* Under the sequencer's lock, each turn of boucle(). */
static void _publishGrid() {
  GridSnap g = { _lecture && !_enPause && _meter.on, _meterT0Us, _meter.beatUs, _meter.num, _meter.den };
  portENTER_CRITICAL(&_gridMux); _gridSnap = g; portEXIT_CRITICAL(&_gridMux);
}
bool meterGrid(int64_t& bar0Us, double& beatUs, uint8_t& num, uint8_t& den) {
  portENTER_CRITICAL(&_gridMux); const GridSnap g = _gridSnap; portEXIT_CRITICAL(&_gridMux);
  if (!g.on || g.beatUs <= 0.0) return false;
  bar0Us = g.t0; beatUs = g.beatUs; num = g.num; den = g.den;
  return true;
}
String meterJson() {
  VerrouSeq verrou;
  return String(",\"elapsed\":") + String((double)_meterElapsedUs() / 1000000.0, 3)
       + ",\"go_held\":" + (_goHeld >= 0 ? "true" : "false");
}
float restantSec() {
  VerrouSeq verrou;
  if (_meter.on) {                                 // measured: to its last barline, if it follows
    if (_meter.end != 1 || (!_lecture && !_enPause)) return 0.0f;
    const double reste = (_meter.beatUs * _meter.num * _meter.bars - (double)_meterElapsedUs()) / 1000000.0;
    return reste > 0 ? (float)reste : 0.0f;
  }
  if (_dureeCourante <= 0.0f) return 0.0f;         // cue infinie : rien a decompter
  /* EN PAUSE, LE DECOMPTE EXISTE ENCORE — il est gele. Rendre 0 faisait croire
   * a l'app que la cue etait finie, et sa barre de progression se vidait au
   * moment precis ou l'usager voulait la voir tenir. */
  if (!_lecture && !_enPause) return 0.0f;
  const uint32_t ecoule = _enPause ? _ecouleMs : (millis() - _debutMs);
  const float reste = _dureeCourante - (ecoule / 1000.0f);
  return reste > 0 ? reste : 0.0f;
}

// ── Options du transport (MESURES §181, §186) ────────────────────────────────
// Elles valent tout de suite ; la flash suit au silence (Differe, §157).
void fixerBoucle(bool oui) {
  {
    VerrouSeq verrou;
    if (_boucle == oui) return;
    _boucle = oui;
    _annoncer();
  }
  // La forme de la piece : dans SA composition (options.txt), pas dans la carte.
  String raison;
  if (Repertoire::assurerOuverte("", raison)) {
    const char* texte = oui ? "boucle=1\n" : "boucle=0\n";
    Differe::poserFichierCopie(Repertoire::chemin(Repertoire::OPTIONS).c_str(), texte, strlen(texte));
  }
  Serial.printf("[cues] la liste %s\n", oui ? "boucle" : "s'arrete a la derniere cue");
}
bool boucleActive() { VerrouSeq verrou; return _boucle; }

void fixerLectureAuDemarrage(bool oui) {
  {
    VerrouSeq verrou;
    if (_auDemarrage == oui) return;
    _auDemarrage = oui;
    _annoncer();
  }
  Differe::nvsOctet(NVS_OPTIONS, "auto", oui ? 1 : 0);
  Serial.printf("[cues] lecture au demarrage : %s\n", oui ? "oui" : "non");
}
bool lectureAuDemarrage() { VerrouSeq verrou; return _auDemarrage; }

void restaurerOptions() {
  bool a = false, ancienneBoucle = false;
  {
    Preferences p;
    if (p.begin(NVS_OPTIONS, true)) {           // jamais ecrites : les defauts
      a = p.getUChar("auto", 0) != 0;
      ancienneBoucle = p.isKey("boucle");
      p.end();
    }
  }
  /* « boucle » vivait ici jusqu'au §186 : la cle orpheline s'efface, au silence. */
  if (ancienneBoucle) Differe::nvsRetirer(NVS_OPTIONS, "boucle");
  monter();
  const bool b = _boucleDeLaComposition();
  VerrouSeq verrou;
  _boucle = b; _auDemarrage = a;
}

void surChangement(void (*rappel)(const Etat&)) { VerrouSeq verrou; _rappelEtat = rappel; }
void annoncerEtat() { VerrouSeq verrou; _annoncer(); }

void setVelocityGain(bool on) {
  VerrouSeq verrou;
  const int8_t sc = AudioEngine::slotCourant();
  if (sc < 0) return;
  for (const int8_t sv : {AudioEngine::synthDuSlot((uint8_t)sc), AudioEngine::synth2DuSlot((uint8_t)sc)})
    if (sv >= 0) SynthVoice::setVelocityGain((uint8_t)sv, on);
}

bool setBlockVoices(uint32_t bloc, int voices) {
  if (!bloc || voices < 1) return false;
  VerrouSeq verrou;
  const int8_t sc = AudioEngine::slotCourant();
  if (sc < 0) return false;
  bool found = false;
  if (AudioEngine::keyboardBlock() == bloc) { AudioEngine::setKeyboardPoly((uint8_t)voices); found = true; }
  for (uint8_t i = 0; i < AudioEngine::KITS_PER_SLOT; i++) {
    const int8_t kit = AudioEngine::kitDuSlot((uint8_t)sc, i);
    if (kit >= 0 && SfzStore::blocId((uint8_t)kit) == bloc) {
      SfzStore::setMaxVoices((uint8_t)kit, (uint8_t)(voices > 255 ? 255 : voices));
      found = true;
    }
  }
  const int8_t sv = AudioEngine::synthDuSlot((uint8_t)sc);
  if (sv >= 0 && SynthVoice::bloc((uint8_t)sv) == bloc) {
    AudioEngine::fixerVoixVoulues((uint8_t)sc, (uint8_t)(voices >= 2 ? 2 : 1));
    AudioEngine::ajusterVoix((uint8_t)sc);
    found = true;
  }
  return found;
}

}  // namespace Cues
