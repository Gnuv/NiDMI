/* OSC learn (MESURES §413) — OscMap.h says what it is. */
#include "OscMap.h"
#include "../config/EcrituresDifferees.h"
#include "../mapping/Repertoire.h"
#include "../midi/CcMap.h"
#include "../audio/AudioEngine.h"
#include "../server/ServerCore.h"
#include "../server/ServerCallbacks.h"   // nidmi_sys_recevoir: the card's gestures

#include <Preferences.h>
#include <esp_heap_caps.h>
#include <memory>
#include <math.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace OscMap {
namespace {

constexpr const char* NVS_SPACE = "nidmi";
constexpr const char* NVS_KEY = "oscmap";
constexpr const char* HEADER = "# adresse:cible:min:max:groupe (valeur OSC 0..1, groupe 0 = tous) — les adresses OSC apprises de cette composition\n";

struct Entry {
  char address[ADDRESS];
  char target[32];
  float min, max;
  uint8_t group;
};

struct Table {
  Entry e[MAX];
  int n;
};
/* In PSRAM (a .bss of 3 Ko in internal RAM is paid at the largest block): allocated once, at mount. */
Table* compo = nullptr;
Table* iface = nullptr;
Table* newTable() { return (Table*)heap_caps_calloc(1, sizeof(Table), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }

char armedTarget[32] = {0};
float armedMin = 0, armedMax = 1;
uint8_t armedGroup = 0;

StaticSemaphore_t lockBuf;
SemaphoreHandle_t lock = xSemaphoreCreateRecursiveMutexStatic(&lockBuf);
struct Lock {
  Lock()  { if (lock) xSemaphoreTakeRecursive(lock, portMAX_DELAY); }
  ~Lock() { if (lock) xSemaphoreGiveRecursive(lock); }
};

String textOf(const Table& t) {
  String out;
  for (int i = 0; i < t.n; i++) {
    const Entry& e = t.e[i];
    if (out.length()) out += ';';
    out += e.address; out += ':';
    out += e.target;  out += ':';
    out += String(e.min, 3); out += ':';
    out += String(e.max, 3); out += ':';
    out += String(e.group);
  }
  return out;
}

/* One line → an entry. The address is everything before the last four ':'. */
bool parse(String line, Entry& e) {
  line.trim();
  if (!line.length() || line[0] == '#') return false;
  int c[4];
  int from = line.length();
  for (int i = 3; i >= 0; i--) {
    c[i] = line.lastIndexOf(':', from - 1);
    if (c[i] <= 0) return false;
    from = c[i];
  }
  const String address = line.substring(0, c[0]);
  String target = line.substring(c[0] + 1, c[1]); target.trim();
  if (address.length() < 2 || address[0] != '/' || address.length() >= ADDRESS || !target.length()
      || target.length() >= sizeof(e.target)) return false;
  memset(&e, 0, sizeof e);
  strlcpy(e.address, address.c_str(), sizeof e.address);
  strlcpy(e.target, target.c_str(), sizeof e.target);
  e.min = line.substring(c[1] + 1, c[2]).toFloat();
  e.max = line.substring(c[2] + 1, c[3]).toFloat();
  const long g = line.substring(c[3] + 1).toInt();
  e.group = (uint8_t)((g < 0 || g > AudioEngine::GROUP_MAX) ? 0 : g);
  return true;
}

/* Read apart, set at once: an OSC message sees the old table or the new one. */
int setTable(Table* t, bool interface, const String& s, int& refused) {
  refused = 0;
  if (!t) return 0;
  Table* scratch = newTable();
  if (!scratch) return 0;
  Table& nt = *scratch;
  int from = 0;
  while (from < (int)s.length()) {
    int to = from;
    while (to < (int)s.length() && s[to] != ';' && s[to] != '\n') to++;
    Entry e;
    if (parse(s.substring(from, to), e)) {
      if (isInterfaceTarget(e.target) != interface || nt.n >= MAX) refused++;
      else nt.e[nt.n++] = e;
    }
    from = to + 1;
  }
  int n;
  { Lock l; *t = nt; n = t->n; }
  heap_caps_free(scratch);
  return n;
}

void keep(bool interface) {
  const String t = text(interface);
  if (interface) { Differe::nvsChaine(NVS_SPACE, NVS_KEY, t); return; }
  if (!t.length()) {
    const String path = Repertoire::chemin(Repertoire::OSC);
    if (path.length()) Differe::supprimerFichier(path.c_str());
    return;
  }
  String reason;
  if (!Repertoire::assurerOuverte("", reason)) {
    Serial.printf("[OscMap] table NON memorisee : %s\n", reason.c_str());
    return;
  }
  String body = t;
  body.replace(';', '\n');
  const String f = String(HEADER) + body + "\n";
  Differe::poserFichierCopie(Repertoire::chemin(Repertoire::OSC).c_str(), f.c_str(), f.length());
}

void readComposition() {
  const String path = Repertoire::chemin(Repertoire::OSC);
  std::shared_ptr<char> raw; size_t n = 0;
  String t;
  if (path.length() && Differe::lire(path.c_str(), raw, n)) t.concat(raw.get(), (unsigned)n);
  int refused = 0;
  const int k = setTable(compo, false, t, refused);
  if (k) Serial.printf("[OscMap] %d adresse(s) OSC de la composition ouverte\n", k);
}

void apply(const Entry& e, float value) {
  const float x = value < 0 ? 0.0f : (value > 1 ? 1.0f : value);
  if (isInterfaceTarget(e.target)) {
    nidmi_sys_recevoir(e.target, value > 0 ? e.min + x * (e.max - e.min) : 0.0f);
    return;
  }
  CcMap::applyTarget(e.target, x, e.min, e.max, e.group);
}

}  // namespace

bool isInterfaceTarget(const char* target) { return target && !strncmp(target, "sys.", 4); }

void mount() {
  if (!compo) compo = newTable();
  if (!iface) iface = newTable();
  String t;
  Preferences p;
  if (p.begin(NVS_SPACE, true)) { t = p.getString(NVS_KEY, ""); p.end(); }
  int refused = 0;
  const int k = setTable(iface, true, t, refused);
  if (k) Serial.printf("[OscMap] %d adresse(s) OSC de l'interface\n", k);
  readComposition();
}

void reload() {
  disarm();
  readComposition();
}

int received(const char* address, float value) {
  if (!address || !*address || !compo || !iface) return 0;
  /* Learning: the armed target takes this address — one target of a group, one address: learning it
     again replaces its entry (as CcMap). */
  char learnt[32] = {0};
  bool interface = false;
  int n = 0;
  {
    Lock l;
    if (armedTarget[0]) {
      interface = isInterfaceTarget(armedTarget);
      Table& t = interface ? *iface : *compo;
      int place = -1;
      for (int i = 0; i < t.n; i++)
        if (!strcmp(t.e[i].target, armedTarget) && t.e[i].group == armedGroup) { place = i; break; }
      if (place < 0 && t.n < MAX) place = t.n;
      if (place >= 0) {
        Entry& e = t.e[place];
        memset(&e, 0, sizeof e);
        strlcpy(e.address, address, sizeof e.address);
        strlcpy(e.target, armedTarget, sizeof e.target);
        e.min = armedMin; e.max = armedMax; e.group = armedGroup;
        if (place == t.n) t.n++;
        strlcpy(learnt, armedTarget, sizeof learnt);
      } else Serial.println("[OscMap] table pleine — apprentissage abandonne");
      armedTarget[0] = 0;
    }
    /* Applied under the lock, no copy: the targets only post (effects, flux, the loop's flags). */
    for (const Table* t : {compo, iface})
      for (int i = 0; i < t->n; i++)
        if (!strcmp(t->e[i].address, address)) { apply(t->e[i], value); n++; }
  }
  if (learnt[0]) {
    keep(interface);
    const String a = String("NIDMI_OSC_LEARNT:") + address + "|" + learnt;
    nidmi_ws_pousser(a.c_str());
    Serial.printf("[OscMap] appris : %s -> %s\n", address, learnt);
  }
  return n;
}

void arm(const char* target, float mn, float mx, uint8_t group) {
  if (!target || !*target) { disarm(); return; }
  Lock l;
  strlcpy(armedTarget, target, sizeof armedTarget);
  armedMin = mn; armedMax = mx;
  armedGroup = group > AudioEngine::GROUP_MAX ? 0 : group;
}

void disarm() { Lock l; armedTarget[0] = 0; }
String armed() { Lock l; return String(armedTarget); }

String text(bool interface) {
  const Table* t = interface ? iface : compo;
  if (!t) return String();
  Lock l;
  return textOf(*t);
}

int setText(bool interface, const String& t, int& refused) {
  const int n = setTable(interface ? iface : compo, interface, t, refused);
  keep(interface);
  return n;
}

}  // namespace OscMap
