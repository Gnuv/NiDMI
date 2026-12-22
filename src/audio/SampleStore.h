/*
 * SampleStore — les échantillons du boîtier : stockage flash, lecture PSRAM.
 *
 * Deux mémoires, deux rôles, et c'est le point du fichier :
 *
 *  - LittleFS sur la partition de fichiers, `storage` (1,56 Mo ; « mapfs »,
 *    1 Mo, jusqu'au §185 des mesures). C'est la persistance :
 *    ce qu'on téléverse survit au redémarrage et à l'OTA.
 *
 *  - PSRAM pour la lecture, partagée avec les kits SFZ et les externals : seuls
 *    les sons qu'emploie la composition ouverte y sont (plus bas). La PSRAM est trop lente pour
 *    du DSP au coup par coup (MESURES.md §4), mais parfaitement adaptée à un
 *    échantillon lu séquentiellement : la tâche audio y puise bloc par bloc.
 *
 * On ne lit JAMAIS la flash depuis la tâche audio : un accès LittleFS peut
 * bloquer le temps qu'un cache s'aligne, et ça s'entendrait. Le fichier est
 * copié en PSRAM au chargement.
 *
 * THE SD CARD (SdCard, component `sd_spi`) is a third place: its sounds
 * `/samples/*.wav` are read into PSRAM like those of storage, in the same store
 * and under their base name — but by the card's task, not ours (MBs over SPI,
 * in chunks). A name that storage already holds wins. Sounds too long for PSRAM
 * are STREAMED (SdStream.h) and keep only their header here.
 *
 * Coût en RAM interne : quelques centaines d'octets — c'est ce qui permet au
 * lecteur d'échantillons de cohabiter avec le service de l'interface sans la
 * dégrader.
 */
#pragma once
#include <Arduino.h>
#include <FS.h>

namespace SampleStore {

// Le dossier des sons dans storage — declare ici, lu par l'explorateur (FichiersAPI).
constexpr const char* DOSSIER = "/samples";

// Montage paresseux de storage (formatage si vierge). Sûr à appeler souvent.
bool monter();
bool estMonte();

size_t espaceTotal();
size_t espaceUtilise();

// Liste JSON des échantillons présents : [{"name":…,"bytes":…}, …]
String listerJson();

// Écriture par fragments (le corps d'un POST arrive en morceaux). UN
// téléversement à la fois, tenu par `qui` (la requête qui l'a ouvert) : les
// autres fonctions n'agissent que pour lui. ecrireFin() referme, puis refuse
// — et RETIRE — un fichier que le lecteur ne saurait pas jouer (écriture
// incomplète, pas un WAV PCM 16 bits) : il était accepté, listé, marqué ●, et
// ne sonnait jamais (MESURES §177). ecrireAbandon() : la requête est partie
// avant la fin, le fichier à moitié écrit s'en va avec elle.
constexpr size_t NOM_MAX = 48;          // nul final compris
/* UN NOM QU'UNE CUE PEUT PORTER (§179). La ligne de cue sépare ses champs par
 * `|`, ses réglages par `;` et `=`, ses sons par `,` : un son nommé « a,b.wav »
 * se téléversait, et aucune cue n'aurait jamais pu le jouer. Refusés aussi : ce
 * qui casserait un chemin ou du JSON (`/`, `\`, `"`), les caractères de
 * contrôle, le vide, et au-delà de NOM_MAX - 1. */
bool nomValide(const char* nom, String& raison);
/* `total`: the size the request announces. A sound that storage cannot hold is refused BEFORE a
 * byte is written (§254): each 4 KB written costs a late audio block (§177), and a long sound used
 * to be written until the flash was full, then refused. The new file is written beside the old
 * one, renamed at the end: the old one's place is not counted. */
bool ecrireDebut(const void* qui, const char* nom, size_t total);
bool ecrireMorceau(const void* qui, const uint8_t* donnees, size_t taille);
bool ecrireFin(const void* qui, String& raison);
void ecrireAbandon(const void* qui);

bool supprimer(const char* nom);

// ── Loading into PSRAM: THE SOUNDS THE OPEN COMPOSITION USES ───────────────
//
// Every sound was loaded, once, whether a cue named it or not: storage alone could not fill the PSRAM, and
// nothing else wanted it. The kits do now: 4.7 MB of sounds left a 3.7 MB kit refused at boot, 2 MB of them
// named by no cue. So only the EMPLOYED ones are in PSRAM: those the cues of the open composition name (all
// of its cues — a jump never waits for a sound), and those something holds now (a keyboard, a clip of a list,
// the listening voice: AudioEngine::soundHeld).
//
// The others are PARKED: their header is known — listed, their length said —, their data is not in memory.
//  - from storage: not playable; loaded when something wants them (30 to 70 ms);
//  - from the SD: read AS A STREAM meanwhile, like a sound too long for PSRAM — a play list and the
//    listening voice play them at once; a play-sf waits until they are loaded.
// When the cues change, or another composition opens, AudioEngine::settleSounds() loads what is missing and
// parks what nobody uses any more — never under a voice.
#ifndef SAMPLES_MAX
#define SAMPLES_MAX 24        // storage n'en tiendra jamais beaucoup plus
#endif

constexpr int SLOTS = SAMPLES_MAX + 2;     // a sound replaced by its new version needs a place beside it

// The first time, reads what storage contains: the employed sounds into PSRAM, the header of the others.
// The following calls read nothing. Returns the number of sounds known.
uint8_t chargerTout();
// The names the cues use, asked again (Cues::employedSounds). Any task.
void refreshEmployed();
// Does something want this sound in PSRAM: a cue, or something that holds it now?
bool wanted(const char* nom);

/* WHAT IS DUE for entry i, of storage or of the SD: to be loaded, to be parked, or nothing. `settleSounds`
 * asks it, one entry after the other, in the task that may read it. */
enum class Due : uint8_t { Nothing, Load, Park };
Due  due(uint8_t i, bool sd);
bool anyDue(bool sd);
// A parked sound of storage, read into its own entry: playable once this returns true. The storage task.
bool wake(uint8_t i, String& raison);
// The loading of this one failed (its task says it): nothing waits for it any more.
void noteFailed(const char* nom);
// Parks entry i: not playable any more (storage), or a stream again (SD). Returns the entry whose PSRAM
// is to be given back (liberer) once the audio task has let it go, -1: none.
int  park(uint8_t i);
// The entry that holds this name, playable or parked; -1: the card does not have it.
int  find(const char* nom);
const char* nameOf(uint8_t i);
bool parked(uint8_t i);                        // its data is not in PSRAM though it could be
// May a play-sf start it now — or will waiting not help (absent, refused, no card)? A cue waits on it.
bool ready(const char* nom);
// Too long for PSRAM, or no room beside the others: only a play list plays it. What the app is told.
bool streamOnly(uint8_t i);
// The names of the SD CARD sounds (SdCard) that the store does not have yet, so that
// the card's task installs them one by one (installer(..., true)).
uint8_t sdSoundNames(char noms[][NOM_MAX], uint8_t max);
/* The PRELOAD ceiling from the SD: one sound, and all of them together. Beyond that, a
 * sound is streamed (SdStream.h) instead of being kept in PSRAM. */
constexpr size_t PRELOAD_SOUND_MAX = 1536 * 1024;
constexpr size_t PRELOAD_SD_MAX    = 3 * 1024 * 1024;
// A WAV header: `f` is left at the start of the data. False (and `raison`) if it is not 16-bit PCM.
bool wavHeader(File& f, uint16_t& canaux, uint32_t& freq, uint32_t& octetsData, String& raison);
/* The same from the first `held` bytes of a file of `size`; false also when they do not reach its data. */
bool wavHeader(const uint8_t* start, size_t held, uint32_t size, uint16_t& canaux, uint32_t& freq, uint32_t& octetsData,
               uint32_t& dataOffset, String& raison);
/* WHY A SOUND ON THE SD CARD WAS NOT LOADED ("PCM 16 bits requis (recu 24 bits…)"): kept so
 * that the file list can SAY it — a 24-bit file dropped on the card used to be silently absent.
 * Written by the SD-card task (SdCard), read by the web server; nullptr: no refusal on record. */
void        noteRefused(const char* nom, const char* raison);
const char* refusalOf(const char* nom);
bool    charge();                      // chargerTout() est passé : lisible() dit vrai

// ── Changer le magasin pendant que la tâche audio le lit ───────────────────
//
// Un emplacement n'est jamais réécrit sous une voix. Le son NOUVEAU va dans un
// emplacement libre ; il devient lisible (par son nom) AVANT que l'ancien du
// même nom cesse de l'être — aucun déclenchement ne tombe entre les deux.
// L'ancien est RETIRÉ : plus trouvé par son nom, plus lu (donnees() rend nul,
// ses voix se taisent au bloc suivant). Sa PSRAM ne se rend qu'avec liberer(),
// que l'appelant ne fait qu'une fois la tâche audio sortie du bloc qui a pu la
// lire (AudioEngine::echantillonArrive / echantillonParti).
//
// installer() : lit `nom` (30 à 70 ms de flash, hors verrou — `fromSdCard`: on the
// SD card, in chunks, from ITS task only) et le publie ;
// `retire` = l'emplacement de l'ancien, -1 s'il n'y en avait pas. Magasin pas
// encore chargé : rien à faire, chargerTout() le lira avec les autres.
bool installer(const char* nom, String& raison, int& retire, bool fromSdCard = false);
int  retirer(const char* nom);                 // l'emplacement retiré, -1 si absent
void liberer(int i);

uint8_t         nombreCharges();               // the sounds known, parked ones included
int             indexDe(const char* nom);      // -1 si absent
bool            lisible(uint8_t i);            // faux : retiré, ou vide
// An SD sound read AS A STREAM (SdStream): readable, with frames and a frequency — but no
// data in PSRAM (`donnees` returns null) — too long for it, or parked. `dataOffset`: the byte where the data begins.
bool            isStreamed(uint8_t i);
bool            fromSdCard(uint8_t i);   // read from the SD card, not from storage (a name storage holds wins)
uint32_t        dataOffset(uint8_t i);
const int16_t*  donnees(uint8_t i);            // en PSRAM ; nul si pas lisible
size_t          trames(uint8_t i);
bool            stereo(uint8_t i);
uint32_t        frequence(uint8_t i);          // celle du fichier, pas celle de l'I2S
size_t          octetsPsram();                 // total, tous échantillons
/* Each readable sound and what it holds in PSRAM — 0 for one streamed from the SD (its clips'
 * heads are SdStream's): JSON for GET /api/audio/memory (§235). */
String          memoryJson();

}  // namespace SampleStore
