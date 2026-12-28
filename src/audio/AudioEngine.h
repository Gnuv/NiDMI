/*
 * AudioEngine — sortie audio I2S du boîtier NiDMI.
 *
 * Preuve de concept : une XIAO ESP32-S3 tient l'UI web, le MIDI ET le son.
 *
 * Choix structurants (voir hardware/bench/MESURES.md du dépôt NiDMI) :
 *
 *  - INITIALISATION PARESSEUSE. Rien au boot : le moteur démarre à la première
 *    note. Un plantage audio ne doit jamais coûter l'OTA, qui est le seul
 *    chemin de flash prouvé sur cette carte (pas de CDC en variante usbmidi-on).
 *    Bénéfice second : le diagnostic touch du boot (NiDMI.cpp, touchRead(1) =
 *    GPIO1 = BCK) est passé depuis longtemps quand l'I2S s'installe.
 *
 *  - TÂCHE SUR LE CŒUR 1, LA PLUS HAUTE APRÈS ipc1 (config/TaskPriorities.h : 23, au-dessus d'usbd
 *    depuis le §474 — usbd la coupait en plein rendu). Le cœur 0 porte la pile WiFi (prio ~23)
 *    et la pile TCP/IP (prio 18) — vérifié dans le sdkconfig du core Arduino :
 *    ESP_WIFI_TASK_PINNED_TO_CORE_0, LWIP_TCPIP_TASK_AFFINITY_CPU0,
 *    LWIP_TCPIP_TASK_PRIO=18. Une tâche audio sur le cœur 0 serait préemptée à
 *    chaque paquet — et c'est cette carte qui sert l'app en HTTP. Sur le cœur 1,
 *    l'audio passe devant tout : usbd (le MIDI USB), la boucle, le web. Le téléchargement de l'UI ralentit un peu pendant que le son
 *    joue ; c'est le bon arbitrage, l'audio est temps réel, le HTTP non.
 *
 *  - FILE FreeRTOS pour les notes. noteOn/noteOff sont appelés depuis MidiTask
 *    (cœur 0) et depuis les rappels RTP : on ne touche jamais l'état des voix
 *    hors de la tâche audio.
 */
#pragma once
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <Arduino.h>   // String, pour les messages d'erreur du sampler
#include <stdint.h>
#include <stddef.h>
#include "../hardware/Board.h"

namespace AudioEngine {

// The I2S pins and rate are the board's (hardware/Board.h): the XIAO's DAC on D0/D1/D2
// at 48 kHz, the AMYboard's PCM9211 clocks at 44.1 kHz. PIN_DIN is the DAC's DIN.
constexpr int PIN_BCLK = Board::I2S_BCLK;
constexpr int PIN_LRCK = Board::I2S_LRCK;
constexpr int PIN_DIN  = Board::I2S_DOUT;
constexpr uint32_t SAMPLE_RATE = Board::SAMPLE_RATE;
/* TWO CUE SLOTS (MESURES §212): the departure case and the arrival case play at the same time
 * during a cross-fade — no more. */
constexpr uint8_t CUE_SLOTS = 2;
/* TWO SFZ KITS PER CUE (MESURES §234): both play the notes their channel and group give them —
 * two kits on the same pads, as in June. Each its own engine (SfzStore::MOTEURS = two per slot). */
constexpr uint8_t KITS_PER_SLOT = 2;
constexpr uint8_t LISTES_MAX = 4;     // play lists armed at once (§196)
constexpr int      VOIX        = 4;

// Démarre l'I2S et la tâche si ce n'est pas déjà fait. Sûr à appeler souvent.
// Retourne false si l'I2S a refusé de s'ouvrir (le reste du boîtier continue).
bool ensureStarted();

bool isStarted();

// Ferme l'I2S et arrete la tache audio : les broches BCK/LRCK/DIN sont rendues.
// A appeler quand le DAC cesse d'etre declare — setEngine(-1) ne suffit pas, il
// ne fait que deselectionner le moteur (MESURES.md §51).
bool arreter();

// ── Restauration au boot ───────────────────────────────────────────────────
// MESURES.md §11 (corrigé le 2026-09-03) : c'est l'ORDRE d'allocation qui
// décide, pas la quantité. Allouer un engine sur un tas VIERGE laisse un bloc
// contigu suffisant à AsyncTCP — mesuré, la page sort en 0,854 s. Le faire
// APRÈS un chargement de page (32 requêtes en 6 connexions, plancher du tas à
// 1 348 o) prend le dernier gros bloc et le serveur ne se relève plus : la
// carte répond au ping et ne sert plus rien.
//
// Conséquence structurante : les engines se chargent AU BOOT, une fois, et ne
// changent plus de la session. Une cue fait varier les PARAMÈTRES d'un process
// résident, jamais le process lui-même. Changer de process demande un redémarrage.
//
// À appeler UNE FOIS à la fin de nidmi_setup() : après serverCore.begin(), donc
// WiFi et serveur déjà installés, et avant qu'aucune page n'ait été servie.
//
// Le moteur à charger est celui que la COMPOSITION OUVERTE emploie, déduit de
// ses cues par l'appelant (Cues::moteurEmploye, MESURES §187) : -2 le lecteur
// d'échantillons et `son`, le premier qu'elle nomme ; -1 aucun — la carte
// démarre sans son.
void restaurerAuBoot(int moteur, const char* son);

// Une autre composition s'ouvre : le moteur qu'elle emploie se prépare comme au
// démarrage (mêmes arguments), sans le garde-fou, et rien ne se démolit.
void preparer(int moteur, const char* son);

// Garde-fou, qui remplace la protection qu'offrait l'initialisation paresseuse
// (« un échec ici ne doit pas pouvoir coûter l'OTA »). Il compte les PLANTAGES
// CONSECUTIFS (panique, chien de garde) après une restauration, en mémoire RTC :
// un allumage, un redémarrage voulu, un OTA le remettent à zéro, et il n'écrit
// jamais la flash (MESURES §157). Au bout de TENTATIVES_MAX plantages de suite,
// la restauration se coupe : la carte démarre nue, joignable, flashable. Une
// action humaine explicite (choix d'un moteur ou d'un son dans l'UI) la réarme.
constexpr uint8_t TENTATIVES_MAX = 3;
void rearmerGardeFou();

// Appelée quand l'interface est servie (page, ou page de secours) : preuve de
// vie, qui remet le compteur à zéro. Mémoire RTC : appelable d'async_tcp.
void validerConfigBoot();

/** This boot follows a crash or a brownout — not a power-on, not a requested restart. */
bool bootFollowsCrash();
/** BENCH (§247): the audio task stops rendering, as if stuck — the audio watch must restart the board. */
void freezeForBench();
/* The loop says it turns (NiDMI.cpp), for the guard of core 1: a fade that starves it is shortened. How many were. */
void loopTurned();
uint32_t fadesShortened();
void cueSwitching(bool on);             // the loop is in the 2-3 ms after a cue's switch: the audio lets it through
/* A LOAD FOR THE BENCH: every cue slot that renders takes `percent` of core 1 more, for `seconds` at
 * most (0: off). A cross-fade renders two slots: it costs twice that, whatever the composition — nothing the
 * guard can cut (hardware/bench/cues/ready.py). */
void loadForBench(uint8_t percent, uint8_t seconds);

// Thread-safe. velocity 0 sur noteOn = noteOff (convention MIDI).
/* `canal`: the MIDI channel the note came on, 1..16, 0 when none is said (the
 * test tone, the app's socket). Each instrument listens to its track's channel —
 * the lists (`lch`), the SFZ kit (`sfzch`), the play-sf keyboard (`keych`), the
 * instrument modules (`inst=`), 0 = all — as in the browser (MESURES §210). */
/* WHICH CUE A NOTE IS FOR (§212): the scripts of the cue that plays feed ITS instruments, the
 * scripts of the cue in its Release feed ITS own — each slot's instruments hear their own
 * branch of the chain. Everything else (the permanent links of MAIN, the sensors, the app)
 * reaches both. */
enum class Pour : uint8_t { TOUS = 0, COURANTE, SORTANTE };
/* WHICH GROUP A NOTE IS FOR (MESURES §221): what came out of a group's map scripts is for that
 * group's instruments only — each group its own chain, as in the browser. A cue places each of
 * its instrument blocks in a group (grp=<bloc>:<group>,…; one it does not place is in group 0).
 * GROUP_ALL reaches every instrument: a sensor's script, the API. Groups 0..GROUP_MAX.
 * GROUP_INPUT is a LINK's group only (MESURES §280): the INPUT zone, walked once before the
 * groups, whose output goes to every group — no instrument is in it. 30 is also its code in a
 * script's tag (MidiRouter::tagDe: 5 bits, 31 = every group). */
constexpr uint8_t GROUP_ALL = 0xFF;
constexpr uint8_t GROUP_MAX = 29;
constexpr uint8_t GROUP_INPUT = 30;
void noteOn(uint8_t canal, uint8_t note, uint8_t velocity, Pour pour = Pour::TOUS, uint8_t group = GROUP_ALL);
void noteOff(uint8_t canal, uint8_t note, Pour pour = Pour::TOUS, uint8_t group = GROUP_ALL);
/* A PRESSURE (MESURES §459): the pressure of one note (polyphonic aftertouch), or of every note of the channel
 * (note TOUCH_CHANNEL: channel aftertouch), to the instrument modules that read it (a "pressure" parameter).
 * Not a note: only its LAST value counts — kept in a small table, one entry per note, read at the next block;
 * never through the notes' queue, which a pressure flowing at the pad's rate would fill. */
constexpr uint8_t TOUCH_CHANNEL = 0xFF;
void touch(uint8_t canal, uint8_t note, uint8_t pressure, Pour pour = Pour::TOUS, uint8_t group = GROUP_ALL);
/* A channel's PITCH BEND (-8192..8191) and SLIDE (CC 74, 0..127) to the voices of that channel (MESURES §462: with
 * MPE, of that note), by the same table: modules that name a "bend" or a "slide" parameter. */
void bend(uint8_t canal, int bend, Pour pour = Pour::TOUS, uint8_t group = GROUP_ALL);
void slide(uint8_t canal, uint8_t value, Pour pour = Pour::TOUS, uint8_t group = GROUP_ALL);
/* The rest of MIDI, for the modules that hear it (Module.h, MIDI_PARAM; a "program" parameter): a controller, a program
 * change, a real-time byte (0xF8 the clock, 0xFA start…). By the notes' queue, in order; nothing when no module hears. */
void controller(uint8_t canal, uint8_t cc, uint8_t value, Pour pour = Pour::TOUS, uint8_t group = GROUP_ALL);
void program(uint8_t canal, uint8_t number, Pour pour = Pour::TOUS, uint8_t group = GROUP_ALL);
void realtime(uint8_t status);
/* The group of each instrument block of a cue, in its slot (at most GROUPS_PER_SLOT) — posted
 * before the slot arrives (§238). */
constexpr uint8_t GROUPS_PER_SLOT = 24;   // §431: eight instrument modules a cue, kits, lists, the keyboard
void setBlockGroups(uint8_t slot, const uint32_t* blocks, const uint8_t* groups, uint8_t n);
uint8_t rackGroup(uint8_t slot, uint32_t head);   // the group of a rack, by its head block; 0 unknown
/* The groups the instruments of every slot not being cut are in, a bit each. */
uint32_t instrumentGroups();
/* The slots `pour` reaches, a bit each (TOUS: every slot not being cut). */
uint8_t masqueSlots(Pour pour);
/* A CC for the SFZ kits' locc/hicc gates (§208), from the branch `pour` (§212): TOUS every
 * engine, COURANTE every engine but the leaving cue's, SORTANTE the leaving cue's alone.
 * `group` (§222): a kit a slot plays only when its block is in that group; a kit no slot
 * plays (held for the next cue) takes every CC. */
void controleKits(uint8_t cc, uint8_t valeur, Pour pour, uint8_t group = GROUP_ALL);
/* The channels of the play-sf keyboard and of the SFZ kits of the cue that plays (0 = all):
 * `kits` holds KITS_PER_SLOT of them, in the cue's order. */
void fixerCanaux(uint8_t clavier, const uint8_t* kits, int8_t slot = -1);   // -1: the cue that plays

/* ── THE CUE SLOTS (MESURES §212) ────────────────────────────────────────────
 * The cue sequencer (CueStore, loopTask) moves the cues through the two slots; the audio
 * task applies each request at the start of its next block.
 *   arriverSlot  the arriving cue takes slot `slot` (it must be FREE): its Delay, Attack and
 *                Sustain shape the slot's output; it becomes the CURRENT slot, and what the
 *                setters below arm (keyboard, channels) is its own;
 *   quitterSlot  the cue that played leaves in its Release (LEAVING): its instruments still
 *                play, their output falls with it;
 *   couperSlot   10 ms to silence (CUTTING): a Release of 0, a third jump;
 * then the audio task DRAINS the slot (its voices stopped, its effects cleared); the loop
 * disarms the rest (nettoyer: kit, keyboard) and frees it (libererSlot). */
enum EtatSlot : uint8_t { SLOT_LIBRE = 0, SLOT_COURANT, SLOT_SORTANT, SLOT_COUPE, SLOT_VIDE };
uint8_t etatSlot(uint8_t slot);
int8_t  slotCourant();                // -1: no cue has played yet (or STOP freed it)
int8_t  slotSortant();                // -1: none in a Release
void arriverSlot(uint8_t slot, float delayS, float attackS, float sustain);
void quitterSlot(uint8_t slot, float releaseS);
/* The cue that played leaves WITHOUT a case Release (§272): its output holds for `holdS` — the
 * longest of its blocks' Releases, which shape their own fall — then it is drained. */
void holdSlot(uint8_t slot, float holdS);
void couperSlot(uint8_t slot);
void libererSlot(uint8_t slot);
/* WHAT GOES ON FROM THE LEAVING CUE (§212, MESURES §238): its instruments of a block the arriving
 * cue plays too — a kit (the same kit for the same block), a play list (the same block) — with
 * their ringing voices. */
struct HandOver {
  int8_t   kit[KITS_PER_SLOT] = {-1, -1};   // by the arriving cue's position: the engine it takes, -1 none
  uint8_t  kitChannel[KITS_PER_SLOT] = {};  // that kit's channel in the arriving cue (0: all)
  uint32_t lists[LISTES_MAX] = {};           // the blocks of the play lists that go on, 0: none
};
/* THE ENVELOPE OF A BLOCK (MESURES §272) — the app's DASDR of a block, cue key
 * `benv=<bloc>:<delay ms>:<attack ms>:<sustain>:<release ms>,…`, one per block whose envelope is
 * not neutral. It follows the TRANSITION, as in the browser (`loadCase`): a block that ENTERS
 * waits its Delay and rises in its Attack to its Sustain; one that GOES ON (the same block in the
 * cue that played) is untouched; one that LEAVES falls in its Release, from where it is. An
 * instrument's envelope is its volume (sample voices, play lists, keyboard, kits, modules); an
 * effect's is its wet/dry mix at constant power (wet e, dry √(1 − e²)) — a Delay is the dry signal.
 * It multiplies the faders and the case's envelope (on the slot's output): three stages. */
constexpr uint8_t BLOCK_ENVS = 32;           // per slot; beyond, a block has no envelope (said) — §431
struct BlockEnvSpec { uint32_t bloc = 0; float delayS = 0, attackS = 0, sustain = 1, releaseS = 0; };
/* Parses a cue's `benv=` into `out` (at most `max`): how many — the rest is said in `dropped`. */
uint8_t parseBlockEnvs(const String& benv, BlockEnvSpec* out, uint8_t max, uint8_t& dropped);
/* Block `bloc`'s envelope over the block being rendered in `slot`: its level at the first sample
 * and its step per sample (1, 0 for a block without one). Audio task only. */
void blockRamp(uint8_t slot, uint32_t bloc, float& start, float& step);
/* THE PAN OF A BLOCK (MESURES §391) — the app's « Pan » of a block, plus its track's: cue key
 * `pan=<bloc>:<p>,…`, p from -1 (left) to 1 (right), one per block that is not centred; live by
 * setBlockPan (POST /api/audio/pan). A BALANCE: centred changes nothing, toward a side the other
 * channel falls (to 0 at ±1), never a gain above 1 — a stereo source keeps its image, a mono one
 * moves. An instrument's whole output, an effect's wet signal. One table per slot, in PSRAM, glided
 * block by block (~12 ms). */
constexpr uint8_t BLOCK_PANS = 32;           // per slot; beyond, a block plays centred (said) — §431
/* The cue's `pan=` into `slot` (the loop, before switchSlots; or the slot that plays, when the list
 * arrives again): a block already panned in either slot glides from where it is. */
void armBlockPans(uint8_t slot, const String& pan);
/* Live: block `bloc`'s pan in both slots (added to the one that plays). How many slots took it. */
uint8_t setBlockPan(uint32_t bloc, float pan);
/* Block `bloc`'s gains over the block being rendered in `slot` (1, 1: centred). Audio task only. */
void blockPan(uint8_t slot, uint32_t bloc, float& left, float& right);
/* An edit while the cue plays (the cue list arrives again, §239): the Sustain and the Release of
 * the blocks the CURRENT slot already holds, glided in 20 ms. A block it does not hold waits for
 * its next arrival. */
void retargetBlockEnvs(const BlockEnvSpec* specs, uint8_t n);
/* THE SWITCH (§212, §238): `to` arrives (arriverSlot), takes from `from` what `h` says goes on,
 * and `from` leaves; `from` -1: no cue plays. In one section the audio task cannot cut into — no
 * block hears what goes on in neither slot, in both, or in the one being cut. Its groups and
 * effects are the arriving cue's, posted before. `envs`: the arriving cue's block envelopes.
 * HOW `from` LEAVES (§272, the browser's rule): a case Release (`releaseS` > 0) is a master fade —
 * its blocks without a Release of their own fall with it (quitterSlot), those with one fall in
 * theirs, whichever reaches 0 first. Without one, the blocks govern: each falls in its own Release
 * (`capS` > 0 caps them: the arriving cue's duration, D17), the others are cut in 10 ms, and the
 * slot holds for the longest; none: the slot is cut (couperSlot). */
void switchSlots(int8_t from, uint8_t to, const HandOver& h, float releaseS,
                 float delayS, float attackS, float sustain,
                 const BlockEnvSpec* envs = nullptr, uint8_t nEnvs = 0, float capS = 0.0f);
/* The slot's SFZ engines (its kit `i` < KITS_PER_SLOT, -1: none) — the cue picks them (a kit that
 * goes on from the leaving cue is handed over: switchSlots). */
int8_t kitDuSlot(uint8_t slot, uint8_t i = 0);
void   fixerKitSlot(uint8_t slot, uint8_t i, int8_t moteur);
/* An SFZ engine no slot holds, -1 if none (there are two per slot: never, unless the API asks
 * for more). */
int8_t moteurKitLibre();
/* THE SLOT'S AUDIO INPUT (AudioIn.h): the block that plays it (0: none), its gain (its fader:
 * fixerGainBloc), which of the input's sides — cue keys `ain=<block>;aingain=<g>;ainsrc=<0..3>`. */
enum : uint8_t { INPUT_STEREO = 0, INPUT_LEFT = 1, INPUT_RIGHT = 2, INPUT_MONO = 3 };
void   setSlotInput(uint8_t slot, uint32_t bloc, float gain, uint8_t src);
/* The slots, for /api/audio/status: state, envelope level and target, what is armed. */
String etatSlots();
/* THE CAPTURE OF WHAT GOES TO THE DAC (diagnostics, §210): `frames` stereo frames
 * from the next block on, into PSRAM; `capture` gives them back (`finie` when the
 * count is reached). What the DAC receives — after the volume and the gate. */
bool armerCapture(uint32_t frames);
bool capture(const int16_t*& data, uint32_t& frames, bool& finie);

// Bip de test : fréquence en Hz, durée en ms. 0 Hz = silence immédiat.
void testTone(float hz, uint32_t ms);

// Coupe le son IMMÉDIATEMENT : porte de silence sur la sortie I2S — un
// instrument qui ignore le note-off (une voix à LPG) se tait aussi. Voir le .cpp.
void couperSon();

// PLAY : ouvre la porte. Le moteur reste charge — « silence, mais moteur prêt ».
void ouvrirSon();

/* The card's output gain (MESURES §369), linear 0..4, 1 by default: the Dispositif's fader and mute
 * for this card, after everything, ramped over a block. Not kept across a restart. */
void setOutputGain(float g);
float outputGain();

int moteurActif();              // le diagnostic de la porte des notes (§208)

/* Moteur : -1 = le sinus interne (le bip de test, les notes sans lecteur), -2 = le lecteur et ses
 * instruments (setSampler). Plaits est un external (MESURES §414), un instrument comme un autre.
 * setEngine(-1) arrête ce qui joue ; aucun autre moteur. RIEN N'EST MÉMORISÉ ICI (MESURES §187) : le
 * moteur que la carte charge au démarrage se déduit des cues de la composition ouverte. */
bool setEngine(int moteur);
int  engine();

// Lecteur d'échantillons — l'équivalent embarqué de play-sf : l'échantillon vit
// en PSRAM, il cohabite donc avec le service de l'interface sans le dégrader.
// Voir SampleStore.
bool setSampler(const char* nom, String& raison, int8_t slot = -1);
// setEngine() appelle cette fonction en interne quand on quitte le mode
// échantillon — y compris depuis le chemin des cues.
void arreterSampler();
bool samplerActif();
/* Un fichier vient d'arriver dans storage (televersement), ou d'en partir : le
 * magasin en PSRAM suit, sans rien couper d'autre que ce son-la (§177). */
bool echantillonArrive(const char* nom, String& raison, bool fromSdCard = false);
void echantillonParti(const char* nom);
/* ONLY THE EMPLOYED SOUNDS ARE IN PSRAM (SampleStore.h). `settleSounds`: the cues changed, a composition
 * opened, something took or left a sound — loads what is missing, parks what nobody uses. Any task: the work is
 * the storage task's and the sd-card task's (`settleSdSounds`). `soundsTick`: from the loop, tries again what
 * a voice held. `soundHeld`: a keyboard, a clip, a waiting start or the listening voice names it now. */
void settleSounds();
void settleSdSounds();
void soundsTick(uint32_t nowMs);
void soundsCueArrived();             // what the cue before held, and no cue names, is parked within a second
bool soundHeld(const char* nom);
/* A sound of the card about to be listened to, or drawn: in memory when this returns true (storage: read now,
 * the caller waits 30 to 70 ms; SD: a stream if it is not loaded). Kept until the next one, or stopPreview. */
bool bringForListening(const char* nom);
/* declencherEchantillon, or — the sound is still being loaded — as soon as it is there: for a gesture or a
 * cue, never from the audio task. Given up after 3 s, a STOP, or once its cue has left. */
bool startWhenReady(const char* nom, bool boucle, float gain, uint32_t bloc, int8_t slot = -1);
/* `play-sf` : demarre a l'ARRIVEE SUR UNE CUE, a la hauteur du fichier, et
 * boucle si la cue le demande. Ni clavier ni transposition — c'est son
 * comportement d'origine cote navigateur (un BufferSource avec `loop`). */
/* Declenche UN echantillon NOMME sur une voix libre (la plus ancienne sinon).
 * `demiTons` = 0 : a la hauteur du fichier — le cas de play-sf sur cue.
 * HUIT VOIX : mesure a ~380 cycles/echantillon la voix, sur 5 000 de budget,
 * soit 62 % a huit. Deux pistes instrument avec deux sons en meme temps sont
 * donc possibles — elles ne l'etaient pas, le lecteur etant monophonique et le
 * magasin ne tenant qu'un echantillon. */
/* `bloc` : l'identifiant du bloc de la composition qui l'a lance, 0 = aucun —
 * c'est par lui que fixerGainBloc() retrouve la voix pendant qu'elle joue.
 * `velo` : la part de la velocite (1 sur cue) ; la voix sonne a velo x gain. */
/* `slot` (§212): the cue slot the voice plays in — -1, the cue that plays. */
bool declencherEchantillon(const char* nom, bool boucle = false,
                           float gain = 1.0f, float demiTons = 0.0f,
                           uint32_t bloc = 0, float velo = 1.0f, int8_t slot = -1);
/* LE VOLUME D'UN BLOC PENDANT QU'IL JOUE (MESURES §165) : toutes ses voix y
 * glissent en ~10 ms, et le clavier le prend si le bloc est le sien. Rend le
 * nombre de voix touchees — 0 : le bloc ne joue pas, ce n'est pas une erreur. */
/* `slot` (§274): only what plays in that cue slot — an automation curve drives its cue's block,
 * not the same block still sounding in the other slot; -1, everywhere. `instant`: the voices take
 * it at once, without the glide (a curve at the cue's start). */
uint8_t fixerGainBloc(uint32_t bloc, float gain, int8_t slot = -1, bool instant = false);
/* Le bloc que le clavier joue en mode MIDI, et son volume. */
void fixerClavier(uint32_t bloc, float gain, int8_t slot = -1);
/* LES VU-METRES DES PISTES DE L'APP (MESURES §169) : un onglet ecoute-t-il ?
 * (sans lui, les voix ne mesurent rien) ; puis les cretes par bloc depuis la
 * derniere lecture, apres le volume de sortie, remises a zero. Rend le nombre
 * de blocs ecrits, au plus `max`. 32 767 = pleine echelle. */
void fixerMesureVu(bool oui);
uint8_t releverCretes(uint32_t* blocs, uint16_t* cretesG, uint16_t* cretesD, uint8_t max);
/* WHERE EACH SAMPLE BLOCK READS (MESURES §278): for every block a sample voice plays, its newest
 * voice's place in its sound — or in its clip's selection — in thousandths. The app draws a play
 * bar from it. Read without a lock: a torn position is a wrong frame for one tenth of a second. */
uint8_t readPositions(uint32_t* blocks, uint16_t* permille, uint8_t max);
void arreterEchantillonNomme(const char* nom);   // ce que CETTE cue avait lance
/* Toutes les voix — ou, `listesComprises` faux, toutes SAUF celles des play
 * list : une cue qui arrive laisse poserListes() decider des siennes (une
 * liste qui continue d'une cue a l'autre continue de jouer). */
void arreterEchantillon(bool listesComprises = true);
/* THE LISTENING PATH (MESURES §251-252): the file browser listens to one sound of the board, to
 * prepare a performance — whole, at its own pitch and level, on a voice of its OWN, outside both
 * cue slots: no envelope, no effect, no cue change touches it, and the general STOP does not
 * silence it (it is mixed after the STOP's gate; the output volume applies). It plays stopped as
 * well as during a cue, whatever engine the cues name. A long sound of the SD is read as a stream
 * (a stream of its own, without a head: preparing tolerates its first tens of ms of silence). A
 * new sound replaces the previous one; stopPreview() silences it in 5 ms. `startMs`: from that
 * point of the sound (§253, a click in the waveform; past its end: from its start). `durationMs`:
 * how long the WHOLE sound lasts. False, with the reason: absent, or refused at its arrival. */
bool previewSound(const char* name, uint32_t startMs, uint32_t& durationMs, String& reason);
void stopPreview();
/* A SOUND THE CARD DOES NOT HOLD, heard on its outputs (MESURES §490): the sound editor of the app sends
 * what it hears — a selection, an effect being tried — and the card plays it on the listening path's
 * terms: after the STOP's gate, outside the cues. PSRAM only, nothing is kept: the memory goes back once
 * it is over. `startListening` takes `buf` over (allocated by listenBuffer, its PCM filled in). */
struct ListenBuffer {
  uint32_t frames, rate;      // of the PCM, 16-bit, interleaved
  uint8_t  channels;
  bool     loop, keep;        // keep: goes on from where the one before it was (an equalizer being turned)
  int16_t  pcm[1];
};
constexpr size_t LISTEN_MAX = 2 * 1024 * 1024;       // bytes of PCM
ListenBuffer* listenBuffer(size_t pcmBytes);         // null: no room (256 KB of PSRAM always stay free)
void startListening(ListenBuffer* buf);
void stopListening();
void serviceListening();                             // the loop: gives the memory back
/* THE KIT EDITOR IS OPEN, the transport stopped: the kit it armed answers the keys all the same. The next
 * STOP ends it (the app asks again); a cue does not need it. */
void listenToKit(bool on);
/* A measured cue's click (§329): one short blip in the next audio block, higher and louder for the
 * first beat of a bar. From any task: it only leaves a byte. */
void click(bool accent);

/* ── LES PLAY LIST (MESURES §196) ──────────────────────────────────────────
 * Une variante de playlist~ (Max) : une liste de CLIPS — un son, une
 * selection, une boucle — dont UNE NOTE choisit lequel joue, un a la fois.
 * La note du clip 1 (`lnote`) joue le clip 1, la suivante le clip 2… ; celle
 * juste en dessous arrete la liste (le « 0 » de playlist~). Un clip qui en
 * coupe un autre le fait taire en 5 ms (sans claquement). A la fin d'un clip,
 * `lsuite` : 0 s'arreter, 1 enchainer le suivant, 2 enchainer et reboucler —
 * l'enchainement se fait dans la tache audio, sans trou. La velocite ne compte
 * pas ; un note-off ne coupe rien.
 *
 * Les listes arrivent ECRITES comme dans une ligne de cue, en champs
 * positionnels : listes separees par des virgules, clips par des barres —
 * deux signes qu'aucun nom de son ne peut porter (SampleStore::nomValide) :
 *   liste=a.wav/b.wav,c.wav;lbloc=12,15;lnote=60,72;lsuite=1,0;
 *   lgain=0.800,1.000;ldebut=0/1.5,0;lfin=0/12.25,0;lboucle=0/1,0
 * Un clip sans son garde sa place : son RANG dit sa note. Secondes ; fin 0 =
 * jusqu'au bout. `lnote`, `lsuite`, `lgain` : une valeur vaut pour les listes
 * suivantes ; `lbloc` sans completion (l'etiquette des voix, pour le volume).
 *
 * Elles vivent en PSRAM, en deux exemplaires : on ecrit celui que la tache
 * audio ne lit pas, elle l'adopte au debut d'un bloc — jamais une memoire
 * qu'elle lit n'est reecrite sous elle. Aucune lecture en flash : les sons
 * sont tous en PSRAM. */
constexpr uint8_t CLIPS_MAX  = 32;    // clips par liste
/* Les listes d'une CUE — toutes, a la place des precedentes. Une liste dont
 * le bloc etait deja arme (une chaine de cellules : meme bloc d'une cue a la
 * suivante) garde le clip qui joue ; les autres se taisent. Vide : aucune. */
/* `slot` (§212): the cue slot of these lists (-1: the cue that plays). `garder`: the slot of
 * the cue in its Release — its lists the arriving cue does not continue stay armed in their
 * slot, playable, until it is drained (-1: none). */
void poserListes(const String& params, int8_t slot = -1, int8_t garder = -1);
/* "Preload": the heads of the streamed clips of the marked lists of the NEXT cue, read ahead. */
void preloadLists(const String& params);
/* An armed list's heads: streamed clips, ready heads, clips WITHOUT a head (they will not play). */
bool headsState(uint32_t bloc, uint8_t& streamed, uint8_t& ready, uint8_t& without);
/* LE CHEMIN VIVANT : la liste d'UN bloc (memes cles, une liste), a la place
 * de celle du meme bloc — ou ajoutee. Sans aucun son, elle est retiree. Rend
 * le nombre de clips (-1 : `lbloc` manque, ou plus de place), et dans
 * `absents` les sons que la carte n'a pas, separes par des virgules. */
/* `streamedClips`, `clipsWithoutHead`: of the list just posed, the clips read as streams and
 * those that will NEVER get a head (budget full) — they will not play, and the caller must be
 * able to say so. */
int poserListe(const String& params, String& absents, uint32_t& bloc,
               uint8_t* streamedClips = nullptr, uint8_t* clipsWithoutHead = nullptr);
/* Joue le clip k (1..n) de la liste du bloc — 0 l'arrete. Le meme effet
 * qu'une note, passe par la file de la tache audio. Faux : pas de liste
 * armee pour ce bloc, ou clip k sans son. */
bool jouerClip(uint32_t bloc, uint8_t k);
/* L'ETAT DES LISTES ARMEES : bloc, clip qui joue (0 : aucun), nombre de
 * clips. Rend leur nombre, au plus `max` — ou -1 si un ecrivain les tient et
 * que `attendre` est faux : la boucle ne doit jamais attendre le web.
 * `generationListes()` change a chaque depart, fin, arret ou nouvelle liste :
 * c'est elle qui fait annoncer (Activite, NIDMI_LISTE). */
int etatListes(uint32_t* blocs, uint8_t* clips, uint8_t* nombres, uint8_t max, bool attendre = true);
uint32_t generationListes();
/* QUI DECLENCHE. `true` (defaut) : la cue, a la hauteur du fichier — l'original.
 * `false` : le clavier, transpose par la note. Les deux marchent ; c'est le bloc
 * qui tranche, par son interrupteur Cue/MIDI (`oncue` dans la cue). */
void fixerDeclenchementSurCue(bool surCue, int8_t slot = -1);
bool declenchementSurCue();
/* THE KEYBOARD'S POLYPHONY (MESURES §219), cue key `keypoly`: at most `n` of its voices sound
 * (1..VOIX_MAX); a note beyond silences its oldest in 5 ms. A voice per note up to the card's
 * eight was the processor's ceiling, and a fast roll on long sounds reached it. */
constexpr uint8_t KEYBOARD_POLY_DEFAULT = 4;
void     setKeyboardPoly(uint8_t n, int8_t slot = -1);
uint8_t  keyboardPoly();
uint32_t keyboardBlock();             // the block the keyboard of the cue that plays is (0: none)
const char* samplerNom();

/* ── VOLUME DE SORTIE, 0..1 ────────────────────────────────────────────────
 * La carte n'en avait aucun. Le volume de piste vivait donc uniquement dans le navigateur, et une
 * composition qui baisse un fader sonnait a plein sur la carte — autrement dit
 * le fader n'etait qu'un reglage de repetition (MESURES §96.4).
 *
 * Applique sur l'entrelace juste avant la porte de silence, donc AVANT la
 * mesure de crete : « niveauCrete » continue de dire ce qui part reellement
 * vers le DAC, ce qui est tout l'objet de cette mesure.
 * A 1.0 exactement, la boucle de multiplication est sautee — le cas courant ne
 * paie rien. */
void  setVolume(float v);       // borne a [0,1]
float volume();

/* DEPUIS COMBIEN DE TEMPS LA SORTIE EST MUETTE (MESURES §155), en ms :
 * depuis le dernier bloc dont la crete depassait ≈ −60 dBFS. UINT32_MAX quand
 * le moteur ne tourne pas. Leger — un millis() et une soustraction : se lit a
 * chaque tour de boucle. Sert a ne faire, pendant le spectacle, ce qui arrete
 * les coeurs (une ecriture en flash qui efface une page : 43 ms) que la ou
 * rien ne s'entend. */
uint32_t silenceDepuisMs();

/* Les notes que la file vers le son n'a pas pu prendre, meme apres 10 ms
 * d'attente (§170) : 0 attendu. Publie par /api/audio/status. */
uint32_t notesPerdues();

/* LE MOMENT D'ECRIRE EN FLASH (MESURES §155, §156, §170). Une ecriture qui
 * efface une page arrete les deux coeurs ~45 ms, plus que les 30 ms d'avance
 * du DMA : ce qui peut attendre attend donc que la sortie soit muette depuis
 * 0,5 s — ET qu'aucun message MIDI ne soit passe depuis 0,5 s : une note
 * arrivee pendant l'ecriture partait en retard d'autant (§170). */
constexpr uint32_t SILENCE_POUR_LA_FLASH_MS = 500;
bool silencePourLaFlash();

/* Le pire aller-retour d'un bloc audio depuis le dernier appel, en µs (et
 * remise a zero). Un bloc dure 2,5 ms ; le DMA en garde 30 d'avance par defaut (setLatency). Sert a
 * mesurer ce qu'un geste coute a l'audio sans attendre qu'il decroche.
 * `renduUs` : la part de ce bloc passee a le rendre — le reste est l'attente
 * du DMA dans i2s.write(). */
uint32_t pireBlocEtRaz(uint32_t* renduUs = nullptr);
/** A block is LATE when its round trip (rendering + handing to the DMA) passes this: two thirds of the latency. */
uint32_t lateBlockMs();
/** THE LATENCY of the output, ms — the open composition's (`# latency=` in its cues; MESURES §526): 60, 30, 20, 15 or 10.
 *  Counts at once if nothing sounds and no cue plays, else as soon as that is so (serviceLatency, the loop). */
void setLatency(uint32_t ms);
uint32_t latencyWanted();
/** THE SOUND ON THE CLOCK (MESURES §527), the composition's too: what follows the master's clock — a dated GO, clock(),
 *  grid(), the click — is done this much early, so that it is HEARD on time. 0 when not asked. */
void setClockLead(bool on);
int64_t clockLeadUs();
void serviceLatency(bool cuePlays);
/** Holes in the sound since the start: the DMA found nothing to play, 2.5 ms each. */
uint32_t starved();
/** The worst block since the last call, for the health log (§362): its round trip, its rendering, and a
 *  block's duration, µs. Its own pair: pireBlocEtRaz's readers are not disturbed. HealthLog only. */
void worstBlockForHealth(uint32_t& roundUs, uint32_t& renderUs, uint32_t& blockUs);

/* Les deux sondes du decrochage, depuis le dernier appel (et remise a zero) :
 * le plus grand ecart entre deux fins de tampon DMA, leur nombre, et le plus
 * grand ecart entre deux tics du coeur 1. Tics reguliers mais fins de tampon
 * absentes : le DMA s'est arrete. Les deux absents : le coeur 1 ne recevait
 * plus ses interruptions (MESURES §161). */
void sondesEtRaz(uint32_t& pireEcartEofUs, uint32_t& finsDeTampon, uint32_t& pireEcartTicUs);

/* La plus longue suspension de l'ordonnanceur du coeur 1 depuis le dernier
 * appel (et remise a zero), l'appel de la boucle en cours quand elle a
 * commence, et la tache en cours quand elle a fini. */
void sondeSuspensionEtRaz(uint32_t& pireUs, const char*& section, TaskHandle_t& tache);

/* Le pire retard de la garde d'election depuis le dernier appel (et remise a
 * zero), en µs. En retard elle aussi pendant un decrochage : c'est tout le
 * coeur 1 qui n'elisait plus ; a l'heure : c'est le reveil de l'audio. */
uint32_t gardeRetardEtRaz();

/* L'ecrivain ANNONCE son ecriture — faite en silence, par la regle ci-dessus.
 * Les blocs rendus en retard pendant qu'elle a lieu sont comptes deux fois :
 * dans `sousAlimentations` (ils ont eu lieu) et dans `retardsEcritures` (rien
 * ne s'est entendu). Le voyant « decrochages » ne compte que la difference. */
void ecritureFlashDebut();
void ecritureFlashFin();

// Métrologie — répond à la question §12.7 de CONVERGENCE_NIDMI.md : combien de
// tas reste-t-il réellement une fois WiFi + serveur async + app embarquée en
// place ? Le plus gros bloc contigu compte autant que le total.
struct Metriques {
  bool     demarre;
  uint32_t heapAvantInit;      // 0 tant que le moteur n'a jamais démarré
  uint32_t heapApresInit;
  uint32_t heapLibre;          // interne, à l'instant de l'appel
  uint32_t heapPlusGrosBloc;   // interne contigu
  uint32_t psramLibre;
  uint32_t sampleRateReel;     // ce que l'I2S a vraiment obtenu (pas d'APLL sur S3)
  uint32_t blocsRendus;
  uint32_t sousAlimentations;  // blocs rendus en retard (indicateur de craquement)
  uint32_t retardsEcritures;   // dont : pendant une ecriture flash volontaire, en silence
  int      moteur;             // -1 sinus, -2 le lecteur
  uint32_t cyclesParEch;       // coût mesuré du rendu, en cycles/échantillon
  uint32_t heapMiniJamais;     // plancher du tas depuis le boot — LE chiffre qui
                               // dit si l'on est mort d'épuisement mémoire
  int      causeReset;         // esp_reset_reason() : panique ? chien de garde ?
  const char* causeResetTexte;
  uint8_t  bootEssais;         // plantages consécutifs après restauration (RTC)
  bool     bootCoupe;          // restauration coupée : garde-fou atteint
  bool     silence;            // porte de silence fermée (STOP)
  uint16_t niveau;             // crête réellement envoyée au DAC (0 = muet)
  uint8_t  derniereNote;       // dernière note jouée (255 = aucune)
};
Metriques metriques();

/* Pourquoi ce demarrage — le texte de /api/audio/status « reset_reason ». */
const char* causeResetTexte();

/* Les trois compteurs du son, et rien d'autre : metriques() parcourt le tas.
 * Pour le journal qui survit au redemarrage, a chaque quart de seconde (§162). */
void compteursSon(uint32_t& blocs, uint32_t& retards, uint32_t& retardsEcritures);

}  // namespace AudioEngine
