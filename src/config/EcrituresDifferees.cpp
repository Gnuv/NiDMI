#include "EcrituresDifferees.h"
#include "StorageIndex.h"
#include "Stockage.h"
#include <atomic>
#include "../audio/AudioEngine.h"
#include "../server/WebDebugConsole.h"
#include <LittleFS.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace Differe {
namespace {

constexpr const char* PARTITION = Stockage::PARTITION;
constexpr const char* BASE      = Stockage::BASE;
constexpr int MAX_FICHIERS = 24;
constexpr int MAX_NVS      = 24;
constexpr unsigned long STABLE_MS  = 3000;    // une rafale de poses n'ecrit qu'une fois
constexpr unsigned long REESSAI_MS = 30000;   // apres un echec d'ecriture

/* LE CHEMIN EST EN PSRAM, a sa taille (MESURES §186). Il tenait dans 64 octets
 * fixes, en memoire interne : « /compositions/01/<nom>/composition.json »
 * depasse vite, et la file entiere pesait 2,3 Ko de .bss — la ressource la plus
 * tendue de la carte (§150). Partage, il se copie sous le verrou sans allouer. */
constexpr size_t CHEMIN_MAX = 160;
std::shared_ptr<char> copiePsram(const char* s) {
  const size_t n = strlen(s) + 1;
  char* p = (char*)heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!p) return nullptr;
  memcpy(p, s, n);
  return std::shared_ptr<char>(p, [](char* q) { heap_caps_free(q); });
}
bool meme(const std::shared_ptr<char>& a, const char* b) { return a && !strcmp(a.get(), b); }

struct Fichier {
  bool actif = false;
  std::shared_ptr<char> chemin;              // en PSRAM
  std::shared_ptr<char> tampon;              // nullptr + supprime : effacer
  size_t n = 0;
  bool supprime = false;
  unsigned long poseA = 0, echecA = 0;
};

enum class TypeNvs : uint8_t { Chaine, Octet, Retirer };
struct Nvs {
  bool actif = false;
  char espace[16] = {0};
  char cle[16] = {0};
  TypeNvs type = TypeNvs::Chaine;
  String chaine;
  uint8_t octet = 0;
  bool quiet = false;                          // not announced (nvsQuietString)
  unsigned long poseA = 0, echecA = 0;
};

Fichier fichiers[MAX_FICHIERS];
Nvs     nvs[MAX_NVS];
uint32_t ecritures = 0, identiques = 0, echecs = 0, refus = 0, pireUs = 0;

/* Le verrou ne garde que des echanges — jamais une ecriture en flash, qui
 * travaille sur sa propre copie : un poseur (async_tcp) n'attend jamais la
 * flash. */
SemaphoreHandle_t leVerrou() {
  static SemaphoreHandle_t v = xSemaphoreCreateMutex();
  return v;
}
struct Garde {
  Garde()  { xSemaphoreTake(leVerrou(), portMAX_DELAY); }
  ~Garde() { xSemaphoreGive(leVerrou()); }
};
/* Et un second verrou pour l'ECRITURE elle-meme : la boucle et la tache de
 * redemarrage peuvent vider la file en meme temps — deux ecritures du meme
 * fichier temporaire ne doivent pas se croiser. */
SemaphoreHandle_t leVerrouEcriture() {
  static SemaphoreHandle_t v = xSemaphoreCreateMutex();
  return v;
}
struct GardeEcriture {
  GardeEcriture()  { xSemaphoreTake(leVerrouEcriture(), portMAX_DELAY); }
  ~GardeEcriture() { xSemaphoreGive(leVerrouEcriture()); }
};

bool monter() {
  // storage est partagee : deja montee, LittleFS.begin le voit et n'y touche pas.
  return LittleFS.begin(true, BASE, 10, PARTITION);
}

// A cote, puis renomme : une coupure au milieu laisse l'ancien intact.
bool ecrireFichier(const char* chemin, const char* data, size_t n) {
  if (!monter()) return false;
  const String tmp = String(chemin) + ".tmp";
  File f = LittleFS.open(tmp, FILE_WRITE);
  /* Un dossier que rien n'a encore cree (/config, a la premiere configuration
   * deposee — MESURES §179 ; interface/scripts, §186) : on le cree, ici, au
   * silence comme le reste — chaque niveau manquant, LittleFS n'en cree qu'un
   * a la fois. */
  if (!f) {
    const String c = chemin;
    const int fin = c.lastIndexOf('/');
    bool ok = fin > 0;
    for (int i = 1; ok && i <= fin; i++) {
      if (i < fin && c[i] != '/') continue;
      const String niveau = c.substring(0, i);
      if (!LittleFS.exists(niveau) && !LittleFS.mkdir(niveau)) ok = false;
    }
    if (ok) f = LittleFS.open(tmp, FILE_WRITE);
  }
  if (!f) return false;
  const size_t e = f.write((const uint8_t*)data, n);
  f.close();
  /* What LittleFS KEPT, not what was handed over: under 4 KB the C library writes at the close, and a full
   * partition fails there, unseen. The empty file then replaced the good one, and was said written. */
  size_t kept = 0;
  if (e == n) { File r = LittleFS.open(tmp, FILE_READ); if (r) { kept = r.size(); r.close(); } }
  if (e != n || kept != n) { LittleFS.remove(tmp); return false; }
  if (!LittleFS.rename(tmp, chemin)) return false;
  StorageIndex::fileWritten(chemin, n);
  return true;
}

bool effacerFichier(const char* chemin) {
  if (!monter()) return false;
  if (LittleFS.exists(chemin) && !LittleFS.remove(chemin)) return false;
  StorageIndex::removed(chemin);
  return true;
}

bool ecrireNvs(const Nvs& e, bool* identique = nullptr) {
  Preferences p;
  if (!p.begin(e.espace, false)) return false;
  bool ok = true;
  if (identique) *identique = false;
  // Une valeur identique ne s'ecrit pas : relire coute une lecture, reecrire
  // peut couter un effacement (l'app redimensionne la chaine a chaque suivi).
  switch (e.type) {
    case TypeNvs::Chaine:
      if (!p.isKey(e.cle) || p.getString(e.cle, "") != e.chaine)
        ok = p.putString(e.cle, e.chaine) == e.chaine.length();
      else if (identique) *identique = true;
      break;
    case TypeNvs::Octet:
      if (!p.isKey(e.cle) || p.getUChar(e.cle, 0) != e.octet)
        ok = p.putUChar(e.cle, e.octet) == 1;
      else if (identique) *identique = true;
      break;
    case TypeNvs::Retirer:
      if (p.isKey(e.cle)) ok = p.remove(e.cle);
      else if (identique) *identique = true;
      break;
  }
  p.end();
  return ok;
}

void noter(uint32_t dt, bool ok) {
  if (dt > pireUs) pireUs = dt;
  if (ok) ecritures++; else echecs++;
}

// Ecrire un fichier pris dans la file ; sans silence exige si `force`.
bool traiterFichier(int i, unsigned long now, bool force) {
  std::shared_ptr<char> t, c;
  size_t n = 0;
  bool supprime = false;
  {
    Garde g;
    Fichier& f = fichiers[i];
    if (!f.actif) return false;
    if (!force && (now - f.poseA < STABLE_MS || (f.echecA && now - f.echecA < REESSAI_MS)))
      return false;
    t = f.tampon; n = f.n; supprime = f.supprime; c = f.chemin;
  }
  const char* chemin = c.get();
  bool ok;
  uint32_t dt;
  {
    GardeEcriture e;
    AudioEngine::ecritureFlashDebut();
    const uint32_t t0 = micros();
    ok = supprime ? effacerFichier(chemin) : ecrireFichier(chemin, t.get(), n);
    dt = micros() - t0;
    AudioEngine::ecritureFlashFin();
  }
  noter(dt, ok);
  /* Each file written is said (MESURES §478): a write can walk the whole partition, seconds. */
  NIDMI_WEB_LOG("[flash] %s %s : %u o en %lu ms%s", supprime ? "efface" : "ecrit", chemin, (unsigned)n,
                (unsigned long)(dt / 1000), ok ? "" : " — ECHEC");
  Garde g;
  Fichier& f = fichiers[i];
  // Une pose plus recente a pu arriver pendant l'ecriture : elle garde sa place.
  if (f.actif && f.tampon == t && f.supprime == supprime && f.chemin == c) {
    if (ok) { f.actif = false; f.tampon.reset(); f.n = 0; }
    else    f.echecA = now ? now : 1;
  }
  return true;
}

bool traiterNvs(int i, unsigned long now, bool force) {
  Nvs e;
  {
    Garde g;
    Nvs& v = nvs[i];
    if (!v.actif) return false;
    if (!force && (now - v.poseA < STABLE_MS || (v.echecA && now - v.echecA < REESSAI_MS)))
      return false;
    e = v;
  }
  bool ok, identique = false;
  uint32_t dt;
  {
    GardeEcriture ge;
    AudioEngine::ecritureFlashDebut();
    const uint32_t t0 = micros();
    ok = ecrireNvs(e, &identique);
    dt = micros() - t0;
    AudioEngine::ecritureFlashFin();
  }
  if (identique) identiques++;       // rien d'ecrit : pas une ecriture
  else noter(dt, ok);
  Garde g;
  Nvs& v = nvs[i];
  if (v.actif && v.poseA == e.poseA && !strcmp(v.espace, e.espace) && !strcmp(v.cle, e.cle)) {
    if (ok) { v.actif = false; v.chaine = String(); }
    else    v.echecA = now ? now : 1;
  }
  return true;
}

void poserNvs(const char* espace, const char* cle, TypeNvs type, const String* chaine, uint8_t octet,
              bool quiet = false) {
  if (!espace || !cle || strlen(espace) >= 16 || strlen(cle) >= 16) return;
  Nvs* cible = nullptr;
  {
    Garde g;
    Nvs* libre = nullptr;
    for (auto& v : nvs) {
      if (v.actif && !strcmp(v.espace, espace) && !strcmp(v.cle, cle)) { cible = &v; break; }
      if (!v.actif && !libre) libre = &v;
    }
    if (!cible) cible = libre;
    if (cible) {
      cible->actif = true;
      strlcpy(cible->espace, espace, sizeof cible->espace);
      strlcpy(cible->cle, cle, sizeof cible->cle);
      cible->type = type;
      cible->chaine = chaine ? *chaine : String();
      cible->octet = octet;
      cible->quiet = quiet;
      cible->poseA = millis();
      cible->echecA = 0;
      return;
    }
    refus++;
  }
  /* A quiet value is a measurement: dropped, posted again later — never written outside the
   * silence. */
  if (quiet) return;
  // File pleine : ne rien perdre — ecrire tout de suite, comme avant.
  Nvs e;
  strlcpy(e.espace, espace, sizeof e.espace);
  strlcpy(e.cle, cle, sizeof e.cle);
  e.type = type; e.chaine = chaine ? *chaine : String(); e.octet = octet;
  GardeEcriture ge;
  AudioEngine::ecritureFlashDebut();
  noter(0, ecrireNvs(e));
  AudioEngine::ecritureFlashFin();
}

}  // namespace

bool poserFichier(const char* chemin, std::shared_ptr<char> tampon, size_t n) {
  if (!chemin || strlen(chemin) >= CHEMIN_MAX || !tampon) return false;
  auto c = copiePsram(chemin);                   // hors du verrou : il ne garde que des echanges
  if (!c) return false;
  Garde g;
  Fichier* libre = nullptr;
  for (auto& f : fichiers) {
    if (f.actif && meme(f.chemin, chemin)) { libre = &f; break; }
    if (!f.actif && !libre) libre = &f;
  }
  if (!libre) { refus++; return false; }
  libre->actif = true;
  libre->chemin = c;
  libre->tampon = tampon;
  libre->n = n;
  libre->supprime = false;
  libre->poseA = millis();
  libre->echecA = 0;
  return true;
}

bool poserFichierCopie(const char* chemin, const char* data, size_t n) {
  char* p = (char*)heap_caps_malloc(n ? n : 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!p) return false;
  if (n) memcpy(p, data, n);
  return poserFichier(chemin, std::shared_ptr<char>(p, [](char* q) { heap_caps_free(q); }), n);
}

bool supprimerFichier(const char* chemin) {
  if (!chemin || strlen(chemin) >= CHEMIN_MAX) return false;
  auto c = copiePsram(chemin);
  if (!c) return false;
  Garde g;
  Fichier* libre = nullptr;
  for (auto& f : fichiers) {
    if (f.actif && meme(f.chemin, chemin)) { libre = &f; break; }
    if (!f.actif && !libre) libre = &f;
  }
  if (!libre) { refus++; return false; }
  libre->actif = true;
  libre->chemin = c;
  libre->tampon.reset();
  libre->n = 0;
  libre->supprime = true;
  libre->poseA = millis();
  libre->echecA = 0;
  return true;
}

bool attente(const char* chemin, std::shared_ptr<char>& tampon, size_t& n, bool& supprime) {
  if (!chemin) return false;
  Garde g;
  for (auto& f : fichiers) {
    if (f.actif && meme(f.chemin, chemin)) {
      tampon = f.tampon; n = f.n; supprime = f.supprime;
      return true;
    }
  }
  return false;
}

void visiterAttente(const char* prefixe,
                    void (*visiter)(const char* chemin, size_t n, bool supprime, void* ctx),
                    void* ctx) {
  struct Vu { std::shared_ptr<char> chemin; size_t n; bool supprime; };
  Vu vus[MAX_FICHIERS];
  int k = 0;
  const size_t lp = prefixe ? strlen(prefixe) : 0;
  {
    Garde g;
    for (auto& f : fichiers) {
      if (!f.actif || !f.chemin || (lp && strncmp(f.chemin.get(), prefixe, lp))) continue;
      vus[k].chemin = f.chemin;
      vus[k].n = f.n; vus[k].supprime = f.supprime;
      k++;
    }
  }
  for (int i = 0; i < k; i++) visiter(vus[i].chemin.get(), vus[i].n, vus[i].supprime, ctx);
}

void nvsChaine(const char* espace, const char* cle, const String& valeur) {
  poserNvs(espace, cle, TypeNvs::Chaine, &valeur, 0);
}
void nvsOctet(const char* espace, const char* cle, uint8_t valeur) {
  poserNvs(espace, cle, TypeNvs::Octet, nullptr, valeur);
}
void nvsRetirer(const char* espace, const char* cle) {
  poserNvs(espace, cle, TypeNvs::Retirer, nullptr, 0);
}
void nvsQuietString(const char* espace, const char* cle, const String& valeur) {
  poserNvs(espace, cle, TypeNvs::Chaine, &valeur, 0, true);
}
bool nvsEnAttente(const char* espace, const char* cle) {
  if (!espace || !cle) return false;
  Garde g;
  for (auto& v : nvs)
    if (v.actif && !strcmp(v.espace, espace) && !strcmp(v.cle, cle)) return true;
  return false;
}

namespace {
void (*s_rappelAttente)(uint16_t) = nullptr;
int   s_annonce = -1;                  // le dernier nombre annonce
}

void surAttente(void (*rappel)(uint16_t)) { s_rappelAttente = rappel; }

uint16_t nombreEnAttente() {
  uint16_t n = 0;
  Garde g;
  for (auto& f : fichiers) if (f.actif) n++;
  for (auto& v : nvs)      if (v.actif && !v.quiet) n++;
  return n;
}

/* A FILE IS WRITTEN BY THE STORAGE TASK, ON CORE 0, AT IDLE'S PRIORITY (MESURES §478). A write may make
 * LittleFS look for free blocks by walking the whole partition (lfs_alloc_scan): 4 400 reads, 3 to 5 s on the
 * AMYboard. Run by the loop, that held core 1 for seconds (§242: a burst of flash reads never starts there);
 * async_tcp, under it, stopped taking its events, which piled up in internal RAM until it ran out — and the
 * board panicked. At IDLE's priority, sharing the ticks with IDLE0, the task watchdog is still fed. */
namespace {
std::atomic<bool> s_handed{false};

bool fileReady(unsigned long now) {
  Garde g;
  for (auto& f : fichiers)
    if (f.actif && now - f.poseA >= STABLE_MS && !(f.echecA && now - f.echecA < REESSAI_MS)) return true;
  return false;
}

void writeOneFile() {
  const UBaseType_t before = uxTaskPriorityGet(nullptr);
  vTaskPrioritySet(nullptr, tskIDLE_PRIORITY);
  if (AudioEngine::silencePourLaFlash()) {       // checked again: a note may have come meanwhile
    const unsigned long now = millis();
    for (int i = 0; i < MAX_FICHIERS; i++) if (traiterFichier(i, now, false)) break;
  }
  vTaskPrioritySet(nullptr, before);
  s_handed = false;
}
}  // namespace

void boucle() {
  /* L'ANNONCE : le nombre d'ecritures qui attendent, dit quand il change. La
   * boucle tourne chaque milliseconde ; le compte se relit tous les 100 ms. */
  {
    static uint32_t dernier = 0;
    const uint32_t t = millis();
    if (s_rappelAttente && t - dernier >= 100) {
      dernier = t;
      const uint16_t n = nombreEnAttente();
      if ((int)n != s_annonce) { s_annonce = n; s_rappelAttente(n); }
    }
  }
  if (!enAttente()) return;
  if (!AudioEngine::silencePourLaFlash()) return;
  const unsigned long now = millis();
  // Une ecriture par tour : le silence se reverifie avant la suivante — une
  // note peut arriver entre deux. Un fichier, par la tache storage (ci-dessus).
  if (s_handed) return;
  if (fileReady(now)) {
    s_handed = true;
    StorageIndex::run(writeOneFile, false);
    return;
  }
  for (int i = 0; i < MAX_NVS; i++)      if (traiterNvs(i, now, false)) return;
}

bool lire(const char* chemin, std::shared_ptr<char>& tampon, size_t& n) {
  bool supprime = false;
  if (attente(chemin, tampon, n, supprime)) return !supprime && tampon;
  if (!monter()) return false;
  File f = LittleFS.open(chemin, FILE_READ);
  if (!f || f.isDirectory()) return false;
  n = f.size();
  char* p = (char*)heap_caps_malloc(n ? n : 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!p) { f.close(); return false; }
  const size_t lu = n ? f.read((uint8_t*)p, n) : 0;
  f.close();
  if (lu != n) { heap_caps_free(p); return false; }
  tampon = std::shared_ptr<char>(p, [](char* q) { heap_caps_free(q); });
  return true;
}

void ecrireSousMaintenant(const char* prefixe) {
  const size_t lp = strlen(prefixe);
  const unsigned long now = millis();
  for (int i = 0; i < MAX_FICHIERS; i++) {
    bool dessous;
    {
      Garde g;
      dessous = fichiers[i].actif && fichiers[i].chemin && !strncmp(fichiers[i].chemin.get(), prefixe, lp);
    }
    if (dessous) traiterFichier(i, now, true);
  }
}

void oublierSous(const char* prefixe) {
  const size_t lp = strlen(prefixe);
  Garde g;
  for (auto& f : fichiers) {
    if (!f.actif || !f.chemin || strncmp(f.chemin.get(), prefixe, lp)) continue;
    f.actif = false; f.tampon.reset(); f.chemin.reset(); f.n = 0;
  }
}

void nvsEcrireMaintenant() {
  const unsigned long now = millis();
  for (int i = 0; i < MAX_NVS; i++) traiterNvs(i, now, true);
}

void toutEcrireMaintenant() {
  const unsigned long now = millis();
  for (int i = 0; i < MAX_FICHIERS; i++) traiterFichier(i, now, true);
  for (int i = 0; i < MAX_NVS; i++)      traiterNvs(i, now, true);
}


bool enAttente() {
  for (auto& f : fichiers) if (f.actif) return true;
  for (auto& v : nvs)      if (v.actif) return true;
  return false;
}

String etatJson() {
  int nf = 0, nn = 0;
  {
    Garde g;
    for (auto& f : fichiers) if (f.actif) nf++;
    for (auto& v : nvs)      if (v.actif) nn++;
  }
  String j = "{\"fichiers_en_attente\":" + String(nf);
  j += ",\"nvs_en_attente\":" + String(nn);
  j += ",\"ecritures\":" + String(ecritures) + ",\"identiques\":" + String(identiques);
  j += ",\"echecs\":" + String(echecs);
  j += ",\"refus\":" + String(refus) + ",\"pire_us\":" + String(pireUs) + "}";
  return j;
}

}  // namespace Differe
