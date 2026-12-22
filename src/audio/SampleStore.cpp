#include <functional>
#include "SampleStore.h"
#include "../config/StorageIndex.h"
#include "../config/Stockage.h"
#include "../config/EcrituresDifferees.h"
#include "../config/SdCard.h"
#include "SdStream.h"
#include "AudioEngine.h"
#include "../mapping/CueStore.h"
#include "SdClusters.h"
#include "../server/WebDebugConsole.h"
#include <LittleFS.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace SampleStore {
namespace {

constexpr const char* PARTITION = Stockage::PARTITION;
constexpr const char* BASE      = Stockage::BASE;
/* Le televersement s'ecrit A COTE, et ne prend son nom qu'une fois verifie
 * (§177) : ouvrir le fichier definitif le tronquait d'emblee — un remplacement
 * interrompu ou refuse emportait l'ancien son, et un fichier a moitie ecrit
 * etait liste pendant tout l'envoi. Hors de /samples : ni liste, ni charge. */
constexpr const char* PROVISOIRE = "/televersement.part";
/* Un televersement sans nouvelle depuis ce delai est mort sans prevenir : le
 * suivant le remplace plutot que d'etre refuse pour toujours. */
constexpr uint32_t    ABANDON_MS = 30000;
/* What storage keeps free beyond an upload: LittleFS's own blocks, and the deferred writes (§254). */
constexpr size_t      STORAGE_MARGIN = 32 * 1024;

bool   _monte = false;

/* LE TELEVERSEMENT EN COURS, et la requete qui le tient (SampleStore.h). Tout
 * ceci n'est touche que par le serveur web (async_tcp) : une seule tache. */
File        _enCours;
String      _nomEnCours;
const void* _proprietaire = nullptr;
uint32_t    _dernierMorceauMs = 0;
bool        _echecEcriture = false;
const void* _refuse = nullptr;          // la derniere requete refusee a l'ouverture...
String      _raisonRefus;               // ... et pourquoi : sa reponse le dira

/* N ECHANTILLONS, leur PCM en PSRAM pour ceux qu'on emploie. Les descripteurs vivent en
 * RAM interne — 26 x ~92 o, soit ~2,3 ko de .bss, et pas un octet du bloc
 * contigu qui decide du service web. Le PCM, lui, est entierement en PSRAM.
 *
 * QUATRE ETATS (§177) : vide (pcm nul) ; LISIBLE (`pret`) ; RETIRE (plus
 * `pret`, mais le PCM encore la : la tache audio a pu le lire au bloc en
 * cours) ; EN VEILLE (`parked`, SampleStore.h). Seul un emplacement vide se
 * remplit. */
struct Echantillon {
  int16_t* pcm    = nullptr;
  size_t   trames = 0;
  size_t   octets = 0;
  bool     stereo = false;
  uint32_t freq   = 48000;
  char     nom[NOM_MAX] = {0};
  bool     sd     = false;      // read from the SD card (SdCard), not from storage
  bool     streamed = false;    // read as a STREAM (SdStream): no data in PSRAM, pcm is null
  uint32_t dataOffset = 0;      // the byte where the data begins in the file (SD)
  volatile bool parked = false; // its data would fit in PSRAM, and is not there: storage, not `pret`; SD, a stream
  volatile bool crowded = false;// parked for want of room beside the other SD sounds, though something wants it
  volatile bool failed = false; // the last loading failed: nothing waits for it
  volatile bool pret = false;
};
Echantillon      _ech[SLOTS];
volatile uint8_t _prets  = 0;
size_t           _octets = 0;
bool             _charge = false;      // chargerTout() est passe

/* LES ECRIVAINS du magasin — chargement, televersement, suppression — passent
 * l'un apres l'autre. Les LECTEURS (la tache audio, un declenchement) ne
 * prennent rien : un emplacement ne devient lisible qu'une fois rempli
 * (`pret` pose en dernier), et ne se vide que deux blocs audio apres avoir
 * cesse de l'etre. Cree a l'initialisation statique, comme le verrou des
 * scripts : creer un mutex ne demande pas l'ordonnanceur. */
StaticSemaphore_t _tamponVerrou;
SemaphoreHandle_t _verrou = xSemaphoreCreateRecursiveMutexStatic(&_tamponVerrou);
struct Verrou {
  Verrou()  { if (_verrou) xSemaphoreTakeRecursive(_verrou, portMAX_DELAY); }
  ~Verrou() { if (_verrou) xSemaphoreGiveRecursive(_verrou); }
};

// Pas de traversée : on ne garde que le nom de base. storage est un panier plat.
const char* _base(const char* nom) {
  const char* b = strrchr(nom, '/');
  return b ? b + 1 : nom;
}
String _chemin(const char* nom) { return String(DOSSIER) + "/" + _base(nom); }
/* A .wav to read: not a hidden file. macOS puts next to every file copied to a FAT
 * card a "._name.wav" of metadata (4 KB) — never a sound. */
bool _isWav(const char* nom) {
  const size_t n = strlen(nom);
  return n > 4 && nom[0] != '.' && !strcasecmp(nom + n - 4, ".wav");
}

uint32_t _le32(const uint8_t* p) { return p[0] | (p[1]<<8) | (p[2]<<16) | ((uint32_t)p[3]<<24); }
uint16_t _le16(const uint8_t* p) { return p[0] | (p[1]<<8); }

bool _known(const Echantillon& e) { return e.pret || e.parked; }
int _index(const char* base) {
  for (int i = 0; i < SLOTS; i++)
    if (_ech[i].pret && !strcmp(_ech[i].nom, base)) return i;
  return -1;
}
int _find(const char* base) {
  const int i = _index(base);
  if (i >= 0) return i;
  for (int j = 0; j < SLOTS; j++)
    if (_ech[j].parked && !strcmp(_ech[j].nom, base)) return j;
  return -1;
}
int _vide() {
  for (int i = 0; i < SLOTS; i++) if (!_known(_ech[i]) && !_ech[i].pcm) return i;
  return -1;
}
uint32_t _dataBytes(const Echantillon& e) { return (uint32_t)(e.trames * (e.stereo ? 4u : 2u)); }
/* Is there room for `bytes` of an SD sound beside those already in PSRAM? */
bool _sdRoom(size_t bytes) {
  size_t held = 0;
  for (int j = 0; j < SLOTS; j++) if (_ech[j].pret && _ech[j].sd && !_ech[j].streamed) held += _ech[j].octets;
  return held + bytes <= PRELOAD_SD_MAX;
}
// Sous le verrou. Tous les champs d'abord, `pret` en dernier : qui le voit voit le reste.
void _publier(int i, const Echantillon& e) {
  Echantillon& d = _ech[i];
  d.pcm = e.pcm; d.trames = e.trames; d.octets = e.octets;
  d.stereo = e.stereo; d.freq = e.freq; d.sd = e.sd; d.streamed = e.streamed; d.dataOffset = e.dataOffset;
  d.crowded = e.crowded; d.failed = false;
  memcpy(d.nom, e.nom, sizeof(d.nom));
  __sync_synchronize();
  d.parked = e.parked;
  d.pret = !e.parked || e.streamed;    // a parked sound of storage is known, not playable
  _prets = _prets + 1;
  _octets += e.octets;
}
// Sous le verrou. Plus trouve par son nom, plus lu ; le PCM reste jusqu'a liberer().
void _retirer(int i) {
  _ech[i].pret = false;
  _ech[i].parked = false;
  __sync_synchronize();
  _prets = _prets - 1;
}

/* L'EN-TETE : parcours des chunks jusqu'a « data » ; `f` reste au debut des
 * donnees. Le lecteur ne sait jouer que du PCM 16 bits, mono ou stereo. */
bool _header(uint32_t size, const std::function<bool(uint32_t, uint8_t*, size_t)>& readAt, uint16_t& canaux, uint32_t& freq,
             uint32_t& tailleData, uint32_t& dataOffset, String& raison) {
  uint8_t e[24];
  if (!readAt(0, e, 12) || memcmp(e, "RIFF", 4) || memcmp(e + 8, "WAVE", 4)) { raison = "pas un WAV"; return false; }
  uint16_t bits = 0;
  canaux = 0; freq = 0; tailleData = 0; dataOffset = 12;
  while (dataOffset + 8 <= size) {
    if (!readAt(dataOffset, e, 8)) break;
    const uint32_t taille = _le32(e + 4);
    if (!memcmp(e, "data", 4)) { tailleData = taille; dataOffset += 8; break; }
    if (!memcmp(e, "fmt ", 4)) {
      if (!readAt(dataOffset + 8, e, 16)) break;
      canaux = _le16(e + 2); freq = _le32(e + 4); bits = _le16(e + 14);
    }
    if (taille > size) break;
    dataOffset += 8 + taille + (taille & 1);
  }
  if (bits != 16 || (canaux != 1 && canaux != 2) || !tailleData) {
    raison = "PCM 16 bits mono ou stereo requis (recu " + String(bits) + " bits, "
             + String(canaux) + " canaux)";
    return false;
  }
  if (size - dataOffset < tailleData) {
    raison = "fichier tronque : l'en-tete annonce " + String(tailleData)
             + " o de donnees, il en porte " + String((unsigned)(size - dataOffset));
    return false;
  }
  return true;
}
/* A file is left at its data. */
bool _lireEntete(File& f, uint16_t& canaux, uint32_t& freq, uint32_t& tailleData, String& raison) {
  uint32_t at = 0;
  return _header(f.size(), [&](uint32_t from, uint8_t* d, size_t n) {
    return (f.position() == from || f.seek(from)) && f.read(d, n) == n;
  }, canaux, freq, tailleData, at, raison) && (f.position() == at || f.seek(at));
}

/* Reads ONE file into `dest`, which nobody can see yet. `fromSdCard`: the sound is
 * on the SD card (SdCard) and not in storage — it is then read in chunks, yielding
 * the CPU between two: a multi-MB sound takes seconds over SPI, and the task that
 * reads it must not starve the IDLE task (watchdog) nor anything else. `load` false: its header
 * only, it is parked (SampleStore.h). */
bool _lire(const char* nom, Echantillon& dest, String& raison, bool fromSdCard, bool load) {
  if (strlen(nom) >= NOM_MAX) {
    raison = "nom trop long (" + String(NOM_MAX - 1) + " caracteres au plus)"; return false;
  }
  File f = fromSdCard ? SdCard::open((String(SdCard::FOLDER) + "/" + _base(nom)).c_str())
                      : LittleFS.open(_chemin(nom), FILE_READ);
  if (!f) { raison = "fichier introuvable"; return false; }
  uint16_t canaux; uint32_t freq, tailleData;
  if (!_lireEntete(f, canaux, freq, tailleData, raison)) { f.close(); return false; }

  dest.sd     = fromSdCard;
  dest.stereo = (canaux == 2);
  dest.freq   = freq ? freq : 48000;
  dest.trames = tailleData / (2 * canaux);
  dest.dataOffset = (uint32_t)f.position();
  strlcpy(dest.nom, nom, sizeof(dest.nom));

  /* AN SD SOUND THAT DOES NOT FIT IN PSRAM is played as a STREAM: we only keep its
   * header (its length, its frequency, where the data begins), no data. PSRAM is
   * shared — kits, externals, web server buffers, playlist banks, console —: the SD
   * must not empty it. Bigger than PRELOAD_SOUND_MAX, or beyond PRELOAD_SD_MAX in total.
   * Only a playlist can play it (SdStream.h). One nobody uses is a stream too, PARKED. */
  if (fromSdCard) {
    const bool fits = tailleData <= PRELOAD_SOUND_MAX, room = _sdRoom(tailleData);
    if (!fits || !room || !load) {
      f.close();
      dest.pcm = nullptr; dest.octets = 0; dest.streamed = true;
      dest.parked = fits; dest.crowded = fits && load;
      SdClusters::build(dest.nom);          // its cluster chain, walked once: the streams then skip FatFs's seek
      if (!dest.parked || dest.crowded)
        NIDMI_WEB_LOG("[samples] %s : %u Ko, %u trames a %u Hz, %s — lu EN FLUX depuis la carte SD%s",
                      dest.nom, (unsigned)(tailleData / 1024), (unsigned)dest.trames, (unsigned)dest.freq,
                      dest.stereo ? "stereo" : "mono", dest.crowded ? " (plus de place en memoire a cote des autres)" : "");
      return true;
    }
  } else if (!load) {
    f.close();
    dest.pcm = nullptr; dest.octets = 0; dest.parked = true;
    return true;
  }

  int16_t* pcm = (int16_t*)heap_caps_malloc(tailleData, MALLOC_CAP_SPIRAM);
  if (!pcm) {
    raison = "PSRAM insuffisante pour " + String(tailleData) + " o";
    f.close(); return false;
  }
  size_t lus = 0;
  if (!fromSdCard) {
    lus = f.read((uint8_t*)pcm, tailleData);
  } else {
    constexpr size_t CHUNK = 16384;
    while (lus < tailleData) {
      const size_t step = (tailleData - lus < CHUNK) ? tailleData - lus : CHUNK;
      const size_t n = f.read((uint8_t*)pcm + lus, step);
      if (!n) break;
      lus += n;
      vTaskDelay(1);                   // yield: core 0's IDLE task must run
    }
  }
  f.close();
  if (lus != tailleData) { heap_caps_free(pcm); raison = "lecture incomplete"; return false; }

  dest.pcm    = pcm;
  dest.octets = tailleData;
  NIDMI_WEB_LOG("[samples] %s charge%s : %u trames, %u Hz, %s, %u o en PSRAM",
                dest.nom, fromSdCard ? " (carte SD)" : "", (unsigned)dest.trames, (unsigned)dest.freq,
                dest.stereo ? "stereo" : "mono", (unsigned)tailleData);
  return true;
}

}  // namespace

bool estMonte() { return _monte; }

bool wavHeader(File& f, uint16_t& canaux, uint32_t& freq, uint32_t& octetsData, String& raison) {
  return _lireEntete(f, canaux, freq, octetsData, raison);
}

bool wavHeader(const uint8_t* start, size_t held, uint32_t size, uint16_t& canaux, uint32_t& freq, uint32_t& octetsData,
               uint32_t& dataOffset, String& raison) {
  return _header(size, [&](uint32_t from, uint8_t* d, size_t n) {
    if (from + n > held) return false;
    memcpy(d, start + from, n);
    return true;
  }, canaux, freq, octetsData, dataOffset, raison);
}

bool monter() {
  if (_monte) return true;
  // formatOnFail : la partition n'a jamais servi, elle est vierge.
  if (!LittleFS.begin(true, BASE, 10, PARTITION)) {
    Serial.println("[samples] montage de storage impossible");
    return false;
  }
  if (!LittleFS.exists(DOSSIER)) LittleFS.mkdir(DOSSIER);
  // Un televersement coupe par un redemarrage : il n'a jamais ete un son.
  if (LittleFS.exists(PROVISOIRE)) LittleFS.remove(PROVISOIRE);
  _monte = true;
  /* What storage holds, walked once by a background task: no route walks it (§241).
   * Its occupancy is said by the index when the walk ends — counting it here cost
   * two traversals of every block at each boot. */
  StorageIndex::begin();
  Serial.println("[samples] storage monte");
  return true;
}

size_t espaceTotal()   { return _monte ? StorageIndex::stats().total : 0; }
size_t espaceUtilise() { return _monte ? StorageIndex::stats().used  : 0; }

String listerJson() {
  if (!monter()) return "[]";
  String out = "[";
  /* storage's sounds, from the index (§241): a walk of the flash here froze the web
   * server 1.5 s at each connection of the app. */
  struct Ctx { String* out; bool premier; };
  Ctx ctx{ &out, true };
  StorageIndex::visit(DOSSIER, false, [](const char* path, size_t size, bool dir, void* c) {
    if (dir) return;
    Ctx& x = *(Ctx*)c;
    if (!x.premier) *x.out += ",";
    x.premier = false;
    const char* base = _base(path);
    *x.out += "{\"name\":\"" + String(base) + "\",\"bytes\":" + String((unsigned)size);
    /* SA DUREE, quand il est charge (MESURES §196) : l'editeur de clips en
     * fait l'invite de la fin d'une selection. */
    const int i = _find(base);
    if (i >= 0 && _ech[i].freq)
      *x.out += ",\"ms\":" + String((uint32_t)((uint64_t)_ech[i].trames * 1000ULL / _ech[i].freq));
    *x.out += "}";
  }, &ctx);
  /* The SD card's sounds, after them — "volume" says where they come from. A name
   * that storage already holds wins, and is not listed twice. */
  File s = SdCard::openForWeb(SdCard::FOLDER);        // the web server's walk: never on a card in doubt
  if (s && s.isDirectory()) {
    bool isFirst = out.length() == 1;
    for (File f = s.openNextFile(); f; f = s.openNextFile()) {
      if (f.isDirectory()) continue;
      const char* base = _base(f.path());
      size_t inStorage;
      if (!_isWav(base) || StorageIndex::fileSize(_chemin(base).c_str(), inStorage)) continue;
      if (!isFirst) out += ",";
      isFirst = false;
      out += "{\"name\":\"" + String(base) + "\",\"bytes\":" + String(f.size())
           + ",\"volume\":\"" + SdCard::VOLUME_ID + "\"";
      { const int fi = _find(base);
        if (fi >= 0 && streamOnly((uint8_t)fi)) {
          /* What this sound's head weighs in the heads budget: the app adds them up per cue. */
          const uint32_t frames = (_ech[fi].trames < SdStream::HEAD_FRAMES) ? (uint32_t)_ech[fi].trames : SdStream::HEAD_FRAMES;
          out += ",\"streamed\":true,\"head_bytes\":" + String((unsigned)(frames * (_ech[fi].stereo ? 2u : 1u) * 2u));
        } else if (fi < 0) {
          const char* why = refusalOf(base);                 // not loaded: say why, when we know
          if (why && *why) {
            String esc;
            for (const char* c = why; *c; c++) { if (*c == '"' || *c == '\\') esc += '\\'; if ((uint8_t)*c >= 0x20) esc += *c; }
            out += ",\"refused\":\"" + esc + "\"";
          }
        }
      }
      const int i = _find(base);
      if (i >= 0 && _ech[i].freq)
        out += ",\"ms\":" + String((uint32_t)((uint64_t)_ech[i].trames * 1000ULL / _ech[i].freq));
      out += "}";
    }
  }
  out += "]";
  return out;
}

/* THE REFUSALS, in PSRAM (a few dozen bytes each, but internal RAM is the scarce resource):
 * taken at the first refusal, never given back. A small ring: the most recent ones. One writer
 * (the SD-card task); a reader may see a half-written entry once — it only costs a garbled
 * line of a diagnostic list, never a crash (fixed-size, always terminated). */
namespace {
struct Refusal { char nom[NOM_MAX]; char raison[72]; };
constexpr uint8_t REFUSALS_MAX = 8;
Refusal* _refusals = nullptr;
uint8_t  _refusalNext = 0;
}

void noteRefused(const char* nom, const char* raison) {
  if (!nom || !*nom) return;
  if (!_refusals) _refusals = (Refusal*)heap_caps_calloc(REFUSALS_MAX, sizeof(Refusal), MALLOC_CAP_SPIRAM);
  if (!_refusals) return;
  Refusal* r = nullptr;
  for (uint8_t i = 0; i < REFUSALS_MAX; i++) if (!strcmp(_refusals[i].nom, nom)) { r = &_refusals[i]; break; }
  if (!r) { r = &_refusals[_refusalNext]; _refusalNext = (uint8_t)((_refusalNext + 1) % REFUSALS_MAX); }
  strlcpy(r->nom, nom, sizeof(r->nom));
  strlcpy(r->raison, raison ? raison : "", sizeof(r->raison));
}

const char* refusalOf(const char* nom) {
  if (!_refusals || !nom) return nullptr;
  for (uint8_t i = 0; i < REFUSALS_MAX; i++) if (_refusals[i].nom[0] && !strcmp(_refusals[i].nom, nom)) return _refusals[i].raison;
  return nullptr;
}

bool nomValide(const char* nom, String& raison) {
  const size_t n = nom ? strlen(nom) : 0;
  if (!n) { raison = "nom vide"; return false; }
  if (n >= NOM_MAX) {
    raison = "nom trop long (" + String(NOM_MAX - 1) + " caracteres au plus)"; return false;
  }
  for (const char* c = nom; *c; c++) {
    if ((uint8_t)*c < 0x20 || strchr("|;,=/\\\"", *c)) {
      raison = String("caractere interdit dans un nom : « ") + *c
               + " » (il separe les champs d'une cue, un chemin ou du JSON)";
      return false;
    }
  }
  return true;
}

bool ecrireDebut(const void* qui, const char* nom, size_t total) {
  String raison;
  if (_proprietaire && _proprietaire != qui && millis() - _dernierMorceauMs < ABANDON_MS)
    raison = "un autre televersement est en cours";
  else if (!nomValide(nom, raison)) {}
  else if (!monter())
    raison = "storage non monte";
  else {
    const StorageIndex::Stats s = StorageIndex::stats();
    const size_t libre = (s.measured && s.total > s.used) ? s.total - s.used : 0;
    if (s.measured && total + STORAGE_MARGIN > libre)
      raison = "trop gros pour la memoire interne (" + String((unsigned)(total / 1024)) + " Ko, "
             + String((unsigned)(libre > STORAGE_MARGIN ? (libre - STORAGE_MARGIN) / 1024 : 0))
             + " Ko libres) : le copier sur la SD avec un ordinateur, dans /samples";
  }
  if (!raison.length()) {
    if (_enCours) _enCours.close();
    _enCours = LittleFS.open(PROVISOIRE, FILE_WRITE);
    if (_enCours) {
      _proprietaire = qui; _nomEnCours = _base(nom);
      _dernierMorceauMs = millis(); _echecEcriture = false;
      return true;
    }
    raison = "ouverture impossible dans storage";
  }
  _refuse = qui; _raisonRefus = raison;
  return false;
}

bool ecrireMorceau(const void* qui, const uint8_t* d, size_t n) {
  if (qui != _proprietaire || !_enCours) return false;
  _dernierMorceauMs = millis();
  if (_enCours.write(d, n) != n) { _echecEcriture = true; return false; }
  return true;
}

bool ecrireFin(const void* qui, String& raison) {
  if (qui != _proprietaire) {
    raison = (qui == _refuse && _raisonRefus.length()) ? _raisonRefus
                                                       : String("aucun televersement ouvert");
    return false;
  }
  _enCours.close();
  _proprietaire = nullptr;
  bool bon = false;
  size_t taille = 0;
  if (_echecEcriture) {
    raison = "ecriture incomplete (storage pleine ?)";
  } else {
    File f = LittleFS.open(PROVISOIRE, FILE_READ);
    uint16_t c; uint32_t fr, t;
    if (!f) raison = "fichier illisible";
    else { taille = f.size(); bon = _lireEntete(f, c, fr, t, raison); f.close(); }
  }
  if (bon) {
    // L'ancien, s'il y en a un, cede la place au dernier moment.
    const String dest = _chemin(_nomEnCours.c_str());
    if (!LittleFS.rename(PROVISOIRE, dest)) {
      LittleFS.remove(dest);
      bon = LittleFS.rename(PROVISOIRE, dest);
      if (!bon) raison = "renommage impossible dans storage";
    }
    if (bon) StorageIndex::fileWritten(dest.c_str(), taille);
  }
  if (!bon) {
    LittleFS.remove(PROVISOIRE);
    Serial.printf("[samples] %s refuse : %s\n", _nomEnCours.c_str(), raison.c_str());
  }
  return bon;
}

void ecrireAbandon(const void* qui) {
  if (qui != _proprietaire) return;
  _enCours.close();
  _proprietaire = nullptr;
  LittleFS.remove(PROVISOIRE);
  Serial.printf("[samples] %s : televersement interrompu, rien n'est garde\n",
                _nomEnCours.c_str());
}

bool supprimer(const char* nom) {
  if (!monter()) return false;
  if (!LittleFS.remove(_chemin(nom))) return false;
  StorageIndex::removed(_chemin(nom).c_str());
  return true;
}

/* WHAT STORAGE HOLDS, READ ONCE: at boot (restaurerAuBoot), or at the first sound asked for — the
 * employed sounds first, into PSRAM, then the header of the others. A refused file (bad format, no
 * room in PSRAM) is SAID and skipped: a store that fails in silence is worse than an empty one.
 *
 * Storage first, by the storage task; the SD card next, in ITS task (SdCard): MBs read over SPI
 * are read neither in the loop, nor in the web server, nor under the store's lock. */
namespace {
char* _employed = nullptr;             // "|a.wav|b.wav|", in PSRAM; under the lock
bool _isEmployed(const char* base) {
  Verrou verrou;
  if (!_employed) return false;
  const size_t n = strlen(base);
  for (const char* p = strstr(_employed, base); p; p = strstr(p + 1, base))
    if (p > _employed && p[-1] == '|' && p[n] == '|') return true;
  return false;
}
// Under the lock.
void _loadStorage(bool employed) {
  File d = LittleFS.open(DOSSIER);
  if (!d || !d.isDirectory()) return;
  File f = d.openNextFile();
  int i;
  while (f && _prets < SAMPLES_MAX && (i = _vide()) >= 0) {
    const String nom = _base(f.path());
    const bool skip = f.isDirectory() || _isEmployed(nom.c_str()) != employed;
    f.close();
    if (!skip) {
      Echantillon e;
      String raison;
      if (_lire(nom.c_str(), e, raison, false, employed)) _publier(i, e);
      else {
        NIDMI_WEB_LOG("[samples] %s ignore : %s", nom.c_str(), raison.c_str());
        /* Employed, no room: known all the same, so that it is loaded when room comes. */
        String again;
        Echantillon header;
        if (employed && _lire(nom.c_str(), header, again, false, false)) { _publier(i, header); _ech[i].failed = true; }
      }
    }
    f = d.openNextFile();
  }
  if (f) { Serial.printf("[samples] au-dela de %u echantillons, le reste est ignore\n",
                         (unsigned)SAMPLES_MAX); f.close(); }
}
void _loadStorageOnce() {
  refreshEmployed();
  Verrou verrou;
  if (_charge) return;
  _charge = true;
  if (!monter()) return;
  _loadStorage(true);
  _loadStorage(false);
  Serial.printf("[samples] %u echantillons connus, %u o en PSRAM\n", (unsigned)_prets, (unsigned)_octets);
}
}  // namespace

void refreshEmployed() {
  String names;
  Cues::employedSounds(names);
  char* text = (char*)heap_caps_malloc(names.length() + 1, MALLOC_CAP_SPIRAM);
  if (!text) return;
  memcpy(text, names.c_str(), names.length() + 1);
  char* before;
  { Verrou verrou; before = _employed; _employed = text; }
  if (before) heap_caps_free(before);
}

bool wanted(const char* nom) { return _isEmployed(_base(nom)) || AudioEngine::soundHeld(_base(nom)); }

uint8_t chargerTout() {
  {
    Verrou verrou;
    if (_charge) return _prets;
  }
  /* By the storage task, on core 0 (§242): called by the loop at boot, the walk and the reads of
   * storage/samples were a burst of flash reads from the audio's core — a late block at boot. */
  StorageIndex::run(_loadStorageOnce, true);
  SdCard::loadSounds();                // no effect if the card is not mounted
  Verrou verrou;
  return _prets;
}

Due due(uint8_t i, bool sd) {
  char nom[NOM_MAX];
  bool parkedNow; size_t bytes;
  {
    Verrou verrou;
    if (i >= SLOTS || !_known(_ech[i]) || _ech[i].sd != sd) return Due::Nothing;
    const Echantillon& e = _ech[i];
    if (e.streamed && !e.parked) return Due::Nothing;          // too long: a stream, always
    strlcpy(nom, e.nom, sizeof(nom)); parkedNow = e.parked; bytes = _dataBytes(e);
  }
  const bool w = wanted(nom);                                  // asks the engine: outside the lock
  if (parkedNow && w) {
    Verrou verrou;
    if (!sd || _sdRoom(bytes)) return Due::Load;
    if (_ech[i].parked && !strcmp(_ech[i].nom, nom)) _ech[i].crowded = true;
    return Due::Nothing;
  }
  return (!parkedNow && !w) ? Due::Park : Due::Nothing;
}

bool anyDue(bool sd) {
  for (uint8_t i = 0; i < SLOTS; i++) if (due(i, sd) != Due::Nothing) return true;
  return false;
}

bool wake(uint8_t i, String& raison) {
  char nom[NOM_MAX];
  {
    Verrou verrou;
    if (i >= SLOTS || !_ech[i].parked || _ech[i].sd || _ech[i].pcm) { raison = "retire entre-temps"; return false; }
    strlcpy(nom, _ech[i].nom, sizeof(nom));
  }
  Echantillon neuf;
  const bool lu = _lire(nom, neuf, raison, false, true);       // 30 to 70 ms of flash, outside the lock
  Verrou verrou;
  Echantillon& e = _ech[i];
  if (!e.parked || e.pret || strcmp(e.nom, nom)) {             // deleted or replaced meanwhile
    if (neuf.pcm) heap_caps_free(neuf.pcm);
    raison = "retire entre-temps";
    return false;
  }
  if (!lu) { e.failed = true; return false; }
  e.pcm = neuf.pcm; e.trames = neuf.trames; e.octets = neuf.octets; e.stereo = neuf.stereo; e.freq = neuf.freq;
  e.failed = false;
  _octets += neuf.octets;
  __sync_synchronize();
  e.pret = true;                                               // playable first, then not parked: always known
  e.parked = false;
  return true;
}

int park(uint8_t i) {
  Verrou verrou;
  if (i >= SLOTS || !_ech[i].pret || _ech[i].streamed) return -1;
  Echantillon& e = _ech[i];
  if (!e.sd) {
    e.parked = true;
    __sync_synchronize();
    e.pret = false;                                            // its PCM goes with liberer()
    return i;
  }
  const int j = _vide();
  if (j < 0) return -1;
  Echantillon h = e;
  h.pcm = nullptr; h.octets = 0; h.streamed = true; h.parked = true; h.crowded = false;
  _publier(j, h);
  _retirer(i);
  return i;
}

int  find(const char* nom)  { return (nom && *nom) ? _find(_base(nom)) : -1; }
const char* nameOf(uint8_t i) { return i < SLOTS ? _ech[i].nom : ""; }
bool parked(uint8_t i)      { return i < SLOTS && _ech[i].parked; }
bool streamOnly(uint8_t i)  { return i < SLOTS && _ech[i].streamed && (!_ech[i].parked || _ech[i].crowded); }
bool ready(const char* nom) {
  const int i = find(nom);
  if (i < 0) return true;
  const Echantillon& e = _ech[i];
  return !e.parked || e.crowded || e.failed || (e.sd && !SdCard::mounted());
}
void noteFailed(const char* nom) { const int i = find(nom); if (i >= 0) _ech[i].failed = true; }

/* The SD card sounds still to INSTALL: its `.wav` files in /samples whose name is
 * not already in the store (storage wins). Each is installed through
 * _lire(..., fromSdCard), which decides: preloaded in PSRAM if it is used and small, otherwise
 * AS A STREAM (no data kept — see _lire). The used ones first: they take their places first. Names that `nomValide` rejects are reported and
 * skipped: a cue could not name them. */
uint8_t sdSoundNames(char noms[][NOM_MAX], uint8_t max) {
  uint8_t n = 0;
  File d = SdCard::open(SdCard::FOLDER);
  if (!d || !d.isDirectory()) {
    NIDMI_WEB_LOG("[SD] pas de dossier %s sur la carte : rien a lire", SdCard::FOLDER);
    return 0;
  }
  for (File f = d.openNextFile(); f; f = d.openNextFile()) {
    if (f.isDirectory()) continue;
    const char* base = _base(f.path());
    if (!_isWav(base) || find(base) >= 0) continue;
    String raison;
    if (!nomValide(base, raison)) { NIDMI_WEB_LOG("[SD] %s ignore : %s", base, raison.c_str()); continue; }
    if (n >= max) { NIDMI_WEB_LOG("[SD] au-dela de %u sons, le reste est ignore", (unsigned)max); break; }
    strlcpy(noms[n++], base, NOM_MAX);
  }
  uint8_t used = 0;
  for (uint8_t i = 0; i < n; i++) if (wanted(noms[i])) {
    char tmp[NOM_MAX];
    memcpy(tmp, noms[i], NOM_MAX); memmove(noms[used + 1], noms[used], (size_t)(i - used) * NOM_MAX);
    memcpy(noms[used++], tmp, NOM_MAX);
  }
  return n;
}

bool installer(const char* nom, String& raison, int& retire, bool fromSdCard) {
  retire = -1;
  const char* base = _base(nom);
  {
    Verrou verrou;
    if (!_charge) return true;         // chargerTout() le lira avec les autres
  }
  /* Lu HORS du verrou : 30 a 70 ms de flash, pendant lesquelles une cue qui
   * arme le lecteur (setSampler → chargerTout) ne doit pas attendre. */
  Echantillon neuf;
  const bool load = !fromSdCard || wanted(base);      // one uploaded to storage is about to be heard
  if (!monter() || !_lire(base, neuf, raison, fromSdCard, load)) {
    if (!raison.length()) raison = "storage non monte";
    return false;
  }
  Verrou verrou;
  const int ancien = _find(base);
  const int i = _vide();
  if (i < 0 || (ancien < 0 && _prets >= SAMPLES_MAX)) {
    heap_caps_free(neuf.pcm);
    raison = "la carte tient deja " + String(SAMPLES_MAX) + " sons, le plus qu'elle peut";
    return false;
  }
  _publier(i, neuf);                   // le nouveau d'abord : jamais un instant sans son
  if (ancien >= 0) _retirer(ancien);
  retire = ancien;
  return true;
}

int retirer(const char* nom) {
  Verrou verrou;
  const int i = _find(_base(nom));
  if (i >= 0) _retirer(i);
  return i;
}

void liberer(int i) {
  if (i < 0 || i >= SLOTS) return;
  Verrou verrou;
  Echantillon& e = _ech[i];
  if (e.pret || !e.pcm) return;
  int16_t* pcm = e.pcm;
  _octets -= e.octets;
  e.pcm = nullptr; e.octets = 0;
  if (!e.parked) {                     // parked, its header stays
    e.trames = 0; e.stereo = false; e.freq = 48000;
    e.nom[0] = 0; e.sd = false; e.streamed = false; e.dataOffset = 0;
  }
  __sync_synchronize();
  heap_caps_free(pcm);
}

bool           charge()             { Verrou verrou; return _charge; }
uint8_t        nombreCharges()      { return _prets; }
bool           lisible(uint8_t i)   { return i < SLOTS && _ech[i].pret; }
const int16_t* donnees(uint8_t i)   { return lisible(i) ? _ech[i].pcm    : nullptr; }
size_t         trames(uint8_t i)    { return lisible(i) ? _ech[i].trames : 0; }
bool           stereo(uint8_t i)    { return (i < SLOTS) ? _ech[i].stereo : false; }
uint32_t       frequence(uint8_t i) { return (i < SLOTS) ? _ech[i].freq   : 48000; }
bool           isStreamed(uint8_t i)     { return i < SLOTS && _ech[i].pret && _ech[i].streamed; }
bool           fromSdCard(uint8_t i)     { return i < SLOTS && _known(_ech[i]) && _ech[i].sd; }
uint32_t       dataOffset(uint8_t i)     { return (i < SLOTS) ? _ech[i].dataOffset : 0; }

/* Retrouver un echantillon par son NOM — c'est ce que porte une ligne de cue.
 * Seuls les lisibles : un son retire ne se declenche plus. */
int indexDe(const char* n) {
  if (!n || !*n) return -1;
  return _index(_base(n));
}
size_t         octetsPsram() { return _octets; }

String memoryJson() {
  Verrou verrou;
  String j = "[";
  for (int i = 0; i < SLOTS; i++) {
    const Echantillon& e = _ech[i];
    if (!e.pret) continue;
    if (j.length() > 1) j += ",";
    j += String("{\"name\":\"") + e.nom + "\",\"bytes\":" + String((unsigned)e.octets)
       + ",\"sd\":" + (e.sd ? "true" : "false") + ",\"stream\":" + (streamOnly((uint8_t)i) ? "true" : "false") + "}";
  }
  return j + "]";
}

}  // namespace SampleStore
