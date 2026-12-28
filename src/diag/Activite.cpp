#include "Activite.h"

#include <atomic>
#include <stdio.h>

#include "../server/ServerCore.h"   // nidmi_ws_quelqu_un_ecoute, nidmi_ws_pousser
#include "../audio/AudioEngine.h"   // les cretes des voix, pour les vu-metres (§169)
#include "../audio/Constellations.h"
#include "../audio/Instruments.h"   // where the notes fall on their blocks' snapshot fields
#include "../audio/Effects.h"       // … and where the effects are on theirs
#include "../config/Live.h"         // locked: nothing published (§363)

/* Voir Activite.h. Trois mots de 32 bits : les OU 32 bits sont sans verrou
 * sur ce processeur (S32C1I), un mot de 64 bits ne l'aurait pas ete. */
namespace {
  std::atomic<uint32_t> g_sources{0};
  std::atomic<uint32_t> g_brochesBas{0};
  std::atomic<uint32_t> g_brochesHaut{0};
  uint32_t g_dernierePublication = 0;
  uint32_t g_genListesPubliee = 0;        // l'etat des play list deja annonce (§196)
  constexpr uint32_t PERIODE_MS = 100;    // 10 Hz : l'oeil suit un vu-metre
  constexpr uint8_t  BLOCS_VU   = 12;     // the sample voices, the kits, the instruments (§220)
}

namespace Activite {

void noter(uint32_t sources) {
  g_sources.fetch_or(sources, std::memory_order_relaxed);
}

/* The held settings last said (NIDMI_HELD): 0, none. */
constexpr uint8_t HELD_MAX = 14;
static uint32_t g_heldSaid = 0;
static uint8_t  g_heldAge = 0;

/* THE SEQUENCERS OF THE SCRIPTS: where each is, told ten times a second at most to the pages that show one (SEQUENCERS:1). Written
 * under the scripts' lock, read by the loop: `fresh` comes last. */
struct StepAt { uint32_t step; uint8_t link, index, place; volatile bool fresh; };
constexpr uint8_t STEPS_AT = 12;
static StepAt g_steps[STEPS_AT] = {};
void noteStep(uint8_t link, uint8_t index, uint32_t step, uint8_t place) {
  if (!nidmi_ws_abonne(NIDMI_ABO_SEQUENCERS)) return;
  StepAt* to = nullptr;
  for (StepAt& s : g_steps) { if (s.fresh && s.link == link && s.index == index) { to = &s; break; } if (!s.fresh && !to) to = &s; }
  if (to) { to->step = step; to->link = link; to->index = index; to->place = place; to->fresh = true; }
}
static void pushSteps() {
  char at[216];
  int k = snprintf(at, sizeof at, "NIDMI_SEQ:");
  const int empty = k;
  for (StepAt& s : g_steps) if (s.fresh && k < (int)sizeof at - 28) {
    s.fresh = false;
    k += snprintf(at + k, sizeof at - k, "%s%u:%u:%lu:%u", k > empty ? "," : "", (unsigned)s.link, (unsigned)s.index, (unsigned long)s.step, (unsigned)s.place);
  }
  if (k > empty) nidmi_ws_pousser_aux_abonnes(NIDMI_ABO_SEQUENCERS, at);
}

void noterBroche(uint8_t gpio) {
  if (gpio < 32)      g_brochesBas.fetch_or(1u << gpio, std::memory_order_relaxed);
  else if (gpio < 64) g_brochesHaut.fetch_or(1u << (gpio - 32), std::memory_order_relaxed);
  g_sources.fetch_or(BROCHE, std::memory_order_relaxed);
}

/* Points of planes: a frame of the queue (ServerCore, kTrameMax) cut into two, never inside a point. */
static void pushSpots(const char* key, const SnapshotFields::Spot* spot, uint8_t n) {
  char at[216];
  const int K = (int)strlen(key);
  int k = 0;
  for (uint8_t i = 0; i < n; i++) {
    if (k > (int)sizeof at - 32) { nidmi_ws_pousser(at); k = 0; }
    if (!k) { memcpy(at, key, K); k = K; }
    k += snprintf(at + k, sizeof at - k, "%s%lu:%u:%d:%d", k > K ? "," : "", (unsigned long)spot[i].bloc, (unsigned)spot[i].voice,
                  (int)(spot[i].x * 1000.0f), (int)(spot[i].y * 1000.0f));
  }
  if (k) nidmi_ws_pousser(at);
}

void publier(uint32_t maintenant) {
  if ((uint32_t)(maintenant - g_dernierePublication) < PERIODE_MS) return;
  g_dernierePublication = maintenant;
  /* Les voix ne mesurent leur crete que si quelqu'un regarde (§169) — et personne ne regarde une
   * carte verrouillee (§363) : ni vu-metres, ni activite, ni position, ni clips des play lists. */
  const bool ecoute = nidmi_ws_quelqu_un_ecoute() && !Live::verrouille();
  AudioEngine::fixerMesureVu(ecoute);
  /* On VIDE a chaque periode, qu'on publie ou non : sans onglet, un bit pose
   * il y a une heure ne doit pas s'allumer a la prochaine ouverture. */
  const uint32_t s = g_sources.exchange(0, std::memory_order_relaxed);
  const uint32_t b = g_brochesBas.exchange(0, std::memory_order_relaxed);
  const uint32_t h = g_brochesHaut.exchange(0, std::memory_order_relaxed);
  uint32_t blocs[BLOCS_VU]; uint16_t cg[BLOCS_VU], cd[BLOCS_VU];
  const uint8_t n = AudioEngine::releverCretes(blocs, cg, cd, BLOCS_VU);
  /* LES PLAY LIST (§196) : le clip que chacune joue, a chaque changement —
   * un depart, une fin, un arret, une liste qui arrive ou part. L'etat ENTIER,
   * « NIDMI_LISTE:<bloc>:<clip>,… » (vide : aucune liste) : une trame perdue
   * se rattrape a la suivante. Jamais d'attente : si un ecrivain tient les
   * listes, on reessaie a la prochaine periode. */
  const uint32_t gl = AudioEngine::generationListes();
  if (ecoute && gl != g_genListesPubliee) {
    uint32_t lb[AudioEngine::LISTES_MAX]; uint8_t lc[AudioEngine::LISTES_MAX], ln[AudioEngine::LISTES_MAX];
    const int nl = AudioEngine::etatListes(lb, lc, ln, AudioEngine::LISTES_MAX, /*attendre=*/false);
    if (nl >= 0) {
      char liste[16 + AudioEngine::LISTES_MAX * 16];
      int k = snprintf(liste, sizeof liste, "NIDMI_LISTE:");
      for (int i = 0; i < nl && k > 0 && k < (int)sizeof liste - 16; i++)
        k += snprintf(liste + k, sizeof liste - k, "%s%lu:%u", i ? "," : "",
                      (unsigned long)lb[i], (unsigned)lc[i]);
      if (nidmi_ws_pousser(liste)) g_genListesPubliee = gl;
    }
  }
  /* WHERE EACH SOUND READS (§278): its own frame, only while a sample voice plays — the app's
   * play bar. Beside the activity frame, which is already near its 216 characters. */
  if (ecoute) {
    uint32_t pb[BLOCS_VU]; uint16_t pp[BLOCS_VU];
    const uint8_t np = AudioEngine::readPositions(pb, pp, BLOCS_VU);
    if (np) {
      char pos[216];
      int k = snprintf(pos, sizeof pos, "NIDMI_POS:");
      for (uint8_t i = 0; i < np && k > 0 && k < (int)sizeof pos - 16; i++)
        k += snprintf(pos + k, sizeof pos - k, "%s%lu:%u", i ? "," : "", (unsigned long)pb[i], (unsigned)pp[i]);
      nidmi_ws_pousser(pos);   // a full queue drops it: the next one comes in 100 ms
    }
  }
  if (ecoute) pushSteps();
  /* WHERE THE NOTES ARE ON THEIR BLOCKS' SNAPSHOT FIELDS (SnapshotFieldCore.h), while they sound: the dots of the app's plane. */
  if (ecoute) {
    Instruments::Spot spot[12];
    uint8_t ns = 0;
    for (uint8_t c = 0; c < AudioEngine::CUE_SLOTS; c++) {
      ns += Effects::spots(c, spot + ns, (uint8_t)(6 - (ns < 6 ? ns : 6)));      // half of them at most
      ns += Instruments::spots(c, spot + ns, (uint8_t)(12 - ns));
    }
    pushSpots("NIDMI_SNAPSHOT_FIELD:", spot, ns);
    /* … and on the constellations of their racks (Constellations.h). */
    ns = 0;
    for (uint8_t c = 0; c < AudioEngine::CUE_SLOTS; c++) ns += Constellations::spots(c, spot + ns, (uint8_t)(12 - ns));
    pushSpots("NIDMI_CONSTELLATION:", spot, ns);
    /* THE SETTINGS A CC OR AN AUTOMATION HOLDS on those fields, of the cue that plays: « NIDMI_HELD:<block>:<setting>:<value>,… »,
     * all of them (the setting by its place in module.json); empty once when none is left. On a change, and once a second for
     * a page just opened. */
    SnapshotFields::Held h[HELD_MAX];
    const int8_t playing = AudioEngine::slotCourant();
    uint8_t nh = 0;
    if (playing >= 0) {
      nh = Instruments::held((uint8_t)playing, h, HELD_MAX);
      nh += Effects::held((uint8_t)playing, h + nh, (uint8_t)(HELD_MAX - nh));
    }
    char held[216];
    int k = snprintf(held, sizeof held, "NIDMI_HELD:");
    for (uint8_t i = 0; i < nh && k > 0 && k < (int)sizeof held - 28; i++)
      k += snprintf(held + k, sizeof held - k, "%s%lu:%u:%.5g", i ? "," : "", (unsigned long)h[i].bloc, (unsigned)h[i].param, (double)h[i].value);
    uint32_t sum = 2166136261u;
    for (const char* c = held; *c; c++) sum = (sum ^ (uint8_t)*c) * 16777619u;
    if ((sum != g_heldSaid && (nh || g_heldSaid)) || (nh && ++g_heldAge >= 10)) {
      if (nidmi_ws_pousser(held)) { g_heldSaid = nh ? sum : 0; g_heldAge = 0; }
    }
  }
  if ((!s && !n) || !ecoute) return;
  /* UNE trame pour l'activite ET les vu-metres : autant de paquets de moins.
   * Les cretes en millemes de la pleine echelle (32 767), bornees a 1000 :
   * au-dela, la voix sature, la barre est pleine. */
  char trame[216];
  int l = snprintf(trame, sizeof trame, "NIDMI_ACT:%lx,%lx,%lx",
                   (unsigned long)s, (unsigned long)b, (unsigned long)h);
  for (uint8_t k = 0; k < n && l > 0 && l < (int)sizeof trame - 24; k++) {
    const unsigned g = (unsigned)((cg[k] >= 32767) ? 1000 : (cg[k] * 1000u) / 32767u);
    const unsigned d = (unsigned)((cd[k] >= 32767) ? 1000 : (cd[k] * 1000u) / 32767u);
    l += snprintf(trame + l, sizeof trame - l, "%c%lu:%u:%u",
                  k ? ',' : ';', (unsigned long)blocs[k], g, d);
  }
  nidmi_ws_pousser(trame);   // file pleine : la trame est jetee, sans attendre
}

}  // namespace Activite
