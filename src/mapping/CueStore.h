// CueStore / CueEngine — le systeme de cues SUR LA CARTE.
//
// Condition du headless : une carte deployee n'a pas de navigateur pour lui
// dire quelle cue jouer. Elle doit tenir sa propre liste, la parcourir, et
// appliquer a chaque cue ce qui la definit : un script .nms, et — si la carte
// a de l'audio — un moteur et ses reglages.
//
// FORMAT (une cue par ligne, cues.txt de la composition OUVERTE — MESURES §186) :
//     nom | duree_s | scripts | engine | params_audio | params_script | env
//   duree 0        = attendre un GO (cue infinie)
//   scripts        = les .nms de la CHAINE, separes par des virgules : la
//                    position dit le maillon (« a.nms,,b.nms » met a.nms au
//                    premier, libere le deuxieme, met b.nms au troisieme).
//                    Vide = passage direct du MIDI, chaine entierement liberee.
//   engine -1      = pas d'audio  (une carte sans audio n'ecrit que ca)
//   params         = "harmonics=0.2;timbre=0.5", facultatif
//   env            = "harmonics:0.1,0.2,...;volume:1.0,0.9,...", facultatif ; a block's
//                    after "@" (§271) : "gain@12:..." (son volume), "lp_cutoff@40:..." (son effet)
//
// LES ENVELOPPES SONT REECHANTILLONNEES PAR L'APP, pas evaluees ici.
// Une enveloppe y est une liste de points PLUS des courbes de Bezier par
// segment, etendue sur plusieurs cues avec des zones ponderees par la largeur
// et la duree de chacune. Reecrire cela en C++ serait une seconde
// implementation a faire diverger — et la carte n'a rien a y gagner.
// L'app sait evaluer la courbe : elle echantillonne la portion qui concerne
// CETTE cue et n'envoie que des nombres. On interpole lineairement entre eux
// sur la duree de la cue. La carte ne connait donc ni Bezier ni disposition
// multi-cues, et l'app reste seule maitresse de la forme.
// Les lignes vides et celles commencant par '#' sont ignorees.
//
// POURQUOI PAS DU JSON : le firmware n'a pas de bibliotheque JSON (il parse a
// la main partout ailleurs), et surtout le budget de tas interne est d'environ
// 11 ko (MESURES.md §15). Un format ligne se lit en STREAMING, sans document
// intermediaire.
//
// LA LISTE VIT EN PSRAM (MESURES §157), pas dans le tas interne — dont le
// budget interdisait de la garder, et qui la faisait relire de storage a chaque
// changement de cue. Le texte entier y est tenu, lu de la memoire a chaque GO ;
// ecrireTout() le rend aussitot et ne l'ecrit en flash qu'au premier silence
// (src/config/EcrituresDifferees.h) : l'ecriture qui efface arrete l'audio.
// Seule la cue ACTIVE est decodee (struct Cue) ; les autres restent du texte.
#pragma once
#include <Arduino.h>

namespace Cues {

struct Cue {
  String  nom;
  float   duree   = 0.0f;    // secondes ; 0 = infinie (attend un GO)
  /* Les noms de fichiers .nms de la chaine, separes par des VIRGULES — la
   * position dit le maillon, une position vide le libere. "" = aucun script.
   * Une seule valeur reste donc valide : elle occupe le premier maillon. */
  String  script;
  int     engine  = -1;      // -1 = pas d'audio
  String  params;            // "cle=valeur;cle=valeur"
  String  paramsScript;      // reglages du .nms, meme format ("semitones=12")
  String  env;               // enveloppes : "param:v0,v1,...;param2:..." (cf. plus bas)
};

// ── Magasin ───────────────────────────────────────────────────────────────
bool   monter();
/* La composition ouverte a change (Repertoire::ouvrir) : sa liste et « la liste
 * boucle » se relisent, la tete revient sur la premiere cue. Le transport doit
 * etre arrete avant (NiDMI.cpp s'en charge). */
void   recharger();
int    nombre();                       // compte les lignes utiles
bool   lire(int index, Cue& sortie);   // decode la cue N (texte en PSRAM)
/* LE MOTEUR QUE LA COMPOSITION EMPLOIE (MESURES §187) : celui de la premiere
 * cue qui en nomme un — -2 le lecteur d'echantillons, et `son` le premier son
 * qu'elle nomme (le clavier le jouera) ; -1
 * aucun. DEDUIT de la liste, jamais memorise a cote : c'est ce que la carte
 * prepare au demarrage et a chaque ouverture d'une composition. */
int    moteurEmploye(String& son);
/* Every sound the cues name (sample=, liste=), as "|a.wav|b.wav|": what is kept in PSRAM (SampleStore.h). */
void   employedSounds(String& out);
bool   ecrireTout(const String& contenu);
String contenu();                      // le fichier brut, pour l'app

// ── Transport ─────────────────────────────────────────────────────────────
void  demarrer();          // PLAY : active la cue courante et lance le decompte
void  arreter();           // STOP : ferme la porte de silence, decompte a plat
/* PAUSE : gele le TEMPS, pas le SON. Le decompte, l'automation d'enveloppe,
 * l'enchainement et l'horloge des scripts s'arretent ; la porte de silence,
 * elle, ne bouge pas — une note tenue reste tenue, un echantillon continue.
 * demarrer() reprend la ou l'on en etait, sans recharger la cue.
 *
 * Deux dettes reglees d'un coup. L'app avait sa propre pause, locale : elle
 * affichait « arrete » pendant que la carte continuait de jouer. Puis la carte
 * a eu la sienne, mais elle coupait le son — « pause » n'etait qu'un arret qui
 * se souvenait de l'heure. Un sequenceur, une pause, et c'en est une. */
void  pauser();
void  suivant();           // GO   : cue suivante — la premiere apres la derniere si la liste boucle, rien sinon
/* Where the last cue applied spent its time: "ms/ms of processor: step ms/ms …" (/api/diag/gigue, §505). */
const char* lastApplied();

/* THE DATED GO (PROPOSITION_HORLOGE.md §6.4): what goto (`index` ≥ 0) or GO (`index` = -1) does, at
 * `dueLocalUs` — the instant the master asked for, in this card's time. Kept by the sequencer, done
 * by its loop on time (to its millisecond), the cue's count rebased on the instant itself. A later
 * dated GO replaces it; STOP forgets it. `play`: stopped, cue N is played (goto's `play=1`). */
bool  gotoAt(int index, bool play, int64_t dueLocalUs);
void  precedent();         // cue precedente (la derniere avant la premiere si la liste boucle)
bool  aller(int index);    // saut direct
/* A GO by hand to cue N (§329): held for the barline when the cue that plays is measured and asks
 * for it — like suivant() ; otherwise the jump, at once. */
bool  go(int index);
/* THE ARMED CUE (MESURES §431): the cue GO plays, and the one the card PREPARES while this one plays
 * — its externals loaded, its kits read, its play lists' heads. By default the next in the list; the
 * cue's own `next=N`; armed by a script (s("sys.armcue", N)) or the app (POST /api/cues/arm). -1:
 * back to the cue's own next one. False: out of the list. */
bool  armer(int index);
int   armee();             // the armed cue, -1 none (the end of a list that does not loop)
/* A jump to a cue whose externals are not loaded WAITS (§431): the cue that plays goes on, then the
 * cross-fade starts — at most 3 s. The cue it waits for, -1 none. */
int   enAttente();
/* The cue that plays, the armed one, a jump's target (-1: none) — lock-free, for the externals. */
void  preparedIndices(int out[3]);
bool  placeHead(int index);   // the head on cue N, nothing applied: the next PLAY plays it (resume after a crash, §244)
void  boucle();            // appelee par nidmi_loop : avance les cues minutees

// ── Options du transport (MESURES §181) ──────────────────────────────────
/* LA LISTE BOUCLE : apres la derniere cue, la suivante est la premiere — pour
 * GO (l'app, un bouton : s("sys.nextcue")) comme pour l'enchainement minute.
 * Sans elle, la fin de liste ARRETE (comportement d'origine). */
void  fixerBoucle(bool oui);
bool  boucleActive();
/* LECTURE AU DEMARRAGE : la carte lance la cue 1 seule, a chaque allumage —
 * l'instrument headless qu'on branche et qui joue. Sautee apres des plantages
 * consecutifs (le garde-fou coupe la restauration : la lecture pourrait etre
 * la cause) et sur un demarrage a vide. */
void  fixerLectureAuDemarrage(bool oui);
bool  lectureAuDemarrage();
/* Deux options, deux proprietaires (CONVERGENCE §9.7) : « la liste boucle »
 * est la forme de la PIECE — elle vit dans la composition, options.txt ; « la
 * lecture au demarrage » est le comportement de la CARTE — elle vit en NVS
 * (« nidmi-cues »), dans l'interface. Elles valent tout de suite et se
 * memorisent au silence (Differe, §157). Lues au demarrage. */
void  restaurerOptions();

/* L'ETAT DU TRANSPORT, pour r("sys.…") : le rappel est appele a CHAQUE
 * changement — lecture, pause, cue, liste, options —, pas par sondage : un
 * bouton qui fait GO voit r("sys.cue") changer au tour suivant. `suivante` :
 * l'index de la cue que GO jouerait, -1 s'il n'y en a pas (fin de liste). */
struct Etat {
  bool lecture, pause, boucle, auDemarrage;
  int  index, suivante, nombre;   // suivante: the ARMED cue (§431)
  int  attente = -1;               // a jump's target that waits for its externals, -1 none (§431)
  /* A measured cue that plays (§329), said again on each beat: its tempo in quarter notes, one
   * beat of its signature in ms, its bar and its beat from 1. All 0 otherwise. */
  float bpm, beatMs;
  int   bar, beat;
};
void  surChangement(void (*rappel)(const Etat&));
void  annoncerEtat();      // republie l'etat (au demarrage, apres une liste)

bool  enLecture();
bool  enPause();           // gelee — DIFFERENT d'arretee, et le son y coule encore
int   indexCourant();
float restantSec();        // temps restant sur la cue courante (0 si infinie)
/* THE MEASURED CUE (§329): seconds since its first barline (0: not measured, or stopped), whether
 * it holds a GO for a barline, and both as the tail of a transport answer's JSON. */
float  elapsedSec();
bool   goHeld();
String meterJson();
/* The measured cue that plays, for the grid of grid() (src/sync/Beat): its first barline (local
 * µs), one beat, its signature. False when none plays (stopped, paused, not measured). Lock-free:
 * a snapshot the sequencer publishes each turn — the scripts read it under their own lock. */
bool   meterGrid(int64_t& bar0Us, double& beatUs, uint8_t& num, uint8_t& den);
/* The MIDI clock and the click of the cue that plays, said when due (§524). MidiTask ONLY. Returns when the next one falls,
 * esp_timer µs; INT64_MAX: none. */
int64_t servePulses(int64_t nowUs);
/* THE FORM, for cue() of the scripts: the latest start of a cue (`value` = its number from 1) or stop
 * (0), its sequence number (0: none yet) and when (millis). Lock-free. */
bool   formEvent(uint32_t& seq, int& value, uint32_t& atMs);
/* When the cue that plays started, on this card's clock (µs) — a dated GO's own date, moved by a pause. `seq`: one more at each
 * start, written even when it answers false (nothing plays). From any task, without the sequencer's lock. */
bool   cueStart(uint32_t& seq, int64_t& localUs);

/* THE POLYPHONY OF A BLOCK, live (MESURES §220) — the inspector bar's « Voix », for every engine:
 * the block's instrument in the cue that plays — its play-sf keyboard (1..8), its SFZ kit (1..32),
 * False: no instrument of that cue is the block's. */
bool setBlockVoices(uint32_t bloc, int voices);

}  // namespace Cues
