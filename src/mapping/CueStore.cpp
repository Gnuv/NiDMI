#include "CueStore.h"
#include "../sync/Beat.h"
#include "../sync/PulseCount.h"
#include "../config/Stockage.h"
#include "ScriptStore.h"
#include "../midi/MidiRouter.h"
#include "../Globals.h"
#include "../audio/AudioEngine.h"
#include "../osc/OSCManager.h"     // the dated OSC's delay (§527)
#include "../audio/SfzStore.h"
#include "../audio/SampleStore.h"
#include "../audio/Effects.h"      // the low-pass and the reverb (§210)
#include "../audio/Instruments.h"  // the instrument modules (§378)
#include "../audio/Constellations.h"
#include "../audio/AudioIn.h"      // the AMYboard's audio input (MESURES §348)
#include "../server/ServerCore.h"     // nidmi_ws_pousser : la carte ANNONCE son etat
#include "../config/EcrituresDifferees.h"
#include "Repertoire.h"
#include <LittleFS.h>
#include <memory>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "../audio/modules/External.h"   // the armed cue's externals (§431)
#include "../server/WebDebugConsole.h"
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
 * quarter notes). The count runs in the loop; the CLOCK and the CLICK do not (§524): MidiTask says them (servePulses),
 * at the MIDI's priority — applying a cue holds the loop for tens of ms, the tempo must not hear it. Right to 1 ms. */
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
int64_t  _beatSeen = -1;         // the last beat said (bus, announcement)
int      _goHeld = -1;           // the cue a held GO goes to; -1: none
int64_t  _goAtUs = 0;            // when it leaves
/* THE DATED GO (gotoAt, PROPOSITION_HORLOGE.md §6.4): the cue (-1: the next), whether it plays,
 * the instant in local µs. -2: none. */
int      _datedTarget = -2;
/* ── THE ARMED CUE (MESURES §431) ──────────────────────────────────────────────
 * The cue GO plays — and the one the card PREPARES while this one plays: its externals loaded, its
 * kits read, the heads of its play lists. By default the next in the list (the first after the last
 * if the list loops); a cue may name another (`next=N`, the app's option « Suivante »); a script
 * arms one (s("sys.armcue", N)), the app too (POST /api/cues/arm — clicking a cue in the list). GO
 * always plays it: what will play next is known, and ready, though the order needs not be linear.
 * A jump elsewhere (goto, sys.cue) still goes — it waits for what it needs (below). */
int      _armeCue = -1;          // the cue's own `next=` (an index), -1: the next in the list
int      _arme = -1;             // armed by hand or by a script since the cue arrived; -1: _armeCue
/* A JUMP THAT WAITS (§431): its cue names externals not loaded yet (a jump to a cue not armed). The
 * cue that plays goes on playing — no hole — until they are there, then the cross-fade starts as
 * always. Three seconds at most: past them it goes, said. */
int      _pending = -1;
uint32_t _pendingSinceMs = 0, _pendingSeq = 0;
constexpr uint32_t PENDING_MAX_MS = 3000;
/* For the externals (External::wanted), which never take the sequencer's lock. */
volatile int _prepared[3] = {-1, -1, -1};
bool     _datedPlay = false;
int64_t  _datedAtUs = 0, _datedSetUs = 0;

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

/* Each sound the params of a cue name: `sample=a,b` and the clips of `liste=a/b,c`. */
template <typename F>
void _eachSound(const String& params, F f) {
  for (const char* key : {"sample", "liste"}) {
    const String names = _valeurDe(params, key);
    int from = 0;
    for (int i = 0; i <= (int)names.length(); i++) {
      if (i < (int)names.length() && names[i] != ',' && names[i] != '/') continue;
      String name = names.substring(from, i); name.trim();
      if (name.length()) f(name);
      from = i + 1;
    }
  }
}
/* Can this cue play its sounds now? Yes, but for those just put in it, for the time of a reading. */
bool _soundsReady(const String& params) {
  bool ok = true;
  _eachSound(params, [&](const String& name) { ok = ok && SampleStore::ready(name.c_str()); });
  return ok;
}

/* ── AUTOMATION : LES COURBES DE LA CUE COURANTE ───────────────────────────
 * Reechantillonnees par l'app (voir CueStore.h), donc ici : un tableau de
 * nombres par parametre, et une interpolation lineaire sur la duree de la cue.
 * Borne, and in PSRAM (§271): the card's internal RAM is the scarce resource, and only the loop
 * reads them, every 20 ms. The output volume, then a block's: "gain@<block>" (a player's, a list's,
 * a kit's, a module's volume) and a module's parameter "lp_cutoff@<block>"… */
namespace {
  constexpr uint8_t kMaxCourbes = 12;
  constexpr uint8_t kMaxPoints  = 128;   // one every 0.25 s, the app sends 32 to 128 (§274)
  struct Courbe {
    char     param[32] = {0};           // the registry's 31 characters (§349): a longer name was dropped, unsaid
    uint32_t bloc = 0;                   // after "@": the block it drives, 0 = the card's own (volume)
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

  /* "lp_cutoff@12:0.1,0.2;volume:1.0,0.9" — analyse a l'ACTIVATION de la cue,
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
   * glide — a curve from 0 began with a burst at the cue's own gain. The output volume is the
   * cue that plays', never the leaving one's. */
  void _appliquerAutomation(const Courbe* courbes, uint8_t nCourbes, int8_t slot, float t, bool instant) {
    if (!nCourbes || slot < 0) return;
    for (uint8_t k = 0; k < nCourbes; k++) {
      const float v = _valeurA(courbes[k], t);
      const char* n = courbes[k].param;
      if (const uint32_t bl = courbes[k].bloc) {
        /* A block's (§271): its gain by the fader's living path, an effect's parameter — that
         * block's, in that slot. */
        if (!strcmp(n, "gain")) AudioEngine::fixerGainBloc(bl, v, slot, instant);
        else if (Effects::isParam(n)) Effects::setParam(n, v, (uint8_t)(1u << slot), 0, bl);
        else if (Constellations::isParam(n)) Constellations::setParam(n, v, (uint8_t)(1u << slot), 0, bl);
        else if (Instruments::isParam(n)) Instruments::setParam(n, v, (uint8_t)(1u << slot), 0, bl);   // §378
        continue;
      }
      if (!strcmp(n, "volume") && slot == AudioEngine::slotCourant()) AudioEngine::setVolume(v);
    }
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
static String _kitsCue;          // the kits kept: the cue's own, then the armed cue's (§431)
static String _kitsPropres;      // the cue's own: those it plays, then its sfzpre=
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
/* A cue's own next one: `next=N` (1 = the first), -1 none — the next in the list then. */
static int _nextOf(const Cue& c) {
  const String v = _valeurDe(c.params, "next");
  const int n = v.length() ? v.toInt() : 0;
  return (n >= 1 && n <= nombre()) ? n - 1 : -1;
}
static int _armedIndex() {
  const int n = nombre();
  if (n <= 0) return -1;
  const int a = _arme >= 0 ? _arme : _armeCue;
  if (a >= 0 && a < n) return a;
  return (_index + 1 < n) ? _index + 1 : (_boucle ? 0 : -1);
}
/* The kits a cue plays, those KITS_PER_SLOT a slot takes (§234). */
static String _kitsJoues(const Cue& c) {
  const String joues = _valeurDe(c.params, "sfz");
  String out;
  for (uint8_t i = 0; i < AudioEngine::KITS_PER_SLOT; i++) {
    const String k = _field(joues, i);
    if (k.length()) out += (out.length() ? "," : "") + k;
  }
  return out;
}
static void _tellKitPlan();   // below: it walks the whole list
static String _kitsAvecArmee() {
  String all = _kitsPropres;
  const int a = _armedIndex();
  Cue n;
  if (a >= 0 && a != _index && lire(a, n)) {
    const String k = _kitsJoues(n);
    if (k.length()) all += (all.length() ? "," : "") + k;
  }
  return all;
}
/* What the armed cue needs, prepared while this one plays — its externals (in the storage task), its
 * kits (in the SD card's), the heads of its play lists marked « Précharger ». Never waits. */
static bool _armedDue = false;     // a cue has just been applied: to do at the loop's next turn (§505)
static void _prepareArmed() {
  _armedDue = false;
  const int a = _armedIndex();
  _prepared[0] = _index; _prepared[1] = a; _prepared[2] = _pending;
  Modules::External::prepare();
  const String kits = _kitsAvecArmee();
  _tellKitPlan();
  if (kits != _kitsCue) {
    _kitsCue = kits;
    if (_kitsCue.length() || SfzStore::enMemoire()) SfzStore::entretenir(_kitsCue);
  }
  Cue next;
  /* ALWAYS called: an armed cue that wants none CLEARS the previous preload. */
  if (a >= 0 && a != _index && lire(a, next) && next.engine == -2) AudioEngine::preloadLists(next.params);
  else AudioEngine::preloadLists(String());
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
 * (the same kit for the same block), a play list (the same block). Handed over at the switch, with its ringing voices. */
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

/* PREPARED FIRST, THEN SWITCHED (§505): what can be done while the cue that plays is alone — the slot emptied,
 * its routing, its effects and instruments, its scripts — is done before the switch. From the switch on, two
 * cues are rendered, and the loop may be left with 1 % of the core: 20 ms of work took 3 s there.
 * THE CUE ARRIVES (§211-212): in the other slot, emptied first; the one that played leaves —
 * in its case Release, or in its blocks' (§272) — its scripts becoming the leaving branch, or is
 * cut. Its Delay, Attack and Sustain shape the new slot's output, its blocks' envelopes their
 * own. WHAT GOES ON passes to it at the switch itself, its
 * groups and effects posted just before (§238): the rest of the cue — its scripts first — takes
 * tens of ms, and a slot being cut is silent in 10, then stops what it still holds. `suite` says
 * what was handed over. `_prepareSlot` returns the slot it will take. */
static uint8_t _prepareSlot(const Cue& c) {
  const uint8_t nouveau = (AudioEngine::slotCourant() == 0) ? 1 : 0;
  _viderSlot(nouveau);
  if (c.engine == -2) _routerSlot(nouveau, c.params);
  g_midiRouter.prepareBranch(c.script, _valeurDe(c.params, "sgrp"));
  return nouveau;
}
static void __attribute__((noinline)) _changerDeSlot(const Cue& c, uint8_t nouveau, float releaseSortant, AudioEngine::HandOver& suite) {
  const int8_t avant = AudioEngine::slotCourant();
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
  const bool leaving = joue && AudioEngine::etatSlot((uint8_t)avant) == AudioEngine::SLOT_SORTANT;
  g_midiRouter.placeBranch(leaving);
  _slotScriptsSortants = leaving ? avant : -1;
}

/* WHERE A CUE SPENT ITS TIME, the last one applied: each step, and the processor the loop really had (§505). */
char lastSteps[200] = "";            // "ms/ms of processor: step ms/ms …", /api/diag/gigue
uint32_t ownRunTime() {
  TaskStatus_t st;
  vTaskGetInfo(nullptr, &st, pdFALSE, eRunning);
  return (uint32_t)st.ulRunTimeCounter;
}
struct CueSteps {
  uint32_t t0 = micros(), last = t0, cpu0 = ownRunTime(), cpu = cpu0;
  char line[160] = "";
  void mark(const char* step) {
    const uint32_t t = micros(), c = ownRunTime();
    const size_t n = strlen(line);
    snprintf(line + n, sizeof line - n, " %s %lu/%lu", step, (unsigned long)((t - last) / 1000), (unsigned long)((c - cpu) / 1000));
    last = t; cpu = c;
  }
  void done() {
    Chronos::applicationCue.noter(micros() - t0);
    const uint32_t d = (micros() - t0) / 1000;
    snprintf(lastSteps, sizeof lastSteps, "%lu/%lu:%s", (unsigned long)d, (unsigned long)((ownRunTime() - cpu0) / 1000), line);
    if (d > 150) NIDMI_WEB_LOG("[cues] applied in %s", lastSteps);
  }
};

/* THE SOUND LETS THE SWITCH THROUGH (§505): from the switch on, two cues are rendered and the loop may wait for the
 * whole fade before it is given the 2 or 3 ms left to do. The audio task has ~32 ms of DMA in hand and stands
 * aside, 12 ms at most (AudioEngine::cueSwitching). Not a priority given to the loop: a task lent one by a lock
 * (MidiTask waiting for the scripts) does not take another before it has given back every lock it holds. */
struct SoundStandsAside {
  void begin() { AudioEngine::cueSwitching(true); }
  void end()   { AudioEngine::cueSwitching(false); }
  ~SoundStandsAside() { end(); }
};

void _appliquer(const Cue& c) {
  CueSteps steps;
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
    _kitsPropres = _kitsJoues(c);
    if (tenus.length()) _kitsPropres += (_kitsPropres.length() ? "," : "") + tenus;
    _tellKitPlan();
    _kitsCue = _kitsAvecArmee();   // and the armed cue's, read while this one plays (§431)
    if (_kitsCue.length() || SfzStore::enMemoire()) SfzStore::entretenir(_kitsCue);
  }
  steps.mark("kits");
  const uint8_t ns = _prepareSlot(c);
  steps.mark("prepared");
  const uint8_t autre = ns ^ 1;
  AudioEngine::HandOver suite;
  SoundStandsAside aside;
  /* THE SWITCH, once everything that names the arriving slot is posted in it. After it: what must see both cues
   * (the lists), what is handed over, and the sounds that start. */
  auto arrive = [&]() __attribute__((noinline)) {
    if (c.paramsScript.length()) g_midiRouter.setParamsScript(c.paramsScript);
    steps.mark("posted");
    aside.begin();
    _changerDeSlot(c, ns, releaseSortant, suite);
    steps.mark("switched");
  };
  auto leavingSlot = [&]() -> int8_t { return AudioEngine::etatSlot(autre) == AudioEngine::SLOT_SORTANT ? (int8_t)autre : (int8_t)-1; };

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
    /* §210: the channels of the keyboard and of the kit. */
    String canalClavier, canalSfz;
    /* The audio input (AudioIn.h): its block, its gain, its side. */
    String ainBloc, ainGain, ainSrc;
    /* Module instruments (`inst=`, §378): they play only once the audio runs (§404). */
    bool instruments = false;
    float volume = -1.0f;    // the output's: given at the switch
    struct Start { int at, end; bool boucle; float gain; uint32_t bloc; };
    constexpr uint8_t STARTS_MAX = 16;                          // twice the voices of the card's player
    Start starts[STARTS_MAX];                                   // the sounds that start with the cue, in `noms`
    uint8_t nStarts = 0;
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
        else if (cle == "inst")    { String v = kv.substring(eq + 1); v.trim(); instruments = v.length() > 0; }
        else if (cle == "ain")     { ainBloc = kv.substring(eq + 1); ainBloc.trim(); }
        else if (cle == "aingain") { ainGain = kv.substring(eq + 1); ainGain.trim(); }
        else if (cle == "ainsrc")  { ainSrc  = kv.substring(eq + 1); ainSrc.trim(); }
        else if (cle == "oncue")  surCue = (kv.substring(eq + 1).toFloat() >= 0.5f);
        else if (cle == "volume") volume = kv.substring(eq + 1).toFloat();
      }
      debut = fin + 1;
    }

    /* CE QUE LA CUE PRECEDENTE TENAIT n'est plus coupe ici (§211-212) : elle joue dans SON
     * emplacement, dans son Release, ou se tait en 10 ms (_changerDeSlot). Cette cue arme le
     * sien — ns —, ou les reglages ci-dessous (clavier, canaux) s'appliquent. */
    AudioEngine::fixerDeclenchementSurCue(surCue, (int8_t)ns);
    /* LES PLAY LIST de la cue : `liste=…` et ses champs (AudioEngine.h). */
    const bool listes = _valeurDe(c.params, "liste").length() > 0;
    uint8_t canauxKits[AudioEngine::KITS_PER_SLOT];             // each kit's, by position (§234)
    for (uint8_t i = 0; i < AudioEngine::KITS_PER_SLOT; i++) canauxKits[i] = (uint8_t)_field(canalSfz, i).toInt();
    AudioEngine::fixerCanaux((uint8_t)canalClavier.toInt(), canauxKits, (int8_t)ns);
    AudioEngine::setKeyboardPoly(polyClavier, (int8_t)ns);
    /* THE AUDIO INPUT of the cue (AudioIn.h): a block plays it, or none (0). Without the input
     * open (the option off, or not the AMYboard) it is armed all the same and adds nothing. */
    AudioEngine::setSlotInput(ns, (uint32_t)ainBloc.toInt(), ainGain.length() ? ainGain.toFloat() : 1.0f,
                              (uint8_t)ainSrc.toInt());
    if (ainBloc.length() && !AudioIn::present())
      Serial.println("[cues] entree audio nommee, mais l'entree n'est pas ouverte (option, ou carte sans entree)");
    /* (The group of every instrument block, and the effects: posted with the slot, before it
     * arrived — _routerSlot, §238.) */

    if (!noms.length() && !listes && !cheminSfz.length() && !ainBloc.length()
        && !instruments) {
      Serial.println("[cues] aucun echantillon nomme");
    } else {
      /* Armer le lecteur une fois — il ne charge rien, les sons des cues sont deja en PSRAM.
       * Le premier nom sert d'echantillon par defaut au clavier ; une cue qui
       * n'a que des play list arme le lecteur sans clavier. */
      const String premier = _premierSon(noms);
      String raison;
      if (!AudioEngine::setSampler(premier.c_str(), raison, (int8_t)ns))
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
        if (rang == 0) AudioEngine::fixerClavier(bloc, dernierGain, (int8_t)ns);

        /* EN MODE CLAVIER on ne declenche pas : arriver sur la cue ARME et
         * attend la premiere touche — sinon le bloc partirait tout seul. */
        if (nom.length() && surCue && nStarts < STARTS_MAX)
          starts[nStarts++] = Start{dn, fn, derniereBoucle, dernierGain, bloc};
        dn = fn + 1; rang++;
      }
      if (rang) Serial.printf("[cues] %d echantillon(s) %s\n", rang,
                              surCue ? "lances" : "armes pour le clavier");
    }
    /* Apres le lecteur : ses clips se cherchent dans le magasin qu'il a
       charge. Une cue sans liste les retire (une banque vide). */
    /* Its lists in its slot; those of the cue in its Release stay in theirs (§212). */
    arrive();
    if (volume >= 0.0f) AudioEngine::setVolume(volume);
    for (uint8_t i = 0; i < nStarts; i++) {
      const Start& s = starts[i];
      String nom = noms.substring(s.at, s.end); nom.trim();
      if (!AudioEngine::startWhenReady(nom.c_str(), s.boucle, s.gain, s.bloc, (int8_t)ns))
        Serial.printf("[cues] echantillon « %s » absent de la carte\n", nom.c_str());
    }
    steps.mark("sampler");
    AudioEngine::poserListes(c.params, (int8_t)ns, leavingSlot());
    /* L'INSTRUMENT SFZ DE LA CUE (§207-208) : la cue DEPOSE son voeu et passe
       son chemin. La lecture du kit est le travail de la tache sd-card (environ
       une seconde par Mo : ni la boucle ni async_tcp n'attendent la SD), puis la
       tache audio l'adopte ; en attendant, l'ancien instrument garde le clavier.
       Une cue sans sfz= tait celui qui jouait. Puis l'entretien : un instrument
       qu'AUCUNE cue ne nomme plus se decharge (decision du 6 octobre). */
    steps.mark("lists");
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
    arrive();
    AudioEngine::poserListes(String(), (int8_t)ns, leavingSlot());
  }

  /* THE ARMED CUE, PREPARED (§431) — on EVERY cue, a silent one too: its externals, its kits (above),
   * and the heads of its play lists marked « Précharger ». */
  steps.mark("kit asked");
  _armedDue = true;       // at the loop's next turn: nothing of this cue waits for it

  /* THE CURVES AT t = 0 (§274), once the cue's voices, kits and effects are there: they began at
   * the cue's own values until the loop's first tick, 20 ms later. */
  if (_dureeCourbes > 0.0f) _appliquerAutomation(_courbes, _nCourbes, AudioEngine::slotCourant(), 0.0f, true);
  /* The leaving slot is the one that played, now in its Release; cut, it has no curves to follow. */
  if (_nSortantes && AudioEngine::etatSlot((uint8_t)_slotSortantes) != AudioEngine::SLOT_SORTANT) _nSortantes = 0;
  aside.end();
  steps.done();             // the cue is there; the line below may wait for the end of the fade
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
uint32_t _headValue(const char* d, size_t n, const char* key, uint32_t none) {
  const size_t k = strlen(key);
  for (size_t i = 0; d && i < n && d[i] == '#'; i++) {
    if (n - i > k && !memcmp(d + i, key, k)) {
      uint32_t v = 0;
      for (i += k; i < n && d[i] >= '0' && d[i] <= '9' && v < 10000; i++) v = v * 10 + (d[i] - '0');
      return v;
    }
    while (i < n && d[i] != '\n') i++;
  }
  return none;
}
void _adopterTexte(std::shared_ptr<char> t, size_t n) {
  xSemaphoreTake(_verrouTexte, portMAX_DELAY);
  _texte = t;
  _octets = n;
  _generationTexte++;
  xSemaphoreGive(_verrouTexte);
  /* The composition's latencies, among the comments at the head; absent, the default. `# latency=<ms>`: the output's
   * (§526). `# osc=<ms>`: the dated OSC's; `# sync=1`: the sound on the clock (§527). */
  AudioEngine::setLatency(_headValue(t.get(), n, "# latency=", 30));
  OSCManager::setDelay(_headValue(t.get(), n, "# osc=", 0));
  AudioEngine::setClockLead(_headValue(t.get(), n, "# sync=", 0) != 0);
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

/* The kits of the whole list, told when it changed (SfzStore::planKits): what they accept, then
 * the kits each cue holds together. */
static void _tellKitPlan() {
  static uint32_t told = 0;
  static bool     once = false;
  size_t n = 0; uint32_t g = 0;
  auto t = _texteCourant(n, &g);
  if (!t || (once && g == told)) return;
  once = true; told = g;
  String accepted, lines;
  _pourChaqueLigne(t.get(), n, [&](const String& l) {
    if (!_ligneUtile(l)) return true;
    const String params = _champ(l, 4);
    Cue c; c.params = params;
    String kits = _kitsJoues(c);
    const String held = _valeurDe(params, "sfzpre"), fit = _valeurDe(params, "sfzfit");
    if (held.length()) kits += (kits.length() ? "," : "") + held;
    if (kits.length()) lines += "\n" + kits;
    for (uint8_t i = 0; i < 8; i++) {
      const String f = _field(fit, i);
      if (f.indexOf(':') > 0) accepted += (accepted.length() ? "," : "") + f;
    }
    return true;
  });
  SfzStore::planKits(accepted + lines);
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
  _pending = -1; _arme = -1;
  Cue c;
  _armeCue = lire(0, c) ? _nextOf(c) : -1;
  _prepareArmed();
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

void employedSounds(String& out) {
  out = "|";
  if (!monter()) return;
  size_t n = 0;
  auto t = _texteCourant(n);
  if (!t) return;
  _pourChaqueLigne(t.get(), n, [&](const String& l) {
    if (!_ligneUtile(l)) return true;
    _eachSound(_champ(l, 4), [&](const String& name) {
      if (out.indexOf("|" + name + "|") < 0) out += name + "|";
    });
    return true;
  });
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
    if (m != -2) return true;
    const String params = _champ(l, 4);
    const String premier = _premierSon(_valeurDe(params, "sample"));
    /* Un son de play-sf, une play list (§196) ou un instrument SFZ (§207) —
       sans clavier pour le sfz : son vide. */
    /* Or an instrument of its own: module instruments (§404) — without them a
       composition of instruments only started bare after a restart, and played mute. */
    if (!premier.length() && !_valeurDe(params, "liste").length()
        && !_valeurDe(params, "sfz").length()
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
    /* The armed cue as the new list says it (§431): the cue's own `next=`, an arming past the end forgotten. */
    {
      Cue h;
      _armeCue = lire(_index, h) ? _nextOf(h) : -1;
      if (_arme >= total) _arme = -1;
      if (_pending >= total) { _pending = -1; _prepared[2] = -1; }
      _prepareArmed();
    }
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
  AudioEngine::settleSounds();    // the sounds the new list names, and no longer those it dropped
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
  e.suivante = _armedIndex();     // the ARMED cue: what GO plays (§431)
  e.attente = _pending;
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
  char trame[128];
  /* CINQ CHAMPS : le dernier dit GELEE. Ajoute en queue — l'app destructure,
   * une trame a quatre champs reste donc lisible par une app a jour.
   * SIX AND SEVEN (§329): a measured cue's seconds since its first barline, and the GO it holds. */
  /* EIGHT AND NINE (§431): the ARMED cue — what GO plays, -1 none — and the cue a jump waits for (-1). */
  snprintf(trame, sizeof trame, "NIDMI_CUE:%d\x1f%s\x1f%.2f\x1f%d\x1f%s\x1f%.3f\x1f%s\x1f%d\x1f%d",
           _index, _lecture ? "1" : "0", restantSec(), n,
           _enPause ? "1" : "0", (double)_meterElapsedUs() / 1000000.0, _goHeld >= 0 ? "1" : "0",
           _armedIndex(), _pending);
  nidmi_ws_pousser(trame);
}

/* ── THE ARMED CUE (§431) ─────────────────────────────────────────────────── */
/* The cue, applied now: its externals and its sounds are there, or it waited long enough. */
/* THE FORM, FOR cue() OF THE SCRIPTS (CUECAST_SPEC §8): each start of a cue (its number from 1) and
 * each stop (0), with a sequence number and when — packed for the scripts, read lock-free. */
portMUX_TYPE _formMux = portMUX_INITIALIZER_UNLOCKED;
uint32_t _formSeq = 0; int _formValue = 0; uint32_t _formAtMs = 0;
static uint32_t _startSeq = 0;
static int64_t  _startUs = 0;
static bool     _started = false;
/* `fresh`: a cue starts; otherwise the same start, at another instant. */
static void _noteStart(bool playing, bool fresh = false) {
  portENTER_CRITICAL(&_formMux);
  _startUs = _meterT0Us; _started = playing; if (fresh) _startSeq++;
  portEXIT_CRITICAL(&_formMux);
}
bool cueStart(uint32_t& seq, int64_t& localUs) {
  portENTER_CRITICAL(&_formMux);
  seq = _startSeq; localUs = _startUs; const bool on = _started;
  portEXIT_CRITICAL(&_formMux);
  return on;
}
static void _noteForm(int value) {
  portENTER_CRITICAL(&_formMux);
  _formSeq++; _formValue = value; _formAtMs = millis();
  portEXIT_CRITICAL(&_formMux);
}
static bool _allerMaintenant(int index, const Cue& c) {
  _pending = -1;
  _index = index;
  _armeCue = _nextOf(c);   // its own next one; an arming by hand or by a script was the cue before's
  _arme = -1;
  /* The clock of the cue that played, for its curves in its Release (§274); paused, it stood still. */
  _debutAvantMs = _enPause ? millis() - _ecouleMs : _debutMs;
  _dureeAvant = _lecture ? _dureeCourbes : 0.0f;
  _dureeCourante = c.duree;
  _debutMs = millis();
  /* Its measure, if it has one: the first barline is now (§329). A held GO dies with the cue. */
  _readMeter(c);
  _meterT0Us = esp_timer_get_time();
  _beatSeen = -1; _goHeld = -1;
  _enPause = false;          // changer de cue annule une pause en cours
  _noteStart(true, true);    // before its scripts: their first step counts from here
  _appliquer(c);
  AudioEngine::soundsCueArrived();
  _noteForm(index + 1);      // after its scripts are loaded: cue() of the cue's own scripts hears it
  _annoncer();
  return true;
}

/* `playing`: the transport plays, or is about to. Stopped, no cue covers the reading of a sound: the cue
 * is applied at once, and PLAY, which applies it again, waits for its sounds. */
static bool _goTo(int index, bool playing) {
  Cue c;
  if (!lire(index, c)) return false;
  /* A JUMP THAT WAITS (§431): its externals are not loaded — a cue nobody armed —, or a sound just put in it
   * is still being read. The cue that plays goes on until they are (boucle()), then the cross-fade as
   * always; never a hole. */
  if (!Modules::External::readyFor(c.params, 0) || (playing && !_soundsReady(c.params))) {
    if (_pending != index) {
      _pending = index;
      _pendingSinceMs = millis();
      _prepared[2] = index;
      _pendingSeq = Modules::External::prepare();
      NIDMI_WEB_LOG("[cues] la cue %d attend ses externals ou ses sons : la cue %d continue de jouer", index + 1, _index + 1);
      _annoncer();
    }
    return true;
  }
  return _allerMaintenant(index, c);
}

bool aller(int index) {
  VerrouSeq verrou;
  return _goTo(index, _lecture);
}

bool armer(int index) {
  VerrouSeq verrou;
  const int n = nombre();
  if (index >= n || index < -1) return false;
  _arme = index;                  // -1: the cue's own next one again
  _prepareArmed();
  _annoncer();
  NIDMI_WEB_LOG("[cues] cue armee : %d", _armedIndex() + 1);
  return true;
}

int armee() { VerrouSeq verrou; return _armedIndex(); }
int enAttente() { VerrouSeq verrou; return _pending; }
void preparedIndices(int out[3]) { for (int i = 0; i < 3; i++) out[i] = _prepared[i]; }

bool placeHead(int index) {
  VerrouSeq verrou;
  if (index < 0 || index >= nombre()) return false;
  _index = index;
  _enPause = false;
  _pending = -1; _arme = -1;
  Cue c;
  _armeCue = lire(index, c) ? _nextOf(c) : -1;
  _prepareArmed();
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
    _noteStart(true);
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
  /* A jump that waits for its sounds is where the transport goes: PLAY confirms it. Going back to the cue left
   * forgot it — a goto followed at once by a play, one time out of two. */
  const int target = (_pending >= 0 && _pending < total) ? _pending : _index;
  if (!_goTo(target, true)) { Serial.println("[cues] cue illisible"); return; }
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
 * continue d'un instrument. La regle est celle du navigateur, ecrite depuis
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
  if (_pending >= 0) { _pending = -1; _prepared[2] = -1; }   // and a jump that waited
  _enPause = false;          // un arret franc oublie la position gelee
  _lecture = false;
  _goHeld = -1;
  _releaseSortant = 0.0f;    // STOP fades out in 10 ms: the next PLAY releases nothing (§211)
  AudioEngine::couperSon();
  g_midiRouter.fixerTransport(false);   // idem : l'horloge des scripts s'arrete
  _noteStart(false);
  _noteForm(0);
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
  const int suiv = _armedIndex();   // the ARMED cue (§431): the next one unless a cue, a script or a click said another
  if (suiv < 0) {
    Serial.println(aLaMain ? "[cues] fin de liste : pas de suivante" : "[cues] fin de liste");
    if (!aLaMain) arreter();
    return false;
  }
  if (suiv == 0 && _index == n - 1 && _arme < 0 && _armeCue < 0)
    Serial.println("[cues] fin de liste : retour a la premiere (la liste boucle)");
  aller(suiv);
  if (_lecture) AudioEngine::ouvrirSon();
  return true;
}

void suivant() {
  VerrouSeq verrou;
  /* A GO on a measured cue leaves at its barline when it asks for it (§329). */
  const int target = _armedIndex();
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
 * (its kits, its instruments, its effects, its scripts) and frees it. Never the audio task. */
static void _servirReleases() {
  for (uint8_t s = 0; s < AudioEngine::CUE_SLOTS; s++)
    if (AudioEngine::etatSlot(s) == AudioEngine::SLOT_VIDE) _nettoyerSlot(s);
}

/* The new cue's clocks start at the instant the one before was DUE, not when the loop saw it:
 * no lateness adds up from cue to cue (§172). */
static void _rebase(int64_t dueUs) {
  const int64_t late = esp_timer_get_time() - dueUs;
  _meterT0Us = dueUs;
  _debutMs = millis() - (uint32_t)(late / 1000);
  _noteStart(true);
}

/* THE MEASURED CUE, each turn of the loop (§329): its beats (the bus), the GO it holds, its last barline. */
static void _serveMeter() {
  const int64_t nowUs = esp_timer_get_time();
  const double el = (double)(nowUs - _meterT0Us);
  /* THE BEATS ARE THOSE OF THE GRID THAT RULES (PROPOSITION_HORLOGE.md §3), as the click's and the MIDI clock's: the
   * master's measured cue when the card follows one, otherwise this cue's own. The cue's own
   * structure — its bars, its last barline, a held GO — stays its own. A change of grid (the master
   * heard, or lost) starts the count where it is. */
  Beat::Grid g;
  if (!Beat::grid(nowUs, g)) { g.bar0Us = _meterT0Us; g.beatUs = _meter.beatUs; g.num = _meter.num; g.den = _meter.den; g.master = false; }
  static bool gridMaster = false;
  const double gel = (double)(nowUs - g.bar0Us);
  const int64_t beat = gel >= 0 ? (int64_t)(gel / g.beatUs) : -1;
  if (g.master != gridMaster) {
    gridMaster = g.master; _beatSeen = beat;
    Serial.printf("[sync] le clic suit %s\n", g.master ? "le maitre" : "la cue de la carte");
  }
  if (beat >= 0 && beat != _beatSeen) {
    _beatSeen = beat;
    if (_rappelEtat) { Etat e; _fillEtat(e); _rappelEtat(e); }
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

const char* lastApplied() { return lastSteps; }

bool gotoAt(int index, bool play, int64_t dueLocalUs) {
  VerrouSeq verrou;
  if (index >= nombre() || index < -1) return false;
  _datedTarget = index; _datedPlay = play; _datedAtUs = dueLocalUs; _datedSetUs = esp_timer_get_time();
  return true;
}
static void _serveDated() {
  if (_datedTarget < -1) return;
  const int64_t nowUs = esp_timer_get_time();
  int64_t due = _datedAtUs - AudioEngine::clockLeadUs();   // §527: the SOUND falls on the date, if asked
  if (due < _datedSetUs) due = _datedAtUs < _datedSetUs ? _datedAtUs : _datedSetUs;   // a GO for now: now
  if (nowUs < due) return;
  const int target = _datedTarget; const bool play = _datedPlay;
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
/* What the other tasks read of the measured cue, said again when a turn ends: a cue applied in this very turn, its
 * first barline put back on the instant it was due, is known at once. Declared after the lock: said under it. */
struct GridAtTheEnd { ~GridAtTheEnd() { _publishGrid(); } };
void boucle() {
  VerrouSeq verrou;
  _publishGrid();            // a cue applied by another task since
  GridAtTheEnd publish;
  _serveDated();
  if (_armedDue) _prepareArmed();
  _servirReleases();
  /* A JUMP THAT WAITS (§431): gone once its externals and its sounds are there, or after PENDING_MAX_MS. */
  if (_pending >= 0) {
    Cue c;
    const int t = _pending;
    const uint32_t w = millis() - _pendingSinceMs;
    if (!lire(t, c)) { _pending = -1; _prepared[2] = -1; }
    else if (w >= PENDING_MAX_MS || (Modules::External::readyFor(c.params, _pendingSeq) && _soundsReady(c.params))) {
      if (w >= PENDING_MAX_MS) NIDMI_WEB_LOG("[cues] la cue %d part sans tous ses externals ou ses sons, apres %u ms", t + 1, (unsigned)w);
      else NIDMI_WEB_LOG("[cues] la cue %d part apres %u ms d'attente de ses externals ou de ses sons", t + 1, (unsigned)w);
      Chronos::retardCue.noter(w * 1000u);
      if (_allerMaintenant(t, c) && _lecture) AudioEngine::ouvrirSon();
    }
  }
  if (!_lecture) return;
  const uint32_t maintenant = millis();
  /* L'AUTOMATION, bridee a 50 Hz. `boucle()` tourne a chaque tour de
   * nidmi_loop — soit des milliers de fois par seconde. Appliquer a ce
   * rythme-la reecrirait les parametres pour rien : 20 ms suffisent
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
  if (_pending >= 0) return;            // the cue that plays goes on; its end waits for the jump (§431)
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
struct GridSnap { bool on; int64_t t0; double beatUs; uint8_t num, den; bool clock, click; } _gridSnap = { false, 0, 0.0, 4, 4, false, false };
}
/* Under the sequencer's lock, at both ends of each turn of boucle(). */
static void _publishGrid() {
  GridSnap g = { _lecture && !_enPause && _meter.on, _meterT0Us, _meter.beatUs, _meter.num, _meter.den, _meter.clock, _meter.click };
  portENTER_CRITICAL(&_gridMux); _gridSnap = g; portEXIT_CRITICAL(&_gridMux);
}
bool meterGrid(int64_t& bar0Us, double& beatUs, uint8_t& num, uint8_t& den) {
  portENTER_CRITICAL(&_gridMux); const GridSnap g = _gridSnap; portEXIT_CRITICAL(&_gridMux);
  if (!g.on || g.beatUs <= 0.0) return false;
  bar0Us = g.t0; beatUs = g.beatUs; num = g.num; den = g.den;
  return true;
}
/* THE MIDI CLOCK AND THE CLICK (§329, §524), on the grid that rules: the master's, else the cue's own. MidiTask only, and
 * never under the sequencer's lock: the loop holds it while it applies a cue. Start when a clocked cue begins to play,
 * Stop when none does — a pause, a STOP, a cue that has none; from one clocked cue to the next it only changes pace. */
int64_t servePulses(int64_t nowUs) {
  static PulseCount ticks, beats;
  static bool running = false;
  portENTER_CRITICAL(&_gridMux); const GridSnap s = _gridSnap; portEXIT_CRITICAL(&_gridMux);
  const bool clock = s.on && s.clock, click = s.on && s.click;
  if (clock != running) {
    if (clock) g_midiRouter.sendStart(); else g_midiRouter.sendStop();
    running = clock;
  }
  if (!clock) ticks.stop();
  if (!click) beats.stop();
  if (!clock && !click) return INT64_MAX;
  Beat::Grid g;
  if (!Beat::grid(nowUs, g)) { g.bar0Us = s.t0; g.beatUs = s.beatUs; g.num = s.num; g.den = s.den; g.dotted = false; }
  int64_t next = INT64_MAX, last = 0;
  if (click) {
    /* The click is a sound: ahead on the master's grid as grid() is. The MIDI clock is not. */
    beats.follow(g.bar0Us - (g.master ? AudioEngine::clockLeadUs() : 0), g.beatUs, nowUs);
    if (beats.take(nowUs, 1, last)) AudioEngine::click(last % (g.num ? g.num : 4) == 0);
    next = beats.atUs(beats.next);
  }
  if (clock) {
    ticks.follow(g.bar0Us, Beat::midiTickUs(g), nowUs);
    for (int n = ticks.take(nowUs, 12, last); n > 0; n--) g_midiRouter.sendClock();
    const int64_t at = ticks.atUs(ticks.next);
    if (at < next) next = at;
  }
  return next;
}
bool formEvent(uint32_t& seq, int& value, uint32_t& atMs) {
  portENTER_CRITICAL(&_formMux);
  seq = _formSeq; value = _formValue; atMs = _formAtMs;
  portEXIT_CRITICAL(&_formMux);
  return seq != 0;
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
    _prepareArmed();     // the cue after the last changed (§431)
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
  return found;
}

}  // namespace Cues
