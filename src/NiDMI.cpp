#include "config/TaskPriorities.h"
#include "NiDMI.h"
#include <soc/rtc_cntl_reg.h>
#include "server/ServerCore.h"
#include "managers/ComponentManager.h"
#include "utils/PinMapper.h"
#include "midi/MidiRouter.h"
#include "midi/DinMidi.h"
#include "midi/ModuleMidi.h"
#include "hardware/CvIo.h"
#include "audio/AudioIn.h"
#include "midi/CcMap.h"
#include "midi/TransportNotes.h"   // the transport notes of the Settings (§215)
#include "mapping/MappingEngine.h"
#include "network/UsbMidiManager.h"
#include "network/UsbNetBootstrap.h"
#include "network/FixedIp.h"
#include <esp_heap_caps.h>
#include <esp_system.h>
#include "server/WebDebugConsole.h"
#include "Globals.h"
#include <Preferences.h>
#include <WiFi.h>
#include "audio/AudioEngine.h"
#include "config/SdCard.h"
#include "audio/SdStream.h"
#include "audio/Effects.h"     // the effects' PSRAM, in the memory report (§217)
#include "audio/modules/External.h"   // the externals, kept in storage (§398)
#include "audio/LiveChain.h"             // a live chain that waits for its externals (§467)
#include "audio/Instruments.h" // the instrument modules' (§378)
#include "audio/SfzStore.h"
#include "audio/SampleStore.h"
#include "audio/ProcessCosts.h"
#include "audio/CardText.h"     // what talk says of the card (§410)
#include "audio/TestLane.h"     // the test lane (§412)
#include "osc/OscMap.h"         // OSC learn (§413)
#include "audio/BlockLoads.h"  // each block's load, with the cores' (§235)
#include "mapping/CueStore.h"
#include "mapping/CompoStore.h"
#include "mapping/Repertoire.h"
#include "mapping/ScriptStore.h"
#include "config/StorageIndex.h"
#include "config/EcrituresDifferees.h"
#include "config/Instrument.h"
#include "config/Live.h"
#include "diag/SurveillantFlash.h"
#include "diag/JournalAvant.h"
#include "diag/HealthLog.h"
#include "diag/Activite.h"
#include "diag/Chronos.h"
#include "diag/HeapTrough.h"
#include "mapping/VocabulaireEmbarque.h"
#include "sync/SharedClock.h"
#include "sync/CardBeacon.h"
#include "sync/GroupGo.h"           // what the park shows, said to the servers that call (§477)
#if defined(NIDMI_USB_MIDI_SUPPORTED) && NIDMI_USB_MIDI_ENABLED_AT_COMPILE_TIME
#include <esp32-hal-tinyusb.h>
#endif

// Variables globales pour la gestion des composants
MidiRouter g_midiRouter;
ComponentManager g_componentManager;

// Configuration STA mise en cache pour permettre une reconnexion automatique
static String g_staSsid;
static String g_staPass;
static String g_staIpStr;
static String g_staGwStr;
static String g_staSnStr;

// Gestion de la reconnexion STA (backoff exponentiel pour éviter le spam série
// et les tentatives inutiles quand le réseau est durablement absent)
static unsigned long g_lastStaConnectAttempt = 0;
static const unsigned long STA_RECONNECT_BASE_MS = 10000;  // 1re tentative après 10 s
static const unsigned long STA_RECONNECT_MAX_MS  = 60000;  // plafond du backoff
/* THE BOOT HOLDS THE STA FOR THE CABLE (MESURES §244). With « cable prioritaire » (or the
 * standalone instrument), the WiFi was joined at every boot only to be cut 12 s later, when
 * the cable proved alive — ~30 KB of internal RAM for those seconds, the heap down to a few
 * KB. The radio still starts at boot (§142: it is the path that works), as an access point;
 * the box is joined only if the cable does not take over: no computer on the USB bus at 6 s,
 * the cable not alive at 30 s, the rule removed, the WiFi forced. Never after two crashes in
 * a row: then the board boots as before. */
static bool g_holdSta = false;
static const unsigned long HOLD_NO_HOST_MS = 6000;
static const unsigned long HOLD_MAX_MS     = 30000;
/* ── LE CABLE OU LE WIFI ─────────────────────────────────────────────────────
 * « On n'a pas besoin de deux acces en simultane : soit l'un, soit l'autre. »
 * Mesure (MESURES §147), son charge, sous charge : cable seul, MIDI 0 retard et
 * 0 sous-alimentation ; WiFi allume, des retards MIDI et des decrochages — les
 * paquets de la radio passent avant tout. (La memoire, elle, ne l'impose plus
 * depuis le §152 : WiFi allume, 31 732 o d'un seul tenant.)
 *
 * Qui decide : « LE WIFI : TROIS REGLES, UN SEUL CHEF » — le forcage,
 * l'instrument autonome, puis la bascule « cable prioritaire », qui coupe la
 * radio quand le cable VIT et la rallume des qu'il se tait. La preuve de vie,
 * ce sont des TRAMES RECUES de l'hote (linkUp() a ete vu vrai sur un lien mort,
 * §140, §143) ; au repos un Mac se tait jusqu'a une minute : on le sonde
 * (§148). Le demarrage, lui, allume TOUJOURS la radio (§142) : on coupe en
 * marche.
 *
 * L'ESSAI coupe le WiFi N secondes sur son SEUL minuteur, pour mesurer. Il
 * marche sur tous les builds. Refuse pendant qu'une regle tient le WiFi coupe :
 * il n'y aurait rien a mesurer. */
static volatile bool g_essaiDemande = false;
static unsigned long g_essaiDemandeA = 0;
static unsigned long g_essaiDureeDemandee = 10000;
struct EssaiWifi {
    bool enCours = false, fait = false, mesurePendant = false, mesureApres = false;
    unsigned long debut = 0, fin = 0, dureeMs = 0;
    uint32_t blocAvant = 0,   tasAvant = 0;
    uint32_t blocPendant = 0, tasPendant = 0;
    uint32_t blocApres = 0,   tasApres = 0;
};
static EssaiWifi g_essai;
static unsigned long g_staReconnectInterval = STA_RECONNECT_BASE_MS;
static bool g_staWasConnected = false;  // pour logguer les transitions STA (visibilité)

// Version du schéma de données NVS. À INCRÉMENTER quand le format stocké en NVS
// change de façon incompatible (clés/types JSON, layout des blobs mux, etc.).
// Au boot, si la version stockée diffère, la config (pins/mux/mappings) est
// réinitialisée mais le réseau (STA + mDNS) est préservé -> évite de charger
// d'anciennes données dans une nouvelle structure (crash / valeurs fausses).
static const uint32_t NIDMI_NVS_SCHEMA_VERSION = 1;

// Demande de rechargement des configs pins depuis l'API (débounce 500 ms pour grouper les sauvegardes séquentielles)
static volatile bool g_requestReloadPins = false;
static unsigned long g_reloadRequestTime = 0;
extern "C" void nidmi_requestReloadPins(){
    g_requestReloadPins = true;
    g_reloadRequestTime = millis();
}

/* A CRASH ON DEMAND, for the bench (MESURES §244): what the board does after a real crash —
 * the boot guard, the resume of the show — can only be tried by crashing it. Raised by
 * /api/diag/crash, done by the loop: a panic, as a fault in the loop would be. */
static volatile bool g_crashAsked = false;
extern "C" void nidmi_requestCrash(){ g_crashAsked = true; }

// Redémarrage différé (depuis la loop, pas depuis le handler HTTP — évite de couper la NVS en plein écriture)
static volatile bool g_requestReboot = false;
static unsigned long g_rebootRequestTime = 0;
/* Le redemarrage etait CONFIE A LA BOUCLE. Cela marche tant que la boucle
 * tourne — mais apres un OTA, elle ne tourne plus : l'ecriture de l'image
 * laisse le coeur applicatif fige (journal : « [OTA] Image validee,
 * redemarrage... » puis plus rien, tache audio comprise), si bien que
 * ESP.restart() n'etait jamais atteint. La carte restait en vie par sa seule
 * pile reseau : elle repondait en HTTP, mais ne redemarrait pas, ne rechargeait
 * pas ses configs, et l'image fraichement ecrite n'etait jamais lancee. Il
 * fallait la debrancher.
 *
 * On confie donc le redemarrage a une TACHE DEDIEE, qui dort deux secondes —
 * le temps que la reponse HTTP parte — puis redemarre. Elle ne depend de rien
 * d'autre. La boucle garde son propre chemin pour les cas ordinaires. */
static void tacheRedemarrage(void*) {
    vTaskDelay(pdMS_TO_TICKS(2000));
    Differe::toutEcrireMaintenant();   // ce qui attendait le silence : le son s'arrete
    esp_restart();
}

/* ── QUI A DEMANDE LE REDEMARRAGE ─────────────────────────────────────────
 * Constate le 23/09 : la carte a redemarre seule, sans le son, et personne ne
 * savait pourquoi. reset_reason disait « logiciel » — donc on le lui avait
 * DEMANDE — mais rien ne disait qui. Trois chemins le peuvent (identifiants
 * WiFi, flash, redemarrage par l'API), et la carte n'en gardait aucune trace.
 *
 * La RTC RAM survit a un redemarrage logiciel (pas a une coupure de courant) :
 * on y depose QUI a demande, au moment de la demande, et le demarrage suivant
 * le lit puis l'efface. Meme procede que la phase des broches (§42). Si le
 * redemarrage suivant n'a ete demande par personne — panique, chien de garde —
 * il n'y aura rien a lire : c'est voulu, ce n'etait pas une demande. */
RTC_NOINIT_ATTR static char     s_redemParRtc[48];
RTC_NOINIT_ATTR static uint32_t s_redemMagie;
RTC_NOINIT_ATTR static uint32_t s_aVideMagie;
static const uint32_t REDEM_MAGIE = 0x52454445UL;   // "REDE"
static const uint32_t AVIDE_MAGIE = 0x56494445UL;   // "VIDE"
static char s_redemPar[48] = "";
static bool s_demarreAVide = false;

static void noterDemandeur(const char* par) {
    strlcpy(s_redemParRtc, (par && *par) ? par : "?", sizeof(s_redemParRtc));
    s_redemMagie = REDEM_MAGIE;
}

/* Au tout debut de nidmi_begin(), avant que quoi que ce soit ne redemarre. */
static void capturerDemandeur() {
    if (s_redemMagie == REDEM_MAGIE) {
        s_redemParRtc[sizeof(s_redemParRtc) - 1] = '\0';
        strlcpy(s_redemPar, s_redemParRtc, sizeof(s_redemPar));
    } else {
        s_redemPar[0] = '\0';
    }
    s_redemMagie = 0;   // consomme : un redemarrage NON demande ne le re-affichera pas
}

extern "C" const char* nidmi_redemarrageDemandePar() { return s_redemPar; }

/* ── DEMARRER A VIDE, UNE FOIS ──────────────────────────────────────────────
 * « Decharger le moteur et redemarrer » ecrivait « aucun moteur » en NVS : la
 * carte repartait sans le son, et RESTAIT sans le son a tous les demarrages
 * suivants, jusqu'a ce que quelqu'un le rende a la main. Une carte qui se tait
 * pour toujours apres un geste de depannage est un piege sur scene.
 *
 * Desormais le demarrage a vide vaut pour UN demarrage : un drapeau en RTC,
 * consomme par restaurerAuBoot(). Rien n'est touche — le son est celui que la
 * composition ouverte emploie, et il revient au redemarrage suivant. */
extern "C" void nidmi_demanderDemarrageAVide() { s_aVideMagie = AVIDE_MAGIE; }
extern "C" bool nidmi_prendreDemarrageAVide() {
    const bool oui = (s_aVideMagie == AVIDE_MAGIE);
    s_aVideMagie = 0;
    if (oui) s_demarreAVide = true;
    return oui;
}
extern "C" bool nidmi_demarreAVide() { return s_demarreAVide; }

/* ── LA SANTE DE LA CARTE ────────────────────────────────────────────────────
 * « Indiquer qu'il y a un souci suffit ; on rentre dans les reglages pour les
 * details. » La CARTE decide s'il y a un souci — l'app ne fait que l'afficher.
 * Recalculer ces seuils cote navigateur, c'est deux verites qui divergent.
 *
 * Et elle l'ANNONCE quand ca change, sans se faire sonder : sonder est ce qui
 * la fait giguer (MESURES §82). Meme chemin que l'annonce des cues.
 *
 * Chaque cause, et pourquoi ce seuil :
 *   son_coupe    le garde-fou de demarrage a coupe l'audio (§138).
 *   decrochages  une sous-alimentation audio — un craquement. Tenue 60 s :
 *                un decrochage dure quelques ms, il faut avoir le temps de le voir.
 *   charge       rendu audio a 85 % du budget ou plus.
 *   memoire      le TOTAL libre est descendu sous 3 072 o depuis l'allumage —
 *                le seuil de la jauge « Creux », mesure : en dessous, des
 *                requetes se perdent. PAS le plus gros bloc : avec le son et un
 *                onglet ouvert, il est normalement a ~8 000, et un voyant qui
 *                s'allume en usage normal ne signale plus rien.
 *   reprises     une reprise refusee, file pleine. Tenue 60 s.
 *   plantage     le demarrage en cours fait suite a une panique, un chien de
 *                garde ou une chute de tension.
 *   sd_absente   la carte SD est declaree et ne repond pas (apres deux tentatives).
 *   sd_perdue    elle repondait, et ne repond plus — ou elle a ete perdue dans la derniere
 *                minute, meme retrouvee depuis (retiree, mauvais contact : un fil douteux).
 *   sd_ralentie  son bus a ralenti de lui-meme (fil douteux) : moins de flux a la fois.
 *   sd_flux      un flux a manque de donnees, une note n'a pas trouve son debut ou son
 *                flux, une lecture a echoue — dans la derniere minute.
 *   debranche    un capteur declare sur une broche ou rien ne semble branche : il se tait (§512).
 * Un mot de 16 bits, ecrit par la boucle seule et lu par les routes : pas de chaine
 * partagee entre deux taches (§20, piege 11). */
enum : uint16_t {
    SANTE_SON_COUPE = 1, SANTE_DECROCHAGES = 2, SANTE_CHARGE = 4,
    SANTE_MEMOIRE = 8,   SANTE_REPRISES = 16,   SANTE_PLANTAGE = 32,
    SANTE_SD_ABSENTE = 64, SANTE_SD_PERDUE = 128, SANTE_SD_RALENTIE = 256, SANTE_SD_FLUX = 512,
    SANTE_DEBRANCHE = 1024
};
static volatile uint16_t s_sante = 0;
static unsigned long s_santeProchain = 0, s_decrochagesJusqua = 0, s_reprisesJusqua = 0, s_sdFluxJusqua = 0, s_sdPerdueJusqua = 0;
static uint32_t s_sousAlimAvant = 0, s_refusAvant = 0, s_sdTroubleAvant = 0, s_sdPerduAvant = 0;

extern "C" unsigned short nidmi_sante() { return s_sante; }
extern "C" void nidmi_santeTexte(unsigned short f, char* out, unsigned n) {
    static const struct { uint16_t bit; const char* nom; } CAUSES[] = {
        { SANTE_SON_COUPE, "son_coupe" }, { SANTE_DECROCHAGES, "decrochages" },
        { SANTE_CHARGE, "charge" },       { SANTE_MEMOIRE, "memoire" },
        { SANTE_REPRISES, "reprises" },   { SANTE_PLANTAGE, "plantage" },
        { SANTE_SD_ABSENTE, "sd_absente" }, { SANTE_SD_PERDUE, "sd_perdue" },
        { SANTE_SD_RALENTIE, "sd_ralentie" }, { SANTE_SD_FLUX, "sd_flux" },
        { SANTE_DEBRANCHE, "debranche" } };
    if (!out || !n) return;
    out[0] = '\0';
    for (const auto& c : CAUSES) {
        if (!(f & c.bit)) continue;
        if (out[0]) strlcat(out, ",", n);
        strlcat(out, c.nom, n);
    }
}

/* THE LOAD OF THE TWO CORES (§210), for the app's menu bar: once a second, from the
 * idle task's run-time counter of each core (a read, not a walk of the tasks — no
 * scheduler suspended), sent ONLY to the tabs that asked (CPU_LOAD:1). Never polled.
 * And EACH BLOCK's share of its core (§235), for the blocks of the grid, after a ';':
 * "NIDMI_CPU:<c0>,<c1>;<block>:<core>:<tenths>,…" — measured only while a tab asks. A
 * second the flash stopped the cores for more than 5 ms sends the second before: the stop
 * falls into whatever block was rendering, and would show as its load. */
static void announceLoad() {
    static uint32_t next = 0, lastUs = 0, lastIdle[2] = {0, 0}, lastFlash = 0;
    constexpr size_t BLOCKS_LEN = BlockLoads::MAX * 18 + 1;   // "4294967295:1:1000," each
    static char* lastBlocks = nullptr;                         // PSRAM: not .bss
    if (!lastBlocks) lastBlocks = (char*)heap_caps_calloc(1, BLOCKS_LEN, MALLOC_CAP_SPIRAM);
    if (!lastBlocks) return;
    const uint32_t now = millis();
    if ((long)(now - next) < 0) return;
    next = now + 1000;
    const uint32_t us = (uint32_t)esp_timer_get_time();
    const uint32_t idle[2] = {(uint32_t)ulTaskGetIdleRunTimeCounterForCore(0),
                              (uint32_t)ulTaskGetIdleRunTimeCounterForCore(1)};
    const uint32_t dt = us - lastUs;
    int load[2] = {0, 0};
    for (int c = 0; c < 2; c++) {
        const uint32_t di = idle[c] - lastIdle[c];
        load[c] = dt ? 100 - (int)((uint64_t)di * 100 / dt) : 0;
        load[c] = load[c] < 0 ? 0 : (load[c] > 100 ? 100 : load[c]);
        lastIdle[c] = idle[c];
    }
    const bool first = (lastUs == 0);
    lastUs = us;
    const uint32_t flash = SurveillantFlash::cyclesSinceBoot();
    const uint32_t stopped = flash - lastFlash;
    lastFlash = flash;
    const bool followed = nidmi_ws_abonne(NIDMI_ABO_CHARGE);
    const bool was = BlockLoads::enabled();
    BlockLoads::setEnabled(followed);
    if (first || !followed) return;
    if (!was) lastBlocks[0] = '\0';           // switched on now: nothing measured yet
    else if ((uint64_t)stopped * 200u < (uint64_t)dt * getCpuFrequencyMhz()) {
        BlockLoads::Load l[BlockLoads::MAX];
        const uint8_t n = BlockLoads::take(l, BlockLoads::MAX, dt);
        size_t at = 0;
        lastBlocks[0] = '\0';
        for (uint8_t i = 0; i < n && at < BLOCKS_LEN; i++)
            at += snprintf(lastBlocks + at, BLOCKS_LEN - at, "%s%lu:%u:%u", i ? "," : "",
                           (unsigned long)l[i].block, (unsigned)l[i].core, (unsigned)l[i].tenths);
    } else {
        BlockLoads::Load l[BlockLoads::MAX];
        BlockLoads::take(l, BlockLoads::MAX, dt);  // the counts move on; the second before is sent
    }
    char frame[24 + BLOCKS_LEN];
    snprintf(frame, sizeof frame, "NIDMI_CPU:%d,%d;%s", load[0], load[1], lastBlocks);
    nidmi_ws_envoyer_aux_abonnes(NIDMI_ABO_CHARGE, frame);
}

/* THE MEMORY OF THE CARD (§217), for the app's menu bar, beside the load: the PSRAM and who holds it
 * — the SFZ kits against THEIR budget (a kit beyond it is refused), the sounds of storage and of the SD,
 * the heads of the SD clips against theirs, the streams' buffers, the effects and the instruments — and
 * the internal RAM's largest block (what a tab's socket needs). To the tabs that follow the load, when
 * it changes (in KB) and every 10 s at the latest; at once to a tab that just asked. Never polled. */
static volatile bool s_memoryNow = false;
extern "C" void nidmi_announce_memory_now() { s_memoryNow = true; }

static void announceMemory() {
    static uint32_t next = 0, lastSent = 0;
    static char last[200] = "";
    const uint32_t now = millis();
    if ((long)(now - next) < 0 && !s_memoryNow) return;
    next = now + 1000;
    if (!nidmi_ws_abonne(NIDMI_ABO_CHARGE)) return;
    const auto kb = [](size_t b) { return (unsigned long)((b + 512) / 1024); };
    char frame[224];
    snprintf(frame, sizeof frame,
             "{\"psram\":[%lu,%lu,%lu],\"kits\":[%lu,%lu,%d],\"sounds\":%lu,\"heads\":[%lu,%lu],"
             "\"streams\":%lu,\"fx\":%lu,\"inst\":%lu,\"internal\":[%lu,%lu]}",
             kb(heap_caps_get_total_size(MALLOC_CAP_SPIRAM)), kb(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)),
             kb(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM)),
             kb(SfzStore::octets()), kb(SfzStore::budget()), SfzStore::enMemoire(),
             kb(SampleStore::octetsPsram()), kb(SdStream::headsBytes()), kb(SdStream::HEADS_BUDGET_BYTES),
             kb(SdStream::streamsBytes()), kb(Effects::psramBytes()),
             kb(Instruments::psramBytes()),
             kb(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
             kb(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)));
    const bool forced = s_memoryNow;
    s_memoryNow = false;
    if (!forced && !strcmp(frame, last) && now - lastSent < 10000) return;
    strlcpy(last, frame, sizeof last);
    lastSent = now;
    char out[216];
    snprintf(out, sizeof out, "NIDMI_MEM:%s", frame);
    nidmi_ws_envoyer_aux_abonnes(NIDMI_ABO_CHARGE, out);
}

static void verifierSante() {
    const unsigned long maintenant = millis();
    if ((long)(maintenant - s_santeProchain) < 0) return;
    s_santeProchain = maintenant + 1000;

    const AudioEngine::Metriques m = AudioEngine::metriques();
    uint16_t enCours = 0, maxVu = 0, capacite = 0; uint32_t refus = 0;
    MappingEngine::statsReprises(enCours, maxVu, refus, capacite);
    /* Les blocs en retard pendant une ecriture flash VOLONTAIRE — faite en
     * silence, annoncee au moteur (§156) — ont eu lieu, mais rien ne s'est
     * entendu : ils ne rallument pas le voyant. Tous les autres, si. */
    const uint32_t audibles = m.sousAlimentations - m.retardsEcritures;
    if (audibles > s_sousAlimAvant) s_decrochagesJusqua = maintenant + 60000;
    s_sousAlimAvant = audibles;
    if (refus > s_refusAvant) s_reprisesJusqua = maintenant + 60000;
    s_refusAvant = refus;

    const esp_reset_reason_t r = esp_reset_reason();
    uint16_t f = 0;
    if (m.bootCoupe)                                          f |= SANTE_SON_COUPE;
    if ((long)(s_decrochagesJusqua - maintenant) > 0)         f |= SANTE_DECROCHAGES;
    if (m.cyclesParEch * 100u >= 85u * 5000u)                 f |= SANTE_CHARGE;
    if (heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) < 3072) f |= SANTE_MEMOIRE;
    if ((long)(s_reprisesJusqua - maintenant) > 0)            f |= SANTE_REPRISES;
    if (r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT
        || r == ESP_RST_WDT || r == ESP_RST_BROWNOUT)         f |= SANTE_PLANTAGE;

    /* LA CARTE SD (§205), seulement si le composant est declare : une carte qui n'en a pas n'a
     * rien a en dire. */
    if (SdCard::declared()) {
        const char* sd = SdCard::state();
        /* A loss is held for a minute, like a dropout: the card may be back before the next
         * reading (1 s), and a flaky contact must not disappear from the light with it. */
        if (SdCard::lostCount() > s_sdPerduAvant) s_sdPerdueJusqua = maintenant + 60000;
        s_sdPerduAvant = SdCard::lostCount();
        if (!strcmp(sd, "lost") || (long)(s_sdPerdueJusqua - maintenant) > 0) f |= SANTE_SD_PERDUE;
        else if (!strcmp(sd, "absent") && SdCard::attempts() >= 2)            f |= SANTE_SD_ABSENTE;
        if (SdCard::mounted() && SdCard::frequency() < SdCard::SLOW_HZ) f |= SANTE_SD_RALENTIE;
        const uint32_t trouble = SdStream::trouble();
        if (trouble > s_sdTroubleAvant) s_sdFluxJusqua = maintenant + 60000;
        s_sdTroubleAvant = trouble;
        if ((long)(s_sdFluxJusqua - maintenant) > 0)                   f |= SANTE_SD_FLUX;
    }

    if (g_componentManager.unpluggedCount())                  f |= SANTE_DEBRANCHE;

    if (f == s_sante) return;
    s_sante = f;
    if (!nidmi_ws_quelqu_un_ecoute()) return;
    char trame[160] = "NIDMI_SANTE:";
    nidmi_santeTexte(f, trame + 12, sizeof(trame) - 12);
    nidmi_ws_pousser(trame);
}

extern "C" void nidmi_requestReboot(const char* par){
    noterDemandeur(par);
    g_rebootRequestTime = millis();
    g_requestReboot = true;
    // Filet de securite : si la boucle est morte, cette tache redemarre quand meme.
    // 4 Ko : elle vide les ecritures differees (LittleFS, NVS) avant de redemarrer.
    xTaskCreate(tacheRedemarrage, "reboot", 4096, nullptr, configMAX_PRIORITIES - 2, nullptr);
}

// Mode téléchargement (bootloader ROM), demandé par l'API. Même différé que le
// reboot : bloquer ici bloquerait async_tcp, donc la réponse HTTP ne partirait
// jamais — c'est ce qui s'était passé au premier essai.
static volatile bool g_requestDownload = false;
extern "C" void nidmi_requestDownloadMode(const char* par){
    noterDemandeur(par);
    g_rebootRequestTime = millis();
    g_requestDownload = true;
}

// Le cable OU le WiFi — voir « LE CABLE OU LE WIFI ».
extern "C" void nidmi_requestEssaiWifi(unsigned long dureeMs){
    g_essaiDureeDemandee = dureeMs;
    g_essaiDemandeA = millis();
    g_essaiDemande = true;
}
/* ── LA BASCULE « CABLE PRIORITAIRE » ─────────────────────────────────────
 * Deux etats. VEILLE : la radio est la ; si le cable vit sans interruption
 * CABLE_CONFIRMATION_MS, avec au moins CABLE_TRAMES_MIN trames, on la coupe.
 * CABLE : la radio est coupee ; elle revient AUSSITOT si le bus USB n'est plus
 * configure ou passe en veille (hote endormi, ou cable debranche : sans
 * detection de VBUS, un debranchement se voit ainsi), si l'emission expire,
 * ou si le reglage est retire ; et au bout de CABLE_SILENCE_MS sans une trame.
 *
 * LE SILENCE SE PROVOQUE. Au repos, un Mac se tait jusqu'a UNE MINUTE sur le
 * lien (22 trames en 5 min, ecarts de 50 a 61 s, MESURES §148) : attendre qu'il
 * parle ferait croire le cable mort — ou le rendrait lent a declarer mort.
 * Apres CABLE_SONDE_APRES_MS sans trame, la carte lui envoie une requete ARP
 * toutes les CABLE_SONDE_TOUS_MS ; un hote vivant repond toujours. Le cable
 * n'est « vivant » que si l'hote a un bail : sans adresse, pas de sonde, et
 * pas de coupure.
 * Apres un retour, pas de nouvelle coupure avant CABLE_RECOUPE_MS : un cable
 * qui clignote ne fait pas clignoter le WiFi.
 * Tout se passe dans nidmi_loop() : l'API ne fait que lever un drapeau, et la
 * NVS s'ecrit ici, hors du contexte async (§13). */
static const unsigned long CABLE_CONFIRMATION_MS = 10000;
static const unsigned long CABLE_CONFIRMATION_BOOT_MS = 2000;   // while the boot holds the STA (§244)
static const uint32_t      CABLE_TRAMES_MIN      = 3;
static const unsigned long CABLE_SILENCE_MS      = 30000;   // 4 sondes sans reponse (10, 15, 20, 25 s)
static const unsigned long CABLE_SONDE_APRES_MS  = 10000;
static const unsigned long CABLE_SONDE_TOUS_MS   = 5000;
static const unsigned long CABLE_RECOUPE_MS      = 30000;
static const unsigned long CABLE_RADIO_REESSAI_MS = 5000;
struct BasculeCable {
    bool lu = false;                  // reglage lu en NVS
    bool prioritaire = true;          // NVS "cable_prio" ; absent = oui
    bool tientLeWifi = false;         // etat CABLE : c'est nous qui avons coupe la radio
    unsigned long depuis = 0;         // entree dans l'etat courant
    uint32_t rx = 0, txExp = 0;       // derniers compteurs vus
    unsigned long dernierRx = 0, derniereExpiree = 0;
    unsigned long vivantDepuis = 0;   // fenetre de confirmation ; 0 = pas vivant
    uint32_t tramesFenetre = 0;
    unsigned long retourA = 0;        // dernier retour du WiFi (retours > 0)
    bool radioEnAttente = false;      // la radio n'a pas pu revenir : on reessaie
    unsigned long radioEchecA = 0;
    unsigned long derniereSonde = 0;
    uint32_t sondes = 0;
    uint32_t coupures = 0, retours = 0;
    const char* derniereCause = "";
    unsigned long dernierTic = 0;
};
static BasculeCable g_bascule;
static volatile int8_t g_basculeDemande = -1;   // -1 rien ; 0 retirer ; 1 activer

// La politique du WiFi (forcage, autonomie) — voir « LE WIFI : TROIS REGLES ».
struct PolitiqueWifi {
    bool lu = false;
    bool autonome = false;                 // NVS "standalone"
    bool force = false;                    // jamais memorise
    bool autonomeTient = false;            // c'est l'autonomie qui a coupe la radio
    unsigned long derniereRelanceScript = 0;
    bool sysInconnuDit = false;
};
// Les deux options, en NVS : lues au premier tour de wifiBoucle, memorisees
// par les ecritures differees (MESURES §184).
static const char* const NVS_OPTIONS_RESEAU = "nidmi";
static const char* const NVS_CLE_PRIORITAIRE = "cable_prio";
static const char* const NVS_CLE_AUTONOME = "standalone";
static PolitiqueWifi g_politique;
static volatile int8_t g_demandeAutonome = -1;   // -1 rien ; 0 retirer ; 1 activer
static volatile int8_t g_demandeForce = -1;
static volatile bool g_relanceDemandeScript = false;
/* THE TEST LANE BY A GESTURE (§413): sys.test = N (the signal N), sys.talk = N (what it says, N), sys.teststop.
 * Posted (one word: what << 8 | which), the loop starts it — a button's or a learnt OSC address's. */
static volatile uint16_t g_testDemande = 0;
static volatile bool g_sysInconnu = false;
/* Les demandes de TRANSPORT des scripts (MESURES §181) : posees par la tache du
 * script, executees par nidmi_loop au tour suivant. Un mot de bits pour les
 * gestes (front montant), un index pour sys.cue, deux options. */
enum : uint32_t { T_PLAY = 1, T_STOP = 2, T_PAUSE = 4, T_NEXT = 8, T_PREV = 16, T_FIRST = 32, T_PLAYSTOP = 64 };
static uint32_t g_transportDemande = 0;          // __atomic_* : deux taches de scripts
static volatile int16_t g_cueDemandee = -1;      // index ; -1 = rien
static volatile int16_t g_armDemandee = -2;      // §431 : index a armer ; -1 = la suivante de la cue ; -2 = rien
static volatile int8_t  g_boucleDemandee = -1;   // -1 rien ; 0 non ; 1 oui
static volatile int8_t  g_auDemarrageDemande = -1;
/* Les demandes de COMPOSITION des scripts (§186) : un numero (sys.compo), ou
 * un sens dans le repertoire (sys.nextcompo, sys.prevcompo). */
static volatile int16_t g_compoDemandee = -1;    // -1 = rien
static volatile int8_t  g_compoSens = 0;         // +1 / -1 ; 0 = rien
static char g_sysInconnuNom[16];                 // le premier, pour le dire
static const unsigned long RELANCE_SCRIPT_TOUS_MS = 10000;

extern "C" void nidmi_demanderCablePrioritaire(bool actif){
    g_basculeDemande = actif ? 1 : 0;
}

/* Relancer le cable (MESURES §154) : quand macOS releve lui-meme l'interface
 * reseau du cable, il repasse en alt 0 une milliseconde apres l'avoir activee
 * et ne revient plus (§153) ; seule une nouvelle enumeration rend le lien. Le
 * gestionnaire HTTP leve le drapeau, la boucle execute : jamais le pilote USB
 * depuis async_tcp. La bascule voit ensuite le cable repartir puis revivre,
 * comme a un branchement. */
static volatile bool g_relanceDemande = false;
extern "C" void nidmi_demanderRelanceCable(){
    g_relanceDemande = true;
}
String nidmi_cablePrioritaireJson(){
    const BasculeCable b = g_bascule;
    const PolitiqueWifi pol = g_politique;
    const unsigned long now = millis();
    const char* etat = pol.force         ? "force"
                     : pol.autonomeTient ? "autonome"
                     : b.tientLeWifi     ? "cable"
                     : !b.prioritaire    ? "desactive"
                     : b.vivantDepuis    ? "confirmation" : "veille";
    String j = "{\"prioritaire\":";
    j += b.prioritaire ? "true" : "false";
    j += ",\"autonome\":";
    j += pol.autonome ? "true" : "false";
    j += ",\"wifi_force\":";
    j += pol.force ? "true" : "false";
    j += ",\"etat\":\"" + String(etat) + "\"";
    j += ",\"depuis_ms\":" + String(now - b.depuis);
    j += ",\"dernier_rx_ms\":" + (b.dernierRx ? String(now - b.dernierRx) : String("null"));
    j += ",\"coupures\":" + String(b.coupures) + ",\"retours\":" + String(b.retours);
    j += ",\"sondes\":" + String(b.sondes);
    j += ",\"derniere_cause\":\"" + String(b.derniereCause) + "\"";
    j += ",\"radio_en_attente\":";
    j += b.radioEnAttente ? "true" : "false";
    // Ce qu'elles coutent a ecrire : /api/diag/reservoirs, ecritures_differees.
    const bool enAttente = Differe::nvsEnAttente(NVS_OPTIONS_RESEAU, NVS_CLE_PRIORITAIRE)
                        || Differe::nvsEnAttente(NVS_OPTIONS_RESEAU, NVS_CLE_AUTONOME);
    j += ",\"nvs\":{\"en_attente\":";
    j += enAttente ? "true}" : "false}";
    j += ",\"confirmation_ms\":" + String(CABLE_CONFIRMATION_MS);
    j += ",\"silence_ms\":" + String(CABLE_SILENCE_MS) + "}";
    return j;
}

String nidmi_essaiWifiJson(){
    const EssaiWifi e = g_essai;
    String j = "{\"etat\":\"";
    j += e.enCours ? "wifi_coupe" : (e.fait ? (e.mesureApres ? "fait" : "retour") : "jamais");
    j += "\",\"duree_ms\":" + String(e.dureeMs);
    j += ",\"avant\":{\"bloc\":"      + String(e.blocAvant)   + ",\"tas\":" + String(e.tasAvant)   + "}";
    j += ",\"wifi_coupe\":{\"bloc\":" + String(e.blocPendant) + ",\"tas\":" + String(e.tasPendant) + "}";
    j += ",\"apres\":{\"bloc\":"      + String(e.blocApres)   + ",\"tas\":" + String(e.tasApres)   + "}}";
    return j;
}

/* Rallumer la radio et relancer la STA tout de suite. Si le pilote n'a pas
 * pu demarrer (memoire), on reessaie : la carte n'a PAS le droit de rester
 * sans WiFi parce qu'un cable est mort. */
/* DUREES ECOULEES, jamais des dates futures : millis() repasse par zero au
 * bout de 49,7 jours, et une installation tourne aussi longtemps. */
static unsigned long g_rallumageA = 0;      // MESURE : la fenetre qui suit un rallumage
static void basculeRallumerRadio(unsigned long now){
    serverCore.demarrerRadioWifi();
    g_rallumageA = now ? now : 1;
    if (serverCore.radioWifiAllumee()) {
        g_bascule.radioEnAttente = false;
        g_lastStaConnectAttempt = 0;
        g_staReconnectInterval = STA_RECONNECT_BASE_MS;
    } else {
        g_bascule.radioEnAttente = true;
        g_bascule.radioEchecA = now;
    }
}

// La regle « cable prioritaire » elle-meme — appelee par wifiBoucle() quand ni
// le forcage ni l'autonomie ne decident (voir « LE WIFI : TROIS REGLES »).
/* ── LE LIEN MORT (MESURES §163) ─────────────────────────────────────────
 * Le 26/09, le reseau du cable est mort dans les deux sens pendant que la
 * carte jouait et que son MIDI USB passait : plus une trame, le Mac croyant
 * le lien actif. Sans WiFi joignable, la carte n'etait plus a portee que du
 * debranchement — qui efface tout, journal d'avant compris.
 *
 * Ce surveillant tourne QUEL QUE SOIT le WiFi (la bascule ne tourne pas en
 * instrument autonome, ni radio forcee) : il tient la preuve de vie — les
 * trames recues, les emissions expirees — et sonde l'hote qui se tait (un
 * Mac vivant repond toujours a l'ARP, §148). Deux sondes sans reponse, alors
 * que l'hote utilise le reseau du cable : le lien est mort. Il le dit une fois
 * par episode — deux lignes dans la console, donc dans le journal d'avant — et
 * garde l'etat complet du lien pour /api/reseau/liens. */
static const unsigned long LIEN_MORT_MS = 20000;   // sondes a 10 et 15 s, sans reponse
struct LienCable {
    unsigned long mortA = 0;          // 0 : vivant ; sinon, la mort constatee
    uint32_t morts = 0;
    char* photo = nullptr;            // /api/reseau/liens au moment de la mort, en PSRAM
};
static LienCable g_lien;

static void surveillerLienCable(unsigned long now){
    BasculeCable& b = g_bascule;
    // La preuve de vie : des trames recues, des emissions qui n'expirent pas.
    uint32_t rx = 0, txExp = 0;
    nidmi_usbnet::compteurs(rx, txExp);
    if (rx != b.rx)       { b.tramesFenetre += rx - b.rx; b.rx = rx; b.dernierRx = now; }
    if (txExp != b.txExp) { b.txExp = txExp; b.derniereExpiree = now; }

    const bool branche = nidmi_usbnet::linkUp() && !nidmi_usbnet::suspendu();
    const bool utilise = branche && nidmi_usbnet::reseauActif();
    if (utilise && b.dernierRx != 0 && now - b.dernierRx >= CABLE_SONDE_APRES_MS &&
        now - b.derniereSonde >= CABLE_SONDE_TOUS_MS) {
        b.derniereSonde = now;
        if (nidmi_usbnet::sonder()) b.sondes++;
    }

    const bool mort = utilise && nidmi_usbnet::hoteConnu() && b.dernierRx != 0 &&
                      now - b.dernierRx >= LIEN_MORT_MS;
    if (!mort) { g_lien.mortA = 0; return; }
    if (g_lien.mortA) return;                      // deja dit pour cet episode
    g_lien.mortA = now ? now : 1;
    g_lien.morts++;
    NIDMI_WEB_LOG("[usbnet] lien mort : %s", nidmi_usbnet::resumeLien().c_str());
    NIDMI_WEB_LOG("[usbnet] pilote : %s", nidmi_usbnet::resumePilote().c_str());
    const String etat = nidmi_usbnet::etatJson();
    char* photo = (char*)heap_caps_malloc(etat.length() + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (photo) {
        memcpy(photo, etat.c_str(), etat.length() + 1);
        char* ancienne = g_lien.photo;
        g_lien.photo = photo;
        if (ancienne) heap_caps_free(ancienne);
    }
#ifdef NIDMI_ESSAI_RELANCE_AUTO
    // ESSAI SEULEMENT : relancer pour retrouver la carte, et lire la photo.
    nidmi_usbnet::relancer();
#endif
}

/* ── LA RELANCE DU CABLE AU DEMARRAGE (MESURES §183) ─────────────────────
 * Demandee par l'usager le 29/09, apres un allumage ou le cable n'est jamais
 * revenu. macOS « remonte » parfois l'interface du cable avant de connaitre le
 * lien, et la desactive pour de bon (§153, §162) : bus USB monte, reseau
 * jamais active, rien recu. Il fallait passer par le WiFi et « Relancer le
 * cable ». La carte le fait maintenant elle-meme, et SEULEMENT :
 *   - dans la premiere minute et demie de sa vie — apres, c'est un geste ;
 *   - 10 s apres que le bus est monte sans que l'hote active le reseau (il le
 *     fait d'ordinaire en une a deux secondes) ;
 *   - deux fois au plus, a 15 s d'ecart ;
 *   - si AUCUN geste TENU n'est passe par l'USB depuis le demarrage — une
 *     note, un pitch bend, une pedale : la relance coupe le MIDI USB une a
 *     deux secondes, et un note-off perdu est une note bloquee. Des qu'il en
 *     est passe, elle y renonce, et le dit. Les CC continus n'y comptent pas :
 *     le suivant corrige le perdu (UsbMidiManager::tenuDepuisDemarrage) ;
 *   - si aucune cue ne joue, n'est en pause ou ne va partir (§246) : elle attend.
 * Un hote sans reseau USB (Windows sans pilote, un synthe) verrait donc
 * l'instrument disparaitre et revenir deux fois dans sa premiere minute, sans
 * MIDI perdu : c'est le prix, dit. */
static bool showRunning();
static void relanceAuDemarrage(unsigned long now){
    static uint8_t essais = 0;
    static bool fini = false;
    static bool showSaid = false;
    static unsigned long monteDepuis = 0, derniere = 0;
    if (fini) return;
    if (now > 90000 || essais >= 2) { fini = true; return; }
    const bool monte = nidmi_usbnet::linkUp() && !nidmi_usbnet::suspendu();
    if (!monte) { monteDepuis = 0; return; }
    if (!monteDepuis) monteDepuis = now ? now : 1;
    uint32_t rx = 0, txExp = 0;
    nidmi_usbnet::compteurs(rx, txExp);
    /* Alive = active AND the host has sent something. Active alone is not enough: macOS
     * sometimes activates the interface and deactivates it 6 ms later, for good (§243) — the
     * loop saw those 6 ms and gave up. Active but silent: wait, the count starts again. */
    const bool actif = nidmi_usbnet::reseauActif();
    if (actif && rx > 0) { fini = true; return; }   // le cable vit
    if (actif) { monteDepuis = now ? now : 1; return; }
    if (now - monteDepuis < 10000) return;
    if (derniere && now - derniere < 15000) return;
    if (UsbMidiManager::tenuDepuisDemarrage()) {
        fini = true;
        NIDMI_WEB_LOG("[usbnet] le cable n'est pas actif, mais des notes sont passees par l'USB : "
                      "pas de relance automatique (Carte > Reseau > Relancer le cable)");
        return;
    }
    /* A cue playing, paused or about to play (the boot play, a resume after a crash): the relaunch
     * would cut the USB MIDI 1 to 2 s in the middle of the show — a note in or out lost then. It
     * waits for the transport to stop, within the same 90 s; past them, « Relancer le cable » by
     * the WiFi that the switch keeps on while the cable is silent (audit of 30/10, §246). */
    if (showRunning()) {
        if (!showSaid) {
            showSaid = true;
            NIDMI_WEB_LOG("[usbnet] le cable n'est pas actif, mais une cue joue : pas de relance tant qu'elle joue "
                          "(Carte > Reseau > Relancer le cable)");
        }
        return;
    }
    if (!nidmi_usbnet::relancer()) return;           // une relance deja en cours
    essais++;
    derniere = now;
    monteDepuis = 0;
    NIDMI_WEB_LOG("[usbnet] l'ordinateur n'a pas active le reseau du cable : relance au demarrage (%u/2)",
                  (unsigned)essais);
}

/* Pour /api/reseau/liens : la derniere mort du lien, et l'etat photographie. */
String nidmi_lienMortJson(){
    if (!g_lien.morts) return String("null");
    String j = "{\"morts\":" + String(g_lien.morts);
    j += ",\"en_cours\":";
    j += g_lien.mortA ? "true" : "false";
    j += ",\"photo\":";
    j += g_lien.photo ? g_lien.photo : "null";
    j += "}";
    return j;
}

static void basculeCable(unsigned long now){
    BasculeCable& b = g_bascule;

    // Les compteurs et la sonde : surveillerLienCable(), juste avant.
    const bool enVeille   = nidmi_usbnet::suspendu();
    const bool branche    = nidmi_usbnet::linkUp() && !enVeille;
    const bool silencieux = b.dernierRx == 0 || now - b.dernierRx >= CABLE_SILENCE_MS;
    const bool enEchec    = b.derniereExpiree != 0 && now - b.derniereExpiree < 5000;

    if (b.tientLeWifi) {
        const char* cause = !b.prioritaire ? "reglage"
                          : enVeille       ? "veille ou debranche"
                          : !branche       ? "demonte"
                          : enEchec        ? "emission"
                          : silencieux     ? "silence" : nullptr;
        if (!cause) return;
        b.tientLeWifi = false;
        b.depuis = now;
        b.retours++;
        b.derniereCause = cause;
        b.retourA = now;
        b.vivantDepuis = 0;
        basculeRallumerRadio(now);
        NIDMI_WEB_LOG("[NiDMI] cable prioritaire : WiFi rallume (%s)", cause);
        return;
    }

    const bool vivant = branche && !silencieux && !enEchec && nidmi_usbnet::hoteConnu();
    const bool essai  = g_essai.enCours || g_essaiDemande;
    const bool auRepos = b.retours > 0 && now - b.retourA < CABLE_RECOUPE_MS;
    if (!b.prioritaire || !vivant || essai || !serverCore.radioWifiAllumee() || auRepos) {
        b.vivantDepuis = 0;
        return;
    }
    if (b.vivantDepuis == 0) {
        b.vivantDepuis = now;
        b.tramesFenetre = 0;
        return;
    }
    const unsigned long confirmation = g_holdSta ? CABLE_CONFIRMATION_BOOT_MS : CABLE_CONFIRMATION_MS;
    if (now - b.vivantDepuis < confirmation || b.tramesFenetre < CABLE_TRAMES_MIN) return;
    if (!serverCore.coupureSure()) return;     // le mDNS d'abord (§161)
    serverCore.couperRadioWifi();
    b.tientLeWifi = true;
    b.depuis = now;
    b.coupures++;
    b.vivantDepuis = 0;
}

/* ── LE WIFI : TROIS REGLES, UN SEUL CHEF ────────────────────────────────
 * Qui decide si la radio est allumee, dans cet ordre (MESURES §155) :
 *   1. FORCE — un bouton (s("sys.wifi") recoit une valeur > 0) ou l'app
 *      (POST /api/reseau/wifi etat=on) : la radio est allumee, quelle que soit
 *      la regle, jusqu'a une valeur 0 (etat=off) ou au redemarrage. C'est la
 *      porte de secours d'un instrument autonome. Pas memorise, a dessein.
 *   2. AUTONOME — l'option « Instrument autonome » (NVS "standalone") : la
 *      radio est coupee, cable branche ou non. On ne branche l'instrument a
 *      l'ordinateur que pour le configurer, par le cable (10.x.y.1, §376). Refusee
 *      sur un firmware sans lien reseau USB : on s'enfermerait dehors.
 *   3. CABLE PRIORITAIRE — la bascule ci-dessus.
 * Le demarrage allume TOUJOURS la radio (§142) : la regle coupe en marche. Mais il ne
 * rejoint la box que si le cable ne prend pas le relais (g_holdSta, §244).
 * Les deux options valent tout de suite, et se MEMORISENT par les ecritures
 * differees, comme les autres (MESURES §184) : 3 s apres leur dernier
 * changement — un bouton qui bascule vite n'use pas la flash —, au premier
 * silence du son et du MIDI — l'ecriture qui efface une page NVS arrete les
 * deux coeurs 43 a 45 ms, plus que la marge du DMA (§155) —, et tout de suite
 * avant un redemarrage demande. Elles avaient leur propre chemin, sans ce
 * dernier point : changees puis la carte redemarree dans la foulee, elles
 * revenaient a l'ancienne valeur. Une coupure de courant avant le silence la
 * perd toujours : c'est le prix, et il est dit.
 * Un tour toutes les 250 ms. */

extern "C" void nidmi_demanderAutonome(bool actif){
    g_demandeAutonome = actif ? 1 : 0;
}
extern "C" void nidmi_demanderWifiForce(bool actif){
    g_demandeForce = actif ? 1 : 0;
}
extern "C" bool nidmi_regleTientLeWifiCoupe(){
    return g_bascule.tientLeWifi || g_politique.autonomeTient;
}

/* ── LES FONCTIONS DE LA CARTE, POUR LES SCRIPTS ─────────────────────────
 * Un s("sys.<nom>") dans un script .nms — bouton, capteur, bloc map — n'ecrit
 * pas le bus : il demande a la carte (MappingEngine.cpp). Appele depuis la
 * tache qui execute le script, MIDI ou capteurs : on ne fait que POSER la
 * demande, et nidmi_loop l'execute — jamais la radio, l'USB ou la NVS depuis
 * une tache temps reel. La valeur est celle qui entre dans le s() : > 0 = oui,
 * 0 = non.
 *   sys.wifi        force la radio allumee ; 0 rend la main a la regle
 *   sys.standalone  l'option « Instrument autonome »
 *   sys.cablefirst  l'option « Cable prioritaire »
 *   sys.reconnect   relancer le cable (au plus toutes les 10 s)
 * Et r() relit l'etat : ces noms-la, plus sys.cable (1 si l'ordinateur utilise
 * le reseau du cable) — publies dans le bus par nidmi_loop.
 *
 * LE TRANSPORT (MESURES §181-182) — pour brancher des boutons sur la lecture :
 *   sys.play        lecture (reprend apres une pause ; deja en lecture : rien)
 *   sys.stop        arret
 *   sys.pause       pause en lecture, lecture sinon — UN bouton
 *   sys.playstop    arret en lecture, lecture sinon — UN bouton, la note Play/Stop
 *                   des Reglages (§215)
 *   sys.nextcue     cue suivante (GO ; la premiere si la liste boucle)
 *   sys.prevcue     cue precedente
 *   sys.firstcue    la premiere cue
 *   sys.cue         = N : la cue N (1 = la premiere)
 *   sys.armcue      = N : la cue que GO jouera, preparee d'avance (§431) ; 0 : la suivante de la cue.
 *                   Une VALEUR, pas un geste : 0 compte
 *   sys.cueloop     l'option « la liste boucle »
 *   sys.autoplay    l'option « lecture au demarrage »
 * CHAQUE VALEUR > 0 EST UN GESTE, 0 ne fait rien (§182). Le §181 attendait un
 * FRONT MONTANT — un retour a 0 entre deux gestes — et le script naturel d'un
 * bouton, « in() : sel(1) : s("sys.nextcue") », n'envoie jamais le 0 : sel(1)
 * ne laisse passer que l'appui. Le premier appui passait, plus aucun ensuite.
 * Un bouton brut (1 a l'appui, 0 au relachement) fait donc un geste par appui ;
 * une source CONTINUE (potentiometre) en ferait un par valeur : la faire passer
 * par change() ou sel(). Des demandes entre deux tours de boucle n'en font
 * qu'une (un bit). r() relit sys.play, sys.pause, sys.cue (1 = la premiere),
 * sys.nextcue (0 = pas de suivante), sys.cueloop, sys.autoplay — publies par le
 * sequenceur a chaque changement (publierEtatsTransport).
 *
 * LE REPERTOIRE (MESURES §186, CONVERGENCE §9.7) — changer de composition par
 * un bouton :
 *   sys.compo       = N : ouvre la composition n°N
 *   sys.nextcompo   la suivante du repertoire (trous sautes ; apres la
 *                   derniere, la premiere)
 *   sys.prevcompo   la precedente
 * Memes regles de geste. Ouvrir, c'est comme redemarrer dessus : la cue 1, et
 * la lecture si « lecture au demarrage » est coche. r("sys.compo") relit le
 * numero ouvert (0 : aucune).
 *
 * THE TEST LANE (§412-413) — a speaker check by a button or a learnt OSC address:
 *   sys.test        = N : the test signal N (1 sine, 2 white noise, 3 pink noise), its other settings by default
 *   sys.talk        = N : talk says N (1 its number, 2 IP address, 3 MAC, 4 chip, 5 composition)
 *   sys.teststop    stops it
 * Refused when the card is locked (live), as from the app. */
static void demanderTransport(bool oui, uint32_t geste){
    if (oui) __atomic_fetch_or(&g_transportDemande, geste, __ATOMIC_SEQ_CST);
}

extern "C" void nidmi_sys_recevoir(const char* nom, float valeur){
    const bool oui = valeur > 0.0f;
    if (!strcmp(nom, "sys.wifi"))              g_demandeForce = oui ? 1 : 0;
    else if (!strcmp(nom, "sys.standalone"))   g_demandeAutonome = oui ? 1 : 0;
    else if (!strcmp(nom, "sys.cablefirst"))   g_basculeDemande = oui ? 1 : 0;
    else if (!strcmp(nom, "sys.reconnect")) {
        // Une relance par geste (> 0) ; la boucle les espace de 10 s au moins.
        if (oui) g_relanceDemandeScript = true;
    }
    else if (!strcmp(nom, "sys.play"))         demanderTransport(oui, T_PLAY);
    else if (!strcmp(nom, "sys.stop"))         demanderTransport(oui, T_STOP);
    else if (!strcmp(nom, "sys.pause"))        demanderTransport(oui, T_PAUSE);
    else if (!strcmp(nom, "sys.playstop"))     demanderTransport(oui, T_PLAYSTOP);
    else if (!strcmp(nom, "sys.nextcue"))      demanderTransport(oui, T_NEXT);
    else if (!strcmp(nom, "sys.prevcue"))      demanderTransport(oui, T_PREV);
    else if (!strcmp(nom, "sys.firstcue"))     demanderTransport(oui, T_FIRST);
    else if (!strcmp(nom, "sys.cue")) {
        const int16_t n = (int16_t)lroundf(valeur);
        if (n >= 1) g_cueDemandee = n - 1;     // chaque appel : un geste (§182)
    }
    else if (!strcmp(nom, "sys.armcue")) {
        const int16_t n = (int16_t)lroundf(valeur);
        g_armDemandee = n >= 1 ? n - 1 : -1;   // une valeur : 0 rend la suivante de la cue (§431)
    }
    else if (!strcmp(nom, "sys.compo")) {
        const int16_t n = (int16_t)lroundf(valeur);
        if (n >= 1) g_compoDemandee = n;       // chaque appel : un geste (§182)
    }
    else if (!strcmp(nom, "sys.nextcompo"))    { if (oui) g_compoSens = 1; }
    else if (!strcmp(nom, "sys.prevcompo"))    { if (oui) g_compoSens = -1; }
    else if (!strcmp(nom, "sys.test"))         { const long n = lroundf(valeur); if (n >= 1 && n <= 255) g_testDemande = (uint16_t)(1 << 8 | n); }
    else if (!strcmp(nom, "sys.talk"))         { const long n = lroundf(valeur); if (n >= 1 && n <= 255) g_testDemande = (uint16_t)(2 << 8 | n); }
    else if (!strcmp(nom, "sys.teststop"))     { if (oui) g_testDemande = (uint16_t)(3 << 8); }
    else if (!strcmp(nom, "sys.cueloop"))      g_boucleDemandee = oui ? 1 : 0;
    else if (!strcmp(nom, "sys.autoplay"))     g_auDemarrageDemande = oui ? 1 : 0;
    /* THE CV OUTPUTS (CvIo.h): a voltage, NOT a gesture — every value counts, 0 V included.
     * Posted; the CV task writes the DAC. */
    else if (!strcmp(nom, "sys.cvout1"))       CvIo::setOutput(0, valeur);
    else if (!strcmp(nom, "sys.cvout2"))       CvIo::setOutput(1, valeur);
    /* The effects are no longer here (§228): sys.* is for the card, not for a process block.
     * A script makes a CC (ctl.out), learnt on the effect's parameter, as an instrument's. */
    else if (!g_sysInconnu) {
        strlcpy(g_sysInconnuNom, nom, sizeof g_sysInconnuNom);
        __sync_synchronize();                  // le nom avant le drapeau
        g_sysInconnu = true;
    }
}

/* ── LES IMPRESSIONS DES SCRIPTS, DEPOSEES PUIS DRAINEES (MESURES §173) ───
 * Voir le rappel pose par surImpression (nidmi_setup). La file est en PSRAM
 * (seules des taches y touchent) ; pleine, un enregistrement est JETE sans
 * attendre — ce sont des traces et des courbes, pas du MIDI : « perdre des
 * points de courbe est correct ; bloquer la tache MIDI ne l'est pas ». */
namespace {
struct ImpressionDeposee {
    float   valeur;
    uint8_t montre, pipe, seg;
    char    origine[12];
    char    etiquette[32];
    int16_t assoc[2];     // what print() shows beside the value (§225)
    uint8_t nAssoc;
};
constexpr UBaseType_t kImpressionsMax = 64;
StaticQueue_t g_impressionsTcb;
QueueHandle_t g_impressions = nullptr;
volatile uint32_t g_impressionsJetees = 0;
}  // namespace

static void impressionsInit() {
    if (g_impressions) return;
    const size_t taille = kImpressionsMax * sizeof(ImpressionDeposee);
    uint8_t* stock = (uint8_t*)heap_caps_malloc(taille, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (stock) g_impressions = xQueueCreateStatic(kImpressionsMax, sizeof(ImpressionDeposee),
                                                  stock, &g_impressionsTcb);
}

static void impressionDeposer(const char* origine, const char* etiquette, float valeur,
                              uint8_t montre, uint8_t pipe, uint8_t seg,
                              const int16_t* assoc, uint8_t nAssoc) {
    if (!g_impressions) return;
    ImpressionDeposee d;
    d.valeur = valeur; d.montre = montre; d.pipe = pipe; d.seg = seg;
    d.nAssoc = 0;
    for (uint8_t i = 0; assoc && i < nAssoc && i < 2; i++) d.assoc[d.nAssoc++] = assoc[i];
    strlcpy(d.origine, (origine && origine[0]) ? origine : "?", sizeof d.origine);
    strlcpy(d.etiquette, etiquette ? etiquette : "", sizeof d.etiquette);
    if (xQueueSend(g_impressions, &d, 0) != pdTRUE) g_impressionsJetees = g_impressionsJetees + 1;
}

/* loopTask : formate, journalise, pousse. Au plus 16 par tour. */
static void impressionsDrainer() {
    if (!g_impressions) return;
    ImpressionDeposee d;
    char trame[112];
    for (uint8_t k = 0; k < 16 && xQueueReceive(g_impressions, &d, 0) == pdTRUE; k++) {
        /* L'ORIGINE D'ABORD : « pin:5 », « map:2 » ou « essai », puis
         * l'etiquette, puis la valeur — sans elle l'app attribuait tout au bloc
         * map, les print() des broches compris. */
        if (d.montre == MappingEngine::MontreNombre) {
            /* La POSITION voyage : « pipeline:segment », pour annoter la bonne
             * boite de l'editeur (le `${pi}:${si}` du moteur de reference). */
            snprintf(trame, sizeof(trame), "NMS_NUM:%s\x1f%s\x1f%.4f\x1f%u:%u",
                     d.origine, d.etiquette, d.valeur, (unsigned)d.pipe, (unsigned)d.seg);
        } else if (d.montre == MappingEngine::MontreCourbe) {
            /* PAS dans le journal texte : une valeur continue qui defile en
             * chiffres noie le journal — c'est tout l'objet de graph(). */
            snprintf(trame, sizeof(trame), "NMS_GRAPH:%s\x1f%s\x1f%.4f",
                     d.origine, d.etiquette, d.valeur);
        } else {
            /* Le journal de bord, TOUJOURS : c'est l'historique qu'un client
             * rejouera en s'abonnant plus tard. */
            /* AND WHAT GOES WITH IT (§225): a 4th field, the values the browser greys after the
             * value — « 100 10 », space separated; empty when there are none. */
            char assoc[16] = "";
            if (d.nAssoc == 1) snprintf(assoc, sizeof assoc, "%d", (int)d.assoc[0]);
            else if (d.nAssoc == 2) snprintf(assoc, sizeof assoc, "%d %d", (int)d.assoc[0], (int)d.assoc[1]);
            if (d.nAssoc) NIDMI_WEB_LOG("[%s] %s : %.4f  %s", d.origine, d.etiquette, d.valeur, assoc);
            else          NIDMI_WEB_LOG("[%s] %s : %.4f", d.origine, d.etiquette, d.valeur);
            snprintf(trame, sizeof(trame), "NMS_PRINT:%s\x1f%s\x1f%.4f\x1f%s",
                     d.origine, d.etiquette, d.valeur, assoc);
        }
        if (nidmi_ws_quelqu_un_ecoute() && !Live::verrouille()) nidmi_ws_pousser(trame);   // locked: §363
    }
}

/* LE TRANSPORT, lu par r("sys.<nom>") (MESURES §181) : appele par le sequenceur
 * a chaque changement (Cues::surChangement), jamais par sondage. Six noms du
 * bus (il en tient 32) : l'arret se deduit (ni lecture, ni pause). */
/* WHERE THE SHOW WAS (MESURES §244). After a crash the board played its first cue again, or
 * nothing: in a performance, the show restarted from its beginning. The transport's state —
 * the open composition, the cue, playing or not — is kept in RTC memory at every change (a
 * software restart and a crash keep it, a power cut does not), read back first thing at boot,
 * and a boot that follows a crash or a brownout puts the head back on that cue, and plays it
 * if it was playing. Not after two crashes in a row (the cue may be what crashes), nor when
 * the boot guard cut the sound, nor on another composition. The cue starts from its beginning. */
struct ShowPoint { uint32_t magic; uint8_t compo; uint8_t playing; int16_t index; };
RTC_NOINIT_ATTR static ShowPoint s_showPoint;
static ShowPoint g_lastShow = {};                  // what the previous life left, read at boot
static const uint32_t SHOW_POINT_MAGIC = 0x53484F57UL;   // "SHOW"

/* CRASHES IN A ROW, for the resume alone (§246). The boot guard's counter (AudioEngine) also
 * counts the lives in which no page of the app was served — a board nobody opens, the usual case
 * on stage — and it is already counted for this boot when the resume reads it: the first crash
 * of a board never opened read 2, and the show restarted from its first cue. Here: the crashes
 * that led to this boot, one after the other, forgotten once a life has lasted CRASH_RUN_FORGET_MS. */
struct CrashRun { uint32_t magic; uint8_t n; };
RTC_NOINIT_ATTR static CrashRun s_crashRun;
static const uint32_t CRASH_RUN_MAGIC = 0x43525348UL;   // "CRSH"
static const uint32_t CRASH_RUN_FORGET_MS = 60000;

static uint8_t crashesInARow(){ return s_crashRun.magic == CRASH_RUN_MAGIC ? s_crashRun.n : 0; }

static void forgetCrashRun(unsigned long now){
    if (now > CRASH_RUN_FORGET_MS && s_crashRun.n) s_crashRun.n = 0;
}

static void captureShowPoint(){
    g_lastShow = s_showPoint;
    if (g_lastShow.magic != SHOW_POINT_MAGIC) g_lastShow = {};
    if (s_crashRun.magic != CRASH_RUN_MAGIC) s_crashRun = { CRASH_RUN_MAGIC, 0 };
    if (AudioEngine::bootFollowsCrash()) { if (s_crashRun.n < 255) s_crashRun.n++; }
    else s_crashRun.n = 0;
}

static void askBootPlay();

static bool resumeShow(){
    if (g_lastShow.magic != SHOW_POINT_MAGIC || !AudioEngine::bootFollowsCrash()) return false;
    if (crashesInARow() >= 2) {
        NIDMI_WEB_LOG("[cues] reprise apres plantage laissee : %u plantages de suite",
                      (unsigned)crashesInARow());
        return false;
    }
    if (g_lastShow.compo != Repertoire::numeroOuvert() || !Cues::placeHead(g_lastShow.index)) return false;
    if (g_lastShow.playing) {
        askBootPlay();
        NIDMI_WEB_LOG("[cues] reprise apres plantage : cue %d, relancee", g_lastShow.index + 1);
    } else {
        NIDMI_WEB_LOG("[cues] reprise apres plantage : la tete revient sur la cue %d (elle ne jouait pas)",
                      g_lastShow.index + 1);
    }
    return true;
}

static void publierEtatsTransport(const Cues::Etat& e){
    s_showPoint = { SHOW_POINT_MAGIC, Repertoire::numeroOuvert(), (uint8_t)(e.lecture && !e.pause ? 1 : 0),
                    (int16_t)e.index };
    FluxRegistry::update("sys.play",     e.lecture ? 1 : 0);
    FluxRegistry::update("sys.pause",    e.pause ? 1 : 0);
    FluxRegistry::update("sys.cue",      (float)(e.index + 1));
    FluxRegistry::update("sys.nextcue",  (float)(e.suivante + 1));   // la cue ARMEE (§431) ; 0 : pas de suivante
    FluxRegistry::update("sys.cueloop",  e.boucle ? 1 : 0);
    FluxRegistry::update("sys.autoplay", e.auDemarrage ? 1 : 0);
    /* The measured cue (§329), said on each beat: 0 when the cue that plays has no measure. Three
     * names only — the registry holds 32, the scripts' own settings included. */
    FluxRegistry::update("sys.bpm",      e.bpm);
    FluxRegistry::update("sys.bar",      (float)e.bar);
    FluxRegistry::update("sys.beat",     (float)e.beat);
}

/* THE CUE THE BOARD PLAYS BY ITSELF — at boot, or when a composition opens — WAITS FOR THE SD'S
 * SOUNDS (MESURES §236). They load in the sd-card task AFTER the sounds of storage, a few seconds
 * after the cue was played: its looping sounds of the SD (oncue) found nothing to start, and nothing
 * started them before the next cue — a board switched on alone played its first cue without them.
 * The loop starts it once SdCard::soundsSettled() — at most BOOT_PLAY_WAIT_MS later, the card's task
 * stuck or not. A transport gesture meanwhile (a pedal, the app) has decided: nothing more is done. */
constexpr uint32_t BOOT_PLAY_WAIT_MS = 30000;
/* And the fixed IP's verdict (§483): the box can be joined only after 30 s (HOLD_MAX_MS, a cable that
 * does not live), then 10 s of check. */
constexpr uint32_t BOOT_PLAY_IP_WAIT_MS = 50000;
static bool     bootPlayPending = false;
static uint32_t bootPlayAskedAt = 0;
static int      bootPlayIndex   = 0;

static bool showRunning(){ return bootPlayPending || Cues::enLecture() || Cues::enPause(); }

static void askBootPlay(){
    bootPlayPending = true;
    bootPlayAskedAt = millis();
    bootPlayIndex = Cues::indexCourant();
}

static void serveBootPlay(){
    if (!bootPlayPending) return;
    const uint32_t waited = millis() - bootPlayAskedAt;
    // The SD's sounds (§236), and the fixed IP's verdict (§483): a cue playing holds its fallback.
    const bool sounds = SdCard::soundsSettled(), ip = FixedIp::settled();
    if ((!sounds && waited < BOOT_PLAY_WAIT_MS) || (!ip && waited < BOOT_PLAY_IP_WAIT_MS)) return;
    const bool settled = sounds;
    bootPlayPending = false;
    if (Cues::enLecture() || Cues::enPause() || Cues::indexCourant() != bootPlayIndex) {
        NIDMI_WEB_LOG("[cues] lecture au demarrage laissee : le transport a ete touche pendant l'attente des sons");
        return;
    }
    Cues::demarrer();
    if (settled) NIDMI_WEB_LOG("[cues] lecture au demarrage : cue %d, apres %lu ms d'attente des sons de la SD",
                               bootPlayIndex + 1, (unsigned long)waited);
    else NIDMI_WEB_LOG("[cues] lecture au demarrage : cue %d, SANS les sons de la SD — encore en chargement apres %lu s",
                       bootPlayIndex + 1, (unsigned long)(BOOT_PLAY_WAIT_MS / 1000));
    if (!ip)
        NIDMI_WEB_LOG("[wifi] IP fixe %s : pas de verdict apres %lu s, la cue part quand meme",
                      FixedIp::stored().c_str(), (unsigned long)(BOOT_PLAY_IP_WAIT_MS / 1000));
}

/* CHANGER DE COMPOSITION, C'EST COMME REDEMARRER DESSUS (CONVERGENCE §9.7,
 * MESURES §186) : ce qui joue s'arrete, la source, la chaine et la liste de la
 * nouvelle se relisent, la tete va sur la cue 1, et la lecture part si
 * « lecture au demarrage » est coche. Les sons qu'elle emploie se chargent, ceux que plus
 * personne n'emploie rendent leur memoire. Appele par Repertoire::ouvrir. */
static void rechargerComposition(){
    Cues::arreter();
    AudioEngine::arreterEchantillon();
    Compo::recharger();
    g_midiRouter.rechargerChaine();
    CcMap::recharger();             // ses CC appris (§187)
    OscMap::reload();               // its OSC addresses learnt (§413)
    Cues::recharger();
    Modules::External::follow();    // the externals its cues name, loaded (§404)
    /* Le moteur qu'elle emploie, deduit de ses cues, se prepare comme au
       demarrage — ses sons en memoire avant sa premiere cue (§187). */
    String son;
    const int moteur = Cues::moteurEmploye(son);
    AudioEngine::preparer(moteur, son.c_str());
    if (Cues::lectureAuDemarrage()) askBootPlay();     // the loop plays it once the SD's sounds are in (§236)
}

/* Ouvrir une composition : sa relecture, puis ses scripts lus d'avance, par la tache de
 * storage sur le coeur 0 — une rafale de lectures de flash partie du coeur 1 affamait
 * l'audio (§242). */
static void reloadAndPreload() {
    rechargerComposition();
    ScriptStore::preload();
}
static void rechargerSurCoeur0() { StorageIndex::run(reloadAndPreload, true); }

/* Les demandes de composition des scripts, AVANT le transport : « ouvre la 2 »
 * puis « joue » tient en un tour. */
static void executerRepertoire(){
    int16_t n = g_compoDemandee;
    if (n >= 0) g_compoDemandee = -1;
    const int8_t sens = g_compoSens;
    if (sens) { g_compoSens = 0; if (n < 0) n = Repertoire::voisine(sens); }
    if (n <= 0) return;
    String raison;
    if (!Repertoire::ouvrir((uint8_t)n, raison))
        NIDMI_WEB_LOG("[repertoire] s(\"sys.compo\") : %s", raison.c_str());
}

/* Les demandes de transport des scripts, executees ici — dans la boucle, qui
 * tient le sequenceur (§172) —, au tour qui suit la demande. L'ordre : l'arret,
 * puis ou aller, puis lire — « va a la cue 3 et joue » tient en un tour. */
static void executerTransport(){
    const uint32_t d = __atomic_exchange_n(&g_transportDemande, 0u, __ATOMIC_SEQ_CST);
    const int16_t cue = g_cueDemandee;
    if (cue >= 0) g_cueDemandee = -1;
    const int16_t arm = g_armDemandee;
    if (arm >= -1) { g_armDemandee = -2; Cues::armer(arm); }   // before GO: « arme 5 puis GO » tient en un tour
    const int8_t boucle = g_boucleDemandee;
    if (boucle >= 0) { g_boucleDemandee = -1; Cues::fixerBoucle(boucle == 1); }
    const int8_t auDem = g_auDemarrageDemande;
    if (auDem >= 0) { g_auDemarrageDemande = -1; Cues::fixerLectureAuDemarrage(auDem == 1); }
    if (!d && cue < 0) return;
    if (d & T_STOP)  Cues::arreter();
    if (d & T_FIRST) Cues::aller(0);
    if (cue >= 0)    Cues::aller(cue);
    if (d & T_PREV)  Cues::precedent();
    if (d & T_NEXT)  Cues::suivant();
    if (d & T_PAUSE) { if (Cues::enLecture()) Cues::pauser(); else Cues::demarrer(); }
    if (d & T_PLAYSTOP) { if (Cues::enLecture()) Cues::arreter(); else Cues::demarrer(); }
    /* Deja en lecture : rien. demarrer() relancerait la cue — un bouton PLAY
     * appuye pendant le jeu ne doit pas la reprendre du debut (§182). */
    if ((d & T_PLAY) && !Cues::enLecture()) Cues::demarrer();
}

// Les etats, lus par r("sys.<nom>"). Publies a chaque changement seulement.
static void publierEtatsSys(){
    static int8_t wifi = -1, cable = -1, autonome = -1, prio = -1;
    const int8_t w = serverCore.radioWifiAllumee() ? 1 : 0;
    const int8_t c = nidmi_usbnet::reseauActif() ? 1 : 0;
    const int8_t a = g_politique.autonome ? 1 : 0;
    const int8_t p = g_bascule.prioritaire ? 1 : 0;
    if (w != wifi)     { wifi = w;     FluxRegistry::update("sys.wifi", w); }
    if (c != cable)    { cable = c;    FluxRegistry::update("sys.cable", c); }
    if (a != autonome) { autonome = a; FluxRegistry::update("sys.standalone", a); }
    if (p != prio)     { prio = p;     FluxRegistry::update("sys.cablefirst", p); }
    static int16_t compo = -1;                // le repertoire (§186)
    const int16_t n = Repertoire::numeroOuvert();
    if (n != compo)    { compo = n;    FluxRegistry::update("sys.compo", n); }
}

/* THE CV JACKS (CvIo.h), read by r("sys.cv1")… — published at every turn of the loop (1 ms),
 * only what moved: the inputs past ~12 mV, the outputs' read-back when a script set them. */
/* A name the scripts' registry refused (MappingEngine.h, §349), said ONCE on the console. */
static void direRefusRegistre(){
    char nom[48];
    bool plein = false;
    if (!FluxRegistry::takeRefusal(nom, sizeof nom, plein)) return;
    if (plein)
        Serial.printf("[script] registre plein (%d noms) : « %s » refuse, s() ne l'ecrit pas et r() rend 0\n",
                      FluxRegistry::CAPACITY, nom);
    else
        Serial.printf("[script] nom trop long (plus de %d caracteres) : « %s » refuse, s() ne l'ecrit pas et r() rend 0\n",
                      FluxRegistry::NAME_LENGTH, nom);
}

/* THE SHARED CLOCK, for the scripts (nidmi CUECAST_SPEC.md, appendix C), each turn of the loop:
 * r("sys.clock") its state — 0 no master, 1 locking, 2 locked, 3 holdover —, said when it changes;
 * r("sys.time") the master's time in seconds WITHIN ITS HOUR (0..3600): a float keeps a tenth of a
 * millisecond there, and a phase whose period divides an hour goes on across the wrap. Without a
 * master: the card's own time, like clock(). */
static void publishClock(){
    static int8_t said = -1;
    const int8_t st = (int8_t)SharedClock::state();
    if (st != said) { said = st; FluxRegistry::update("sys.clock", (float)st); }
    const int64_t m = SharedClock::masterNowUs();
    const int64_t hourUs = 3600LL * 1000000LL;
    FluxRegistry::update("sys.time", (float)((double)(((m % hourUs) + hourUs) % hourUs) / 1e6));
}

static void publierEtatsCv(){
    float v;
    if (CvIo::takeInput(0, v))  FluxRegistry::update("sys.cv1", v);
    if (CvIo::takeInput(1, v))  FluxRegistry::update("sys.cv2", v);
    if (CvIo::takeOutput(0, v)) FluxRegistry::update("sys.cvout1", v);
    if (CvIo::takeOutput(1, v)) FluxRegistry::update("sys.cvout2", v);
}

/* ── L'AUTOPSIE D'UN BLOC LENT (MESURES §161) ────────────────────────────
 * Le pire bloc dit QUAND l'audio a attendu ; pas QUI tenait son coeur. Les
 * compteurs de FreeRTOS le savent (temps de chaque tache, interruptions
 * comprises : comptees a la tache interrompue). Moyennes sur quelques
 * secondes, ils noyaient un bloc de 248 ms parmi des fenetres propres. Le
 * surveillant les PHOTOGRAPHIE donc a chaque tour (un quart de seconde) :
 * au bloc lent, l'ecart entre les deux dernieres photos nomme ce qui a
 * tourne, coeur par coeur, pendant CE quart de seconde-la. Photos en PSRAM :
 * pas un octet de RAM interne. */
namespace {
/* LE CHRONO DE LA BOUCLE. L'autopsie dit QUELLE tache tenait le coeur ; quand
 * c'est loopTask, ceci dit OU : chaque appel de nidmi_loop() est chronometre,
 * et le plus long du quart de seconde accompagne le bloc lent. */
const char* g_sectionNom = "-";
uint32_t    g_sectionUs  = 0;
}  // namespace

/* L'appel en cours de la boucle — lu par le tic du coeur 1 (AudioEngine,
 * sonde de l'ordonnanceur) : ou une suspension a commence. */
const char* volatile g_sectionEnCours = "-";

/* WHERE THE LOOP SPENDS ITS TIME, section by section (MESURES §349): each nidmi_section() closes
 * the one before and adds its time to it. « hors boucle » (the sleep, what runs before the first
 * section) is not counted. Read by /api/diag/gigue → sections; loopTask only, no lock. */
namespace {
constexpr int SECTIONS_MAX = 16;
struct SectionCumul { const char* nom; uint64_t us; uint32_t n; };
SectionCumul g_sections[SECTIONS_MAX] = {};
uint32_t g_sectionDebut = 0;
}  // namespace

uint32_t nidmi_section(const char* nom) {
    const uint32_t now = micros();
    const char* avant = g_sectionEnCours;
    if (avant && strcmp(avant, "hors boucle") && strcmp(avant, "-")) {
        for (int i = 0; i < SECTIONS_MAX; i++) {
            if (!g_sections[i].nom) g_sections[i].nom = avant;
            if (g_sections[i].nom == avant) { g_sections[i].us += now - g_sectionDebut; g_sections[i].n++; break; }
        }
    }
    g_sectionEnCours = nom;
    g_sectionDebut = now;
    return now;
}

String nidmi_sections_json() {
    String j = "[";
    for (int i = 0; i < SECTIONS_MAX && g_sections[i].nom; i++) {
        if (i) j += ",";
        j += "{\"n\":\"" + String(g_sections[i].nom) + "\",\"total_ms\":" + String((uint32_t)(g_sections[i].us / 1000))
           + ",\"moy_us\":" + String(g_sections[i].n ? (uint32_t)(g_sections[i].us / g_sections[i].n) : 0) + "}";
    }
    return j + "]";
}

void nidmi_autopsie(bool active);   // plus bas, apres l'anneau des photos
bool nidmi_autopsieActive();

void nidmi_chrono(const char* nom, uint32_t t0) {
    const uint32_t d = micros() - t0;
    if (d > g_sectionUs) { g_sectionUs = d; g_sectionNom = nom; }
}

namespace {
constexpr UBaseType_t AUTOPSIE_TACHES = 32;
/* HUIT QUARTS DE SECONDE. Un bloc lent de 422 ms en couvre deux ou trois : ce
 * qui l'a cause peut dater du tour d'avant, deja remis a zero quand le bloc,
 * enfin fini, se signale. D'ou un anneau : photos des taches, et releves du
 * tour (flash, appel le plus long, sondes), agreges sur la duree du bloc. */
constexpr uint8_t TOURS = 8;
struct Photo { TaskStatus_t t[AUTOPSIE_TACHES]; UBaseType_t n; uint32_t total; };
Photo*  g_photos = nullptr;          // TOURS photos, en PSRAM
uint8_t g_photoDerniere = 0;         // indice de la plus recente
uint8_t g_photosPrises = 0;

/* A LA DEMANDE. Une photo tient le verrou du noyau ~3 ms, interruptions
 * coupees, sur le coeur de l'audio : sans danger (le DMA a 30 ms d'avance),
 * mais permanent. Eteinte par defaut ; /api/diag/autopsie l'allume le temps
 * d'une mesure (en RAM : un redemarrage l'eteint). */
bool g_autopsie = false;

void photographierTaches() {
    if (!g_autopsie) return;
    if (!g_photos) {
        g_photos = (Photo*)heap_caps_calloc(TOURS, sizeof(Photo), MALLOC_CAP_SPIRAM);
        if (!g_photos) return;
    }
    g_photoDerniere = (g_photoDerniere + 1) % TOURS;
    Photo& ph = g_photos[g_photoDerniere];
    ph.n = uxTaskGetSystemState(ph.t, AUTOPSIE_TACHES, &ph.total);
    if (g_photosPrises < TOURS) g_photosPrises++;
}

/* Qui a tourne, coeur par coeur, sur les `tours` derniers quarts de seconde. */
String quiTenaitLesCoeurs(uint8_t tours) {
    if (!g_photos || g_photosPrises < 2) return String("autopsie indisponible");
    if (tours >= g_photosPrises) tours = g_photosPrises - 1;
    if (tours < 1) tours = 1;
    const Photo& d = g_photos[g_photoDerniere];
    const Photo& a = g_photos[(g_photoDerniere + TOURS - tours) % TOURS];
    struct Rang { const char* nom = nullptr; uint32_t us = 0; };
    constexpr int RANGS = 4;
    Rang rangs[3][RANGS];                    // coeur 0, coeur 1, sans coeur ; quatre premiers
    for (UBaseType_t i = 0; i < d.n; i++) {
        const TaskStatus_t& t = d.t[i];
        const TaskStatus_t* avant = nullptr;
        for (UBaseType_t j = 0; j < a.n && !avant; j++)
            if (a.t[j].xHandle == t.xHandle) avant = &a.t[j];
        if (!avant) continue;                // nee entre les deux photos
        const uint32_t us = t.ulRunTimeCounter - avant->ulRunTimeCounter;
        const int k = (t.xCoreID == 0 || t.xCoreID == 1) ? (int)t.xCoreID : 2;
        // Insertion dans un classement de RANGS places.
        for (int r = 0; r < RANGS; r++) {
            if (us > rangs[k][r].us) {
                for (int q = RANGS - 1; q > r; q--) rangs[k][q] = rangs[k][q - 1];
                rangs[k][r] = { t.pcTaskName, us };
                break;
            }
        }
    }
    /* L'HERITAGE DE PRIORITE. Une tache qui tient un verrou attendu par une
     * tache plus prioritaire en prend la priorite : si c'est loopTask, plus
     * rien sous elle ne passe — l'audio compris, pret mais jamais elu. Toute
     * tache vue au-dessus de sa priorite de base sur ces tours est nommee. */
    const char* eleveNom = nullptr;
    unsigned eleveBase = 0, eleveCourante = 0;
    for (uint8_t j = 0; j <= tours; j++) {
        const Photo& ph = g_photos[(g_photoDerniere + TOURS - j) % TOURS];
        for (UBaseType_t i = 0; i < ph.n; i++) {
            const TaskStatus_t& t = ph.t[i];
            if (t.uxCurrentPriority > t.uxBasePriority && t.uxCurrentPriority > eleveCourante) {
                eleveNom = t.pcTaskName;
                eleveBase = (unsigned)t.uxBasePriority;
                eleveCourante = (unsigned)t.uxCurrentPriority;
            }
        }
    }
    /* ET L'AUDIO, DANS QUEL ETAT ? Pret sans etre elu, bloque (sur la file du
     * DMA, ou ailleurs), suspendu (une attente sans fin se range la aussi) :
     * chaque photo du bloc lent le dit. R=pret E=en cours B=bloque S=suspendu. */
    char etatsAudio[TOURS + 2] = "";
    uint8_t ne = 0;
    UBaseType_t prioAudioMin = 99;
    for (int j = tours; j >= 0 && ne < TOURS; j--) {
        const Photo& ph = g_photos[(g_photoDerniere + TOURS - j) % TOURS];
        for (UBaseType_t i = 0; i < ph.n; i++) {
            if (strcmp(ph.t[i].pcTaskName, "audio") != 0) continue;
            if (ph.t[i].uxCurrentPriority < prioAudioMin) prioAudioMin = ph.t[i].uxCurrentPriority;
            const eTaskState e = ph.t[i].eCurrentState;
            etatsAudio[ne++] = e == eRunning ? 'E' : e == eReady ? 'R' : e == eBlocked ? 'B'
                             : e == eSuspended ? 'S' : '?';
            break;
        }
    }
    etatsAudio[ne] = 0;
    char l[240];
    auto ms = [](uint32_t us) { return (unsigned long)((us + 500) / 1000); };
    char eleve[56] = "";
    if (eleveNom) snprintf(eleve, sizeof eleve, " | ELEVEE %s %u->%u", eleveNom, eleveBase, eleveCourante);
    const size_t le = strlen(eleve);
    snprintf(eleve + le, sizeof eleve - le, " | audio %s prio %u", etatsAudio, (unsigned)prioAudioMin);
    auto nom = [&rangs](int k, int r) { return rangs[k][r].nom ? rangs[k][r].nom : "-"; };
    snprintf(l, sizeof l, "qui, sur %lu ms : c1 %s %lu, %s %lu, %s %lu, %s %lu | c0 %s %lu, %s %lu%s",
             ms(d.total - a.total),
             nom(1, 0), ms(rangs[1][0].us), nom(1, 1), ms(rangs[1][1].us),
             nom(1, 2), ms(rangs[1][2].us), nom(1, 3), ms(rangs[1][3].us),
             nom(0, 0), ms(rangs[0][0].us), nom(0, 1), ms(rangs[0][1].us),
             eleve);
    return String(l);
}

}  // namespace

void nidmi_autopsie(bool active) { g_autopsie = active; if (!active) g_photosPrises = 0; }
bool nidmi_autopsieActive() { return g_autopsie; }

/* ARMED FOR THE NEXT BOOTS (RTC memory: a software restart keeps it, a power cut does not).
 * A late block at boot came once in three or four restarts, before any request could switch
 * the autopsy on: armed, it is on from nidmi_begin(), restart after restart, until switched off. */
RTC_NOINIT_ATTR static uint32_t s_autopsyBootMagic;
static const uint32_t AUTOPSY_BOOT_MAGIC = 0x4155544FUL;   // "AUTO"
void nidmi_autopsyAtBoot(bool armed) { s_autopsyBootMagic = armed ? AUTOPSY_BOOT_MAGIC : 0; }
bool nidmi_autopsyAtBootArmed() { return s_autopsyBootMagic == AUTOPSY_BOOT_MAGIC; }

namespace {
/* Les releves d'un tour, dans le meme anneau que les photos. */
struct Tour {
    uint32_t ops = 0, flashUs = 0, flashPireUs = 0, attenteUs = 0;
    TaskHandle_t flashTache = nullptr, attenteTache = nullptr, plusTache = nullptr;
    uint32_t plusOps = 0;
    const char* section = "-";
    uint32_t sectionUs = 0, ecartEof = 0, nbEof = 0, ecartTic = 0;
};
Tour* g_tours = nullptr;             // TOURS releves, en PSRAM
}  // namespace

static void wifiBoucle(){
    PolitiqueWifi& p = g_politique;
    BasculeCable& b = g_bascule;
    const unsigned long now = millis();
    if (now - b.dernierTic < 250) return;
    b.dernierTic = now;

    if (!p.lu) {
        Preferences prefs;
        prefs.begin(NVS_OPTIONS_RESEAU, true);
        b.prioritaire = prefs.getBool(NVS_CLE_PRIORITAIRE, true);
        // Sans lien reseau USB, jamais : la carte ne serait plus configurable.
        p.autonome = prefs.getBool(NVS_CLE_AUTONOME, false) && nidmi_usbnet::enabled();
        prefs.end();
        p.lu = true;
        b.lu = true;
        b.depuis = now;
    }

    // Les demandes — de l'app ou d'un script. L'etat change tout de suite ; la
    // memorisation passe par les ecritures differees (« LE WIFI : TROIS REGLES »).
    const int8_t dPrio = g_basculeDemande;
    if (dPrio >= 0) {
        g_basculeDemande = -1;
        if ((dPrio == 1) != b.prioritaire) {
            b.prioritaire = (dPrio == 1);
            Differe::nvsOctet(NVS_OPTIONS_RESEAU, NVS_CLE_PRIORITAIRE, b.prioritaire ? 1 : 0);
        }
    }
    const int8_t dAuto = g_demandeAutonome;
    if (dAuto >= 0) {
        g_demandeAutonome = -1;
        const bool voulu = (dAuto == 1) && nidmi_usbnet::enabled();
        if (voulu != p.autonome) {
            p.autonome = voulu;
            Differe::nvsOctet(NVS_OPTIONS_RESEAU, NVS_CLE_AUTONOME, p.autonome ? 1 : 0);
        }
    }
    const int8_t dForce = g_demandeForce;
    if (dForce >= 0) {
        g_demandeForce = -1;
        p.force = (dForce == 1);
    }
    if (g_relanceDemandeScript) {
        g_relanceDemandeScript = false;
        if (p.derniereRelanceScript == 0 || now - p.derniereRelanceScript >= RELANCE_SCRIPT_TOUS_MS) {
            p.derniereRelanceScript = now;
            nidmi_usbnet::relancer();
        }
    }
    if (g_sysInconnu && !p.sysInconnuDit) {
        p.sysInconnuDit = true;
        NIDMI_WEB_LOG("[NiDMI] s(\"%s\") : la carte n'a pas cette fonction — elle connait "
                      VOCABULAIRE_SYS_COMMANDES, g_sysInconnuNom);
    }

    /* LE SURVEILLANT DE L'AUDIO. Un bloc dure 2,5 ms et son aller-retour
     * normal ~4,7 ms ; au-dela de 8 ms, quelque chose l'a retenu — on le dit,
     * avec ce qui se passait, et QUI tournait (l'autopsie, plus haut) : c'est
     * la seule facon de relier un decrochage a sa cause. Rare par
     * construction (rien a dire en regime normal). */
    {
        uint32_t rendu = 0;
        AudioEngine::serviceListening();
        const uint32_t pire = AudioEngine::pireBlocEtRaz(&rendu);
        {
            // Les compteurs du son, en memoire RTC : un redemarrage ne les efface plus (§162).
            uint32_t blocs, retards, retardsEcritures;
            AudioEngine::compteursSon(blocs, retards, retardsEcritures);
            JournalAvant::compteurs(blocs, retards, retardsEcritures);
        }
        const SurveillantFlash::Releve fl = SurveillantFlash::releverEtRaz();
        {
            static bool rafaleDite = false;     // the rule of §242: said once, with its stack
            String r, pile;
            if (!rafaleDite && SurveillantFlash::rafaleCoeur1(r, pile)) {
                rafaleDite = true;
                NIDMI_WEB_LOG("[flash] rafale de lectures partie du coeur 1, celui de l'audio (§242) : %s", r.c_str());
                // A console line holds ~200 characters: the stack in lines of eight.
                for (int i = 0; i < (int)pile.length(); i += 9 * 8)
                    NIDMI_WEB_LOG("[flash] pile :%s", pile.substring(i, i + 9 * 8).c_str());
            }
        }
        uint32_t ecartEof = 0, nbEof = 0, ecartTic = 0;
        AudioEngine::sondesEtRaz(ecartEof, nbEof, ecartTic);
        const uint32_t tp = nidmi_section("photo");
        if (g_autopsie) photographierTaches();
        else g_photoDerniere = (g_photoDerniere + 1) % TOURS;   // l'anneau des releves avance
        nidmi_chrono("photo", tp);
        g_sectionEnCours = "wifiBoucle";
        if (!g_tours) g_tours = (Tour*)heap_caps_calloc(TOURS, sizeof(Tour), MALLOC_CAP_SPIRAM);
        if (g_tours) {
            Tour& t = g_tours[g_photoDerniere];      // meme indice que la photo du tour
            t.ops = fl.operations; t.flashUs = fl.totalUs; t.flashPireUs = fl.pireUs;
            t.flashTache = fl.pireTache; t.section = g_sectionNom; t.sectionUs = g_sectionUs;
            t.attenteUs = fl.pireAttenteUs; t.attenteTache = fl.pireAttenteTache;
            t.plusOps = fl.plusOps; t.plusTache = fl.plusTache;
            t.ecartEof = ecartEof; t.nbEof = nbEof; t.ecartTic = ecartTic;
        }
        if (pire > 8000) {
            /* Les tours que ce bloc a couverts, plus celui ou il a commence. */
            uint8_t k = (uint8_t)(pire / 250000 + 2);
            if (k > TOURS - 1) k = TOURS - 1;
            Tour s;
            if (g_tours) {
                for (uint8_t j = 0; j < k; j++) {
                    const Tour& u = g_tours[(g_photoDerniere + TOURS - j) % TOURS];
                    s.ops += u.ops; s.flashUs += u.flashUs; s.nbEof += u.nbEof;
                    if (u.flashPireUs > s.flashPireUs) { s.flashPireUs = u.flashPireUs; s.flashTache = u.flashTache; }
                    if (u.attenteUs > s.attenteUs) { s.attenteUs = u.attenteUs; s.attenteTache = u.attenteTache; }
                    if (u.plusOps > s.plusOps) { s.plusOps = u.plusOps; s.plusTache = u.plusTache; }
                    if (u.sectionUs > s.sectionUs) { s.sectionUs = u.sectionUs; s.section = u.section; }
                    if (u.ecartEof > s.ecartEof) s.ecartEof = u.ecartEof;
                    if (u.ecartTic > s.ecartTic) s.ecartTic = u.ecartTic;
                }
            }
            NIDMI_WEB_LOG("[audio] bloc lent : %lu.%lu ms, dont rendu %lu.%lu (radio %d, sta %d, cable %d, %lus depuis un rallumage)",
                          (unsigned long)(pire / 1000), (unsigned long)((pire % 1000) / 100),
                          (unsigned long)(rendu / 1000), (unsigned long)((rendu % 1000) / 100),
                          serverCore.radioWifiAllumee() ? 1 : 0,
                          // radio coupee, l'interface STA est detruite : ne pas la lire
                          serverCore.radioWifiAllumee() ? (int)WiFi.status() : -1,
                          nidmi_usbnet::reseauActif() ? 1 : 0,
                          g_rallumageA ? (unsigned long)((now - g_rallumageA) / 1000) : 0UL);
            if (g_autopsie) NIDMI_WEB_LOG("[audio] %s", quiTenaitLesCoeurs(k).c_str());
            NIDMI_WEB_LOG("[audio] sur %u tours : boucle %s %lu.%lu ms ; %lu fins de tampon, ecart max %lu.%lu ms ; tic coeur 1 ecart max %lu.%lu ms",
                          (unsigned)k, s.section,
                          (unsigned long)(s.sectionUs / 1000), (unsigned long)((s.sectionUs % 1000) / 100),
                          (unsigned long)s.nbEof,
                          (unsigned long)(s.ecartEof / 1000), (unsigned long)((s.ecartEof % 1000) / 100),
                          (unsigned long)(s.ecartTic / 1000), (unsigned long)((s.ecartTic % 1000) / 100));
            {
                uint32_t suspUs = 0; const char* suspSection = nullptr; TaskHandle_t suspTache = nullptr;
                AudioEngine::sondeSuspensionEtRaz(suspUs, suspSection, suspTache);
                const uint32_t retardGarde = AudioEngine::gardeRetardEtRaz();
                NIDMI_WEB_LOG("[audio] ordonnanceur coeur 1 : suspendu au plus %lu.%lu ms, commence dans %s (%s) ; garde d'election en retard de %lu.%lu ms au plus",
                              (unsigned long)(suspUs / 1000), (unsigned long)((suspUs % 1000) / 100),
                              suspSection ? suspSection : "-",
                              suspTache ? pcTaskGetName(suspTache) : "-",
                              (unsigned long)(retardGarde / 1000), (unsigned long)((retardGarde % 1000) / 100));
            }
            NIDMI_WEB_LOG("[audio] flash : %lu op, dont %lu par %s en un tour, %lu.%lu ms en tout, pire %lu.%lu ms (%s) ; attente du coeur voisin : pire %lu.%lu ms (%s)",
                          (unsigned long)s.ops, (unsigned long)s.plusOps,
                          s.plusTache ? pcTaskGetName(s.plusTache) : "-",
                          (unsigned long)(s.flashUs / 1000), (unsigned long)((s.flashUs % 1000) / 100),
                          (unsigned long)(s.flashPireUs / 1000), (unsigned long)((s.flashPireUs % 1000) / 100),
                          s.flashTache ? pcTaskGetName(s.flashTache) : "-",
                          (unsigned long)(s.attenteUs / 1000), (unsigned long)((s.attenteUs % 1000) / 100),
                          s.attenteTache ? pcTaskGetName(s.attenteTache) : "-");
        }
        g_sectionUs = 0;
        g_sectionNom = "-";
    }
    surveillerLienCable(now);
    relanceAuDemarrage(now);        // le cable jamais active apres un demarrage (§183)
    forgetCrashRun(now);            // a life of a minute ends a run of crashes (§246)
    const bool essai = g_essai.enCours || g_essaiDemande;
    if (g_holdSta) {
        const bool host = nidmi_usbnet::linkUp() && !nidmi_usbnet::suspendu();
        const char* why = (b.tientLeWifi || p.autonomeTient) ? ""   // cut: the hold has done its work
                        : p.force                            ? "WiFi force"
                        : !b.prioritaire && !p.autonome      ? "reglage retire"
                        : !host && now >= HOLD_NO_HOST_MS    ? "pas d'ordinateur sur le cable"
                        : now >= HOLD_MAX_MS                 ? "le cable ne vit pas"
                        : nullptr;
        if (why && !*why) FixedIp::wontAssociate();   // the cable took over: no box at this boot (§483)
        if (why) {
            g_holdSta = false;
            g_lastStaConnectAttempt = 0;                  // the box at once
            g_staReconnectInterval = STA_RECONNECT_BASE_MS;
            if (*why) NIDMI_WEB_LOG("[NiDMI] WiFi : la box est rejointe (%s)", why);
        }
    }
    // Une remise en marche qui a manque de memoire se retente — si la radio
    // est encore voulue : l'instrument autonome l'annule.
    const bool reessai = b.radioEnAttente && now - b.radioEchecA >= CABLE_RADIO_REESSAI_MS;

    if (p.force) {
        // La radio doit etre la : on la reprend a qui la tient.
        if (b.tientLeWifi || p.autonomeTient) {
            b.tientLeWifi = false;
            p.autonomeTient = false;
            b.depuis = now;
            b.retours++;
            b.derniereCause = "force";
            b.retourA = now;
            b.vivantDepuis = 0;
        }
        if (reessai || (!serverCore.radioWifiAllumee() && !b.radioEnAttente && !essai))
            basculeRallumerRadio(now);
    } else if (p.autonome) {
        // La radio doit etre coupee. Deja coupee par la bascule, ou en attente
        // d'etre rallumee : elle change de main, sans rallumage inutile.
        if (b.tientLeWifi || b.radioEnAttente) {
            b.tientLeWifi = false;
            b.radioEnAttente = false;
            b.depuis = now;
            b.vivantDepuis = 0;
            p.autonomeTient = true;
        }
        if (!p.autonomeTient && serverCore.radioWifiAllumee() && !essai && serverCore.coupureSure()) {
            serverCore.couperRadioWifi();
            p.autonomeTient = true;
            NIDMI_WEB_LOG("[NiDMI] instrument autonome : WiFi coupe");
        }
    } else {
        if (reessai) basculeRallumerRadio(now);
        if (p.autonomeTient) {                     // l'autonomie retiree : la radio revient
            p.autonomeTient = false;
            b.depuis = now;
            b.retourA = now;
            b.retours++;
            b.derniereCause = "autonome";
            basculeRallumerRadio(now);
            NIDMI_WEB_LOG("[NiDMI] instrument autonome retire : WiFi rallume");
        }
        basculeCable(now);
    }
    publierEtatsSys();
}

// Le mapping GPIO est maintenant géré par PinMapper

// Charger configuration pins depuis NVS
void loadPinConfigs() {
    // Le ComponentManager gère maintenant le chargement des configurations
    g_componentManager.reloadConfigs();
}

// Traitement des composants dans la boucle
void processComponents() {
    // Le ComponentManager gère maintenant tous les composants
    g_componentManager.update();
}

// Diagnostic touch au boot : mettre à 1 pour activer, 0 pour désactiver.
// Surchargeable au build : -DTOUCH_BOOT_DIAG=0 desactive le diagnostic.
// GPIO1 est AUSSI le BCK de l'I2S (AudioEngine.h) : touchRead(1) bascule la
// broche en mode RTC, et rien ne garantit qu'un i2s.begin() ulterieur la
// reprenne. Piste testee pour le blocage de la tache audio.
// 0 PAR DEFAUT : le diagnostic sonde GPIO1 (T1) au boot, or GPIO1 est le BCK de
// l'I2S sur la maquette audio. touchRead() capture la broche au peripherique
// tactile et l'I2S ne peut plus la cadencer -> tache audio figee (MESURES.md
// §19). Le remede par touch_pad_deinit() crashait (conflit legacy/new driver) :
// on NE SONDE simplement PAS. Reactiver avec -DTOUCH_BOOT_DIAG=1 sur une carte
// sans audio sur ces broches.
#ifndef TOUCH_BOOT_DIAG
#define TOUCH_BOOT_DIAG 0
#endif

static void touchDiag(const char* label) {
#if TOUCH_BOOT_DIAG && (defined(CONFIG_IDF_TARGET_ESP32S3) || defined(ARDUINO_ESP32S3_DEV) || defined(ARDUINO_ESP32S3))
    Serial.printf("[TOUCH DIAG] %s: ", label);
    for (int i = 0; i < 5; i++) {
        uint32_t v = touchRead(1); // GPIO1 = T1
        Serial.printf("%lu ", (unsigned long)v);
        delay(50);
    }
    Serial.println();
#else
    (void)label;
#endif
}

void nidmi_begin() {
    /* AVANT tout chargement : lire la phase laissee par la vie precedente,
     * sinon le premier marquer() de ce demarrage l'ecraserait. */
    ComponentManager::capturerPhasePrecedente();
    capturerDemandeur();
    // Ce que la vie precedente a garde en memoire RTC — son resume dit qui a
    // demande le redemarrage : apres capturerDemandeur() (§162).
    JournalAvant::capturer();
    if (nidmi_autopsyAtBootArmed()) g_autopsie = true;
    captureShowPoint();    // before the first transport announcement overwrites it (§244)
    HeapTrough::begin();   // armed for this boot: the heap, read from now on (§243)
    Serial.begin(115200);
    delay(50);

    touchDiag("AVANT tout (juste apres Serial)");

    // Ne pas laisser la pile WiFi relire/écrire une config STA/AP dans la NVS système
    // (notre SSID AP et STA viennent du namespace Preferences "nidmi").
    WiFi.persistent(false);

    // Un crochet autour de chaque operation en flash : le surveillant de
    // l'audio dira, avec chaque bloc lent, ce que la flash faisait (§161).
    SurveillantFlash::installer();

    // Détecter et afficher le MCU
    PinMapper::detectMcu();
    PinMapper::printMappings();

    // Nettoyer les anciens réglages NVS si nécessaire
    // (décommentez la ligne suivante pour forcer le reset)
    // Preferences::clear("nidmi\n\n");

    // Lire nom serveur + STA depuis NVS (ne pas appeler get* si begin a échoué)
    Preferences preferences;
    String serverName = "nidmi";
    g_staSsid = "";
    g_staPass = "";
    g_staIpStr = "";
    g_staGwStr = "";
    g_staSnStr = "";
    bool touchEnabled = false;
    uint32_t storedSchema = 0;
    const bool usbMidiEnabled = nidmi_usb_midi_enabled_at_compile_time();

    if (preferences.begin("nidmi", true)) {
        serverName = preferences.getString("mdns_name", "nidmi");
        g_staSsid = preferences.getString("sta_ssid", "");
        g_staPass = preferences.getString("sta_pass", "");
        g_staIpStr = preferences.getString("sta_ip", "");
        g_staGwStr = preferences.getString("sta_gw", "");
        g_staSnStr = preferences.getString("sta_sn", "");
        touchEnabled = preferences.getBool("touch_enabled", false);
        storedSchema = preferences.getUInt("nvs_schema", 0);
        preferences.end();
    } else {
        Serial.println("[NiDMI] ERREUR: ouverture NVS en lecture échouée - NVS peut être corrompue");
        Serial.println("[NiDMI] Utilisation des valeurs par défaut. Flashez nidmi_clear_nvs pour réinitialiser.");
    }
    
    // Nettoyer le nom serveur (supprimer caractères invalides pour SSID WiFi)
    serverName.trim();  // Supprimer espaces en début/fin
    // Supprimer les caractères de contrôle et caractères invalides
    serverName.replace("\n", "");
    serverName.replace("\r", "");
    serverName.replace("\t", "");
    if (serverName.length() == 0) serverName = "nidmi";
    
    // Sauvegarder le nom mDNS dans NVS pour RTP-MIDI (seulement si NVS ouvre en écriture)
    if (preferences.begin("nidmi", false)) {
        // Garde de schéma NVS : si le format stocké diffère du firmware (mise à jour
        // incompatible), on réinitialise la config (pins/mux/mappings/osc) mais on
        // PRÉSERVE le réseau (STA + mDNS) -> la carte reste joignable, et on ne charge
        // jamais d'anciennes données dans une nouvelle structure.
        if (storedSchema == 0) {
            // Aucune version stockée : appareil existant déjà au format courant (ou NVS vierge).
            // On tamponne la version SANS rien effacer -> les réglages existants sont conservés.
            // (À la 1re introduction de la garde, le format courant EST le schéma v1.)
            preferences.putUInt("nvs_schema", NIDMI_NVS_SCHEMA_VERSION);
        } else if (storedSchema != NIDMI_NVS_SCHEMA_VERSION) {
            // Version connue mais différente -> format NVS incompatible (vrai changement, ex. v1->v2) :
            // on réinitialise la config (pins/mux/mappings/osc) mais on PRÉSERVE le réseau.
            Serial.printf("[NiDMI] Schéma NVS stocké=%u attendu=%u -> reset config (réseau préservé)\n",
                          (unsigned)storedSchema, (unsigned)NIDMI_NVS_SCHEMA_VERSION);
            preferences.clear();
            if (g_staSsid.length() > 0)  preferences.putString("sta_ssid", g_staSsid);
            if (g_staPass.length() > 0)  preferences.putString("sta_pass", g_staPass);
            if (g_staIpStr.length() > 0) preferences.putString("sta_ip", g_staIpStr);
            if (g_staGwStr.length() > 0) preferences.putString("sta_gw", g_staGwStr);
            if (g_staSnStr.length() > 0) preferences.putString("sta_sn", g_staSnStr);
            preferences.putUInt("nvs_schema", NIDMI_NVS_SCHEMA_VERSION);
        }
        // storedSchema == NIDMI_NVS_SCHEMA_VERSION -> rien à faire (déjà à jour)
        preferences.putString("mdns_name", serverName);
        preferences.putString("rtp_name", serverName);
        preferences.end();
    }
    
    Serial.println("[NiDMI] Names synchronized:");
    Serial.printf("  SSID: %s\n", serverName.c_str());
    Serial.printf("  mDNS: %s.local\n", serverName.c_str());

    const char* apSsid = serverName.c_str();
    const char* apPass = "nidmipass";
    const char* host   = serverName.c_str();

    touchDiag("AVANT WiFi/serveur");

    /* Le repertoire d'abord (MESURES §186) : il dit quelle composition est
       ouverte, donc ou la source, les cues et la chaine se lisent. */
    Repertoire::demarrer();
    /* The storage task, from here (§242): the flash bursts go through it — at 3 s, the loading of
       the sounds of storage, by restaurerAuBoot; it was started by that very loading. */
    StorageIndex::begin();
    StorageIndex::run(ScriptStore::preload, false);   // its scripts, on core 0, before the first cue asks the loop (§242)
    Modules::External::begin(crashesInARow() < 2);  // the externals it keeps, those its composition names loaded (§398, §404)
    CardText::begin();          // what talk says of the card: its addresses, its composition (§410)
    Instrument::demarrer();         // son nom (§188), hors de l'interface
    Live::demarrer();            // le verrou du jeu, relu AVANT le serveur (§197)
    // La composition que la carte garde pour l'app (MESURES §156) : lue en PSRAM
    // AVANT que le serveur ne reponde — une page chargee pendant le demarrage
    // recevrait sinon « aucune », et repartirait vide.
    Compo::demarrer();

    // Démarre l’AP : AP seul si aucun STA en NVS (évite soucis d’association client en APSTA « vide »)
    NIDMI_WEB_LOG("[MEM] avant WiFi: %d\n", (int)ESP.getFreeHeap());
    serverCore.begin(apSsid, apPass, host, g_staSsid.length() == 0);
    NIDMI_WEB_LOG("[MEM] apres WiFi+serveur: %d\n", (int)ESP.getFreeHeap());

    touchDiag("APRES WiFi/serveur");

    // Tente STA après que le mode APSTA soit configuré
    {
        Preferences prefs;
        prefs.begin(NVS_OPTIONS_RESEAU, true);
        const bool cableFirst = prefs.getBool(NVS_CLE_PRIORITAIRE, true) || prefs.getBool(NVS_CLE_AUTONOME, false);
        prefs.end();
        g_holdSta = nidmi_usbnet::enabled() && cableFirst && crashesInARow() < 2;
        if (g_holdSta && g_staSsid.length() > 0)
            NIDMI_WEB_LOG("[NiDMI] WiFi : la box attend le cable (cable prioritaire)");
    }
    // The fixed IP, unless the previous boot found its network silent (MESURES §483).
    const bool fixedIpNow = FixedIp::useAtBoot();
    if (g_staSsid.length() > 0 && !g_holdSta) {
        if (fixedIpNow && g_staIpStr.length() > 0 && g_staGwStr.length() > 0 && g_staSnStr.length() > 0) {
            IPAddress ip, gw, sn;
            if (ip.fromString(g_staIpStr) && gw.fromString(g_staGwStr) && sn.fromString(g_staSnStr)) {
                serverCore.setStaticStaIp(ip, gw, sn);
                Serial.printf("[NiDMI] STA static IP: %s GW: %s SN: %s\n", g_staIpStr.c_str(), g_staGwStr.c_str(), g_staSnStr.c_str());
            }
        }
        serverCore.connectSta(g_staSsid.c_str(), g_staPass.length() > 0 ? g_staPass.c_str() : nullptr);
    } else if (g_staSsid.length() == 0) {
        FixedIp::wontAssociate();   // no box at all: the cue at boot does not wait for it. Held for the
    }                               // cable, it waits: the box may be joined in a few seconds.
    if (g_staSsid.length() == 0) {
        Serial.println("[NiDMI] No STA configuration found");
    }
    
    // USB-MIDI : NIDMI_USB_MIDI_ENABLED_AT_COMPILE_TIME dans UsbMidiManager.h (pas NVS)
    g_midiRouter.enableUsbMidi(usbMidiEnabled);

    // Initialiser MidiRouter (qui initialisera USB MIDI si activé et supporté)
    g_midiRouter.begin();
    ModuleMidi::begin();
    /* The AMYboard's TRS MIDI (§348): after the USB MIDI input's queue, which it feeds. */
    DinMidi::begin();
    CvIo::begin();                  // the AMYboard's CV jacks (after the I2C bus is open)
    AudioIn::wanted();              // its audio input's option, read from the NVS here, once: not by the audio's start

    /* La chaine de la composition ouverte : la carte se reconfigure SEULE au
       demarrage. C'est la condition du headless — une carte deployee n'a pas de
       navigateur pour lui redire quoi faire. Tout vient de la composition :
       chain.txt et ses scripts (MESURES §186). */
    g_midiRouter.restaurerScript();
    // La table CC -> parametre de la composition ouverte, son cc.txt (§187) :
    // sans elle, un redemarrage rendait muets tous les potentiometres appris.
    CcMap::monter();
    OscMap::mount();

    /* print() d'un .nms : au journal ET vers l'app.
     * En headless, le moteur du navigateur n'execute plus rien — son
     * _msePrintLog n'est donc jamais appele, et la console de la zone I/O
     * restait vide alors que le script tournait tres bien. La carte pousse
     * maintenant une trame « NMS_PRINT:<etiquette>\x1f<valeur> » que l'app
     * affiche dans la console du bloc concerne.
     *
     * LE RAPPEL NE FAIT QUE DEPOSER (MESURES §173). Il s'execute dans la
     * tache qui fait tourner le script — MidiTask, le plus souvent — et il y
     * formatait deux fois un flottant, ecrivait le journal (port serie,
     * historique, memoire RTC) et poussait la trame : ~0,6 ms a chaque
     * print(), pendant lesquelles une note entrante attendait. Il depose
     * desormais un enregistrement de 52 octets ; la boucle formate, journalise
     * et pousse (impressionsDrainer). */
    impressionsInit();
    MappingEngine::surImpression([](const char* origine, const char* etiquette,
                                   float valeur, uint8_t montre,
                                   uint8_t pipe, uint8_t seg,
                                   const int16_t* assoc, uint8_t nAssoc) {
        /* Ce que coute une impression a la tache MIDI (§170), jusqu'au retour. */
        struct Chrono { const uint32_t t0 = micros(); ~Chrono() { Chronos::impression.noter(micros() - t0); } } chrono;
        /* NI COURBE NI NOMBRE N'ONT D'HISTORIQUE : s'ils ne partent pas, ils
         * n'existent pas. On sort donc AVANT meme de deposer — en headless ce
         * chemin ne coute rien du tout. Seul print() garde une trace. */
        if (montre != MappingEngine::MontreTexte && (!nidmi_ws_quelqu_un_ecoute() || Live::verrouille())) return;   // §363
        impressionDeposer(origine, etiquette, valeur, montre, pipe, seg, assoc, nAssoc);
    });

    /* MIDI USB ENTRANT -> moteur audio.
       Le port USB de la carte etait uniquement SORTANT : un clavier ou un DAW
       branche dessus n'avait aucun effet (UsbMidiManager::update() ne lisait
       rien). On branche donc la reception sur les memes deux destinations que
       le MIDI RTP : les composants (LEDs appairees) ET le moteur audio, pour
       que la carte SONNE quand on la joue de l'exterieur.
       Note : la porte de silence reste maitresse — sans PLAY, ces notes
       n'atteignent pas le DAC (MESURES.md §19). */
    serverCore.usbMidi().setMidiInputHooks(
        [](uint8_t ch, uint8_t note, uint8_t vel) { g_midiRouter.noteEntrante(ch, note, vel, false); },
        [](uint8_t ch, uint8_t note, uint8_t vel) { g_midiRouter.noteEntrante(ch, note, vel, true); },
        [](uint8_t ch, uint8_t cc, uint8_t val) { g_midiRouter.ccEntrant(ch, cc, val); }
    );
    /* THE PRESSURE OF A PAD (polyphonic aftertouch, §210): it was read and
       dropped. Through the map scripts — `polytouch.in(ch, note)` — it can now
       open a filter: a CC the script makes of it, learnt on the low-pass (§228). */
    serverCore.usbMidi().setPolyTouchHook(
        [](uint8_t ch, uint8_t note, uint8_t p) { g_midiRouter.polytouchEntrant(ch, note, p); });
    /* Pitch bend, channel pressure, program change (§222): through each group's map scripts,
       like the rest — a bend.in(), a touch.in(), a pgm.in() never ran on the card. */
    serverCore.usbMidi().setOtherInputHooks(
        [](uint8_t ch, int16_t bend) { g_midiRouter.bendEntrant(ch, bend); },
        [](uint8_t ch, uint8_t p)    { g_midiRouter.touchEntrant(ch, p); },
        [](uint8_t ch, uint8_t pgm)  { g_midiRouter.pgmEntrant(ch, pgm); });
    /* The clock of another device, to the modules that hear it (a patch's [midirealtimein]): no script does. */
    serverCore.usbMidi().setRealtimeHook([](uint8_t status) { AudioEngine::realtime(status); });
    /* A del(), a makenote(), a lag() go to the cue branch and the group of the link that set them
       aside (§221). */
    MappingEngine::onTag([](uint8_t tag) { g_midiRouter.emissionDifferee(tag); });
    NIDMI_WEB_LOG("[MEM] apres MidiRouter: %d\n", (int)ESP.getFreeHeap());

    // Interface réseau sur le câble USB. Impérativement APRÈS MidiRouter :
    // c'est lui qui appelle USB.begin(), et TinyUSB n'assemble sa
    // configuration qu'une fois. Le descripteur NCM, lui, a été enregistré
    // pendant l'initialisation statique (instance globale dans
    // UsbNetBootstrap.cpp), donc bien avant.
    if (nidmi_usbnet::enabled()) {
        if (nidmi_usbnet::begin()) {
            NIDMI_WEB_LOG("[UsbNet] %s", nidmi_usbnet::statusLine().c_str());
        }
        NIDMI_WEB_LOG("[MEM] apres UsbNet: %d\n", (int)ESP.getFreeHeap());
    }
    
    // Initialiser RTP-MIDI
    serverCore.rtpMidi().begin(serverName.c_str());
    /* LE POINT D'ENTREE UNIQUE, pour le RTP aussi (MESURES §172). Ses notes
     * n'allaient qu'aux composants (les LEDs) : ni scripts ni son — une note
     * jouee par le reseau n'etait pas la meme que par le cable. Comme l'USB,
     * elles passent par noteEntrante, qui applique la chaine puis joue et
     * allume. Chaque entree note son passage pour la LED de l'app (§167). */
    serverCore.rtpMidi().setMidiInputHooks(
        [](uint8_t ch, uint8_t note, uint8_t vel) { Activite::noter(Activite::MIDI_RTP);
                                                    g_midiRouter.noteEntrante(ch, note, vel, vel == 0); },
        [](uint8_t ch, uint8_t note, uint8_t vel) { Activite::noter(Activite::MIDI_RTP);
                                                    g_midiRouter.noteEntrante(ch, note, vel, true); },
        [](uint8_t ch, uint8_t cc,   uint8_t val) { Activite::noter(Activite::MIDI_RTP);
                                                    g_midiRouter.ccEntrant(ch, cc, val); }
    );
    NIDMI_WEB_LOG("[MEM] apres RTP-MIDI: %d\n", (int)ESP.getFreeHeap());
    
    // Initialiser Bluetooth MIDI
    serverCore.bluetooth().begin(serverName.c_str());
    NIDMI_WEB_LOG("[MEM] apres Bluetooth: %d\n", (int)ESP.getFreeHeap());
    
    touchDiag("AVANT ComponentManager.begin");

    // Les etats de la carte, lisibles par r("sys.<nom>") : poses AVANT que les
    // taches des scripts ne demarrent, pour que le bus n'ait plus qu'a en
    // changer les valeurs (NiDMI.cpp, « LES FONCTIONS DE LA CARTE »).
    publierEtatsSys();
    /* Le transport : ses options (NVS, une lecture) et qui publie son etat. Le
       premier etat part a 3 s, avec la liste (elle se lit dans storage) — §181. */
    Cues::restaurerOptions();
    TransportNotes::begin();        // a pedal on the next cue (§215): before MIDI reaches the cues
    Cues::surChangement(publierEtatsTransport);
    Repertoire::surOuverture(rechargerSurCoeur0);       // ouvrir = redemarrer dessus (§186), relu sur le coeur 0 (§242)
    /* Ce qui attend le silence pour s'ecrire en flash, dit aux onglets quand ca
       change (§188) : leur barre de titre dit « en attente du silence ». */
    Differe::surAttente([](uint16_t n) {
        char trame[32];
        snprintf(trame, sizeof trame, "NIDMI_ECRITURES:%u", (unsigned)n);
        nidmi_ws_pousser(trame);
    });

    // Initialiser ComponentManager
    g_componentManager.begin(&g_midiRouter);
    NIDMI_WEB_LOG("[MEM] apres ComponentManager: %d\n", (int)ESP.getFreeHeap());

    touchDiag("APRES ComponentManager.begin (MuxTask+MidiTask demarres)");
    
    Serial.println("[NiDMI] Ready");
    NIDMI_WEB_LOG("[NiDMI] Ready (console web dispo sur S3 si activée)");
    Serial.print("  AP SSID: "); Serial.println(apSsid);
    Serial.print("  AP PASS: "); Serial.println(apPass);
    Serial.print("  AP IP: "); Serial.println(WiFi.softAPIP());
    Serial.print("  mDNS: http://"); Serial.print(host); Serial.println(".local/");
    if (nidmi_usbnet::enabled()) {
        Serial.print("  USB net: http://"); Serial.print(nidmi_usbnet::ip());
        Serial.print("/  (aussi http://"); Serial.print(host); Serial.println(".local/)");
    }
    Serial.print("  RTP-MIDI: "); Serial.println(serverCore.rtpMidi().isReady() ? "Initialized" : "Failed");
    Serial.print("  Bluetooth: "); Serial.println(serverCore.bluetooth().isInitialized() ? "Initialized" : "Failed");
    Serial.printf("Touch Enabled: %s\n", touchEnabled ? "true" : "false");
    Serial.println();

    /* ── LA BOUCLE PASSE DEVANT LE SERVEUR WEB (MESURES §172) ──────────────
     * loopTask etait a la priorite 1, sous le serveur web (async_tcp, 10) qui
     * l'affamait : une page rechargee la bloquait 0,5 s, un panneau ouvert
     * 79 ms. Elle porte pourtant ce qui doit tomber a l'heure et que rien
     * d'autre ne porte : les minuteries des cues (le sequenceur de la carte),
     * le RTP-MIDI et l'OSC entrants, les ecritures au silence, la WebSocket.
     * Au-dessus du web, sous l'audio et l'USB : la boucle a 10, le web descend a 9
     * — rien d'autre n'occupe ces rangs sur le coeur 1. Elle dort 1 ms par
     * tour (§170) : le web garde tout le reste du coeur. C'est l'ordre du
     * projet — audio, puis le jeu, puis l'interface. */
    vTaskPrioritySet(nullptr, TaskPriority::LOOP);
    if (TaskHandle_t web = xTaskGetHandle("async_tcp")) vTaskPrioritySet(web, TaskPriority::WEB);
    else NIDMI_WEB_LOG("[NiDMI] tache async_tcp introuvable : le serveur web garde sa priorite");
    /* ... and nothing of the USB above the audio (§474): Arduino's usbd (until nidmi-core pins its own, at the
     * same rank) and its USB event loop, unpinned at 24 — its name is cut to 15 characters. */
    if (TaskHandle_t usbd = xTaskGetHandle("usbd")) vTaskPrioritySet(usbd, TaskPriority::USBD);
    if (TaskHandle_t ev = xTaskGetHandle("arduino_usb_eve")) vTaskPrioritySet(ev, TaskPriority::USB_EVENTS);
}

/* ── L'INTERVALLE ENTRE DEUX TOURS DE LA BOUCLE (MESURES §170) ─────────────
 * Le MIDI USB etait lu une fois par tour de nidmi_loop() : l'intervalle entre
 * deux tours est ce qu'une note attendait. Il n'est plus sur le chemin d'aucune
 * note, et reste mesure pour deux raisons : c'est la preuve, dans le meme
 * demarrage et sous la meme charge, de ce que l'ancien chemin coutait ; et
 * c'est ce qu'attend encore tout ce qui vit dans cette boucle (RTP, OSC, la
 * WebSocket). Publie par /api/diag/gigue (« boucle »). */
volatile uint32_t g_boucleMaxUs = 0, g_boucleTours = 0, g_boucleCumulUs = 0,
                  g_boucleRetards1ms = 0, g_boucleRetards5ms = 0;
void nidmi_boucle_reset() {
    g_boucleMaxUs = g_boucleTours = g_boucleCumulUs = g_boucleRetards1ms = g_boucleRetards5ms = 0;
}

void nidmi_loop() {
    {
        static uint32_t debutPrecedent = 0;
        const uint32_t debut = micros();
        if (debutPrecedent) {
            const uint32_t d = debut - debutPrecedent;
            if (d > g_boucleMaxUs) g_boucleMaxUs = d;
            if (d > 1000) g_boucleRetards1ms = g_boucleRetards1ms + 1;
            if (d > 5000) g_boucleRetards5ms = g_boucleRetards5ms + 1;
            g_boucleCumulUs = g_boucleCumulUs + d;
            g_boucleTours = g_boucleTours + 1;
        }
        debutPrecedent = debut;
    }
    AudioEngine::loopTurned();
    nidmi_section("tete");
    /* TWO PACES (MESURES §473). The loop turns every millisecond for what must fall on time — the cues, the
     * transport, the network MIDI and OSC that come in, the frames to the tabs. The rest — health, announcements,
     * values published to the scripts, waits, writes at the silence — is upkeep: every 10 ms. Run at every turn, it
     * took a third of core 1 at rest (~600 turns a second, each emptying the instruction cache that both cores
     * share), time the web server lacked when the sound was heavy. Something that must answer within the
     * millisecond does not go under `upkeep`. */
    static uint32_t upkeepAt = 0;
    const bool upkeep = (uint32_t)(millis() - upkeepAt) >= 10;
    if (upkeep) upkeepAt = millis();
    if (upkeep) {
        { static uint32_t said = 0; const uint32_t n = AudioEngine::fadesShortened();
          if (n != said) { said = n; NIDMI_WEB_LOG("[audio] fondu raccourci : les deux cues ensemble depassent le processeur"); } }
        Modules::External::retryTick(millis());   // an external waiting for a place the playing cue held (§429)
        AudioEngine::serviceLatency(Cues::enLecture());
        AudioEngine::soundsTick(millis());         // a sound a voice still held when it was to be parked or loaded
        LiveChain::tick(millis());                 // a live chain whose externals were loading (§467)
    }
    /* Chargement du process audio mémorisé, sur un tas encore vierge : c'est
       l'ordre d'allocation qui décide (MESURES.md §15), et trois secondes après
       le boot on est très loin devant l'ouverture d'un navigateur.

       Note honnête : ce déplacement de setup() vers loop() avait été fait en
       poursuivant un blocage de la tâche audio, sur l'hypothèse que le contexte
       d'appel comptait. C'ÉTAIT FAUX — la cause était le diagnostic tactile qui
       laissait GPIO1 (le BCK) au périphérique de touch (voir AudioEngine.cpp).
       L'appel est resté ici parce qu'il y est correct et qu'il laisse setup()
       se terminer, pas parce que setup() poserait un problème. */
    static bool audioRestaure = false;
    if (!audioRestaure && millis() > 3000) {
        audioRestaure = true;
        /* Le moteur que la composition ouverte EMPLOIE, deduit de ses cues —
           plus aucun choix memorise a cote (MESURES §187). */
        String son;
        const int moteur = Cues::moteurEmploye(son);
        AudioEngine::restaurerAuBoot(moteur, son.c_str());
        Cues::annoncerEtat();           // r("sys.cue")… : le premier état du transport
        /* LA LECTURE AU DÉMARRAGE (MESURES §181), APRÈS le son : la première cue
           doit trouver ses échantillons en mémoire. Sautée quand le garde-fou a
           coupé la restauration — la lecture pourrait être ce qui plante — et
           sur un démarrage à vide, demandé justement pour ne rien lancer. */
        /* After a crash, where the show was (§244) — whatever « lecture au demarrage » says. */
        if (AudioEngine::metriques().bootCoupe) {
            if (Cues::lectureAuDemarrage() || AudioEngine::bootFollowsCrash())
                NIDMI_WEB_LOG("[cues] lecture au demarrage SAUTEE : le garde-fou a coupe la restauration");
        } else if (nidmi_demarreAVide()) {
            if (Cues::lectureAuDemarrage())
                NIDMI_WEB_LOG("[cues] lecture au demarrage sautee : demarrage a vide");
        } else if (!resumeShow() && Cues::lectureAuDemarrage()) {
            askBootPlay();
        }
    }
    if (upkeep) serveBootPlay();

    uint32_t tc = nidmi_section("cues");
    executerRepertoire();           // s("sys.compo")…, avant le transport (§186)
    if (upkeep) TransportNotes::service();   // a learnt note: written, announced (§215)
    executerTransport();            // ce que les scripts ont demandé (s("sys.nextcue")…, §181)
    ModuleMidi::flush();            // what the modules send as MIDI
    Cues::boucle();                 // avance les cues minutées — la carte tient son propre temps
    nidmi_chrono("cues", tc); tc = nidmi_section("differe");
    if (upkeep) {
        ProcessCosts::loop();       // what each process cost, posted for the silence (§231)
        Differe::boucle();          // ce qui attend le silence pour s'écrire en flash
    }
    nidmi_chrono("differe", tc);

    if (g_crashAsked) esp_system_abort("crash demande par /api/diag/crash (banc)");
    // Redémarrage différé (laisse le temps à la réponse HTTP et à la NVS de se fermer proprement)
    if (g_requestDownload && (millis() - g_rebootRequestTime >= 2000)) {
        Differe::toutEcrireMaintenant();
        REG_WRITE(RTC_CNTL_OPTION1_REG, 0x1);   // force_download_boot
        ESP.restart();
    }
    if (g_requestReboot && (millis() - g_rebootRequestTime >= 2000)) {
        Differe::toutEcrireMaintenant();
        ESP.restart();
    }

    /* ── LE CABLE OU LE WIFI ────────────────────────────────────────────── */
    if (g_essaiDemande && !g_essai.enCours && millis() - g_essaiDemandeA >= 300 && serverCore.coupureSure()) {
        g_essaiDemande = false;
        g_essai = EssaiWifi();
        g_essai.dureeMs   = g_essaiDureeDemandee;
        g_essai.blocAvant = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
        g_essai.tasAvant  = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
        serverCore.couperRadioWifi();
        g_essai.debut   = millis();
        g_essai.enCours = true;
    }
    if (g_essai.enCours) {
        const unsigned long ecoule = millis() - g_essai.debut;
        // 3 s : le temps que esp_wifi_deinit() ait tout rendu.
        if (!g_essai.mesurePendant && ecoule >= 3000) {
            g_essai.blocPendant = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
            g_essai.tasPendant  = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
            g_essai.mesurePendant = true;
        }
        // LE MINUTEUR, ET RIEN D'AUTRE : la radio revient quoi qu'il arrive.
        if (ecoule >= g_essai.dureeMs) {
            serverCore.demarrerRadioWifi();
            g_lastStaConnectAttempt = 0;
            g_staReconnectInterval = STA_RECONNECT_BASE_MS;
            g_essai.enCours = false;
            g_essai.fait = true;
            g_essai.fin = millis();
        }
    }
    // 5 s apres le retour : la radio a repris ce qu'elle prend. Que reste-t-il ?
    if (g_essai.fait && !g_essai.mesureApres && millis() - g_essai.fin >= 5000) {
        g_essai.blocApres = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
        g_essai.tasApres  = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
        g_essai.mesureApres = true;
    }
    tc = nidmi_section("wifiBoucle");
    if (upkeep) {
    publierEtatsCv();
    Effects::publishBus();      // what the modules say: a follower's envelope (§380)
    CardText::refresh();        // what talk says of the card, every 2 s (§410)
    if (const uint16_t t = g_testDemande) {     // a gesture on the test lane (§413)
        g_testDemande = 0;
        const uint8_t what = t >> 8, n = t & 0xff;
        String reason;
        if (what == 3) TestLane::stop();
        else {
            // the first setting: test's signal, talk's what
            if (!TestLane::start(what == 1 ? "test" : "talk", "=" + String(n - 1), 0, reason))
                Serial.printf("[test] %s refused: %s\n", what == 1 ? "sys.test" : "sys.talk", reason.c_str());
        }
    }
    TestLane::poll();           // the test lane: stopped under the lock, announced (§412)
    direRefusRegistre();
    wifiBoucle();
    }
    nidmi_chrono("wifiBoucle", tc);
    if (g_relanceDemande) {
        g_relanceDemande = false;
        nidmi_usbnet::relancer();
    }

    // Tentative de reconnexion STA automatique si des identifiants sont connus.
    // connectSta() est non bloquant : on se contente de relancer WiFi.begin() et
    // d'espacer les tentatives via un backoff (10 s -> 60 s) remis à zéro une fois connecté.
    // GARDEE PAR LA RADIO : connectSta() appelle WiFi.begin(), qui RALLUMERAIT un
    // WiFi coupe sur commande — la coupure serait un mensonge, et la mesure fausse.
    tc = nidmi_section("sta");
    if (upkeep && g_staSsid.length() > 0 && serverCore.radioWifiAllumee() && !g_holdSta) {
        wl_status_t staStatus = WiFi.status();
        unsigned long now = millis();
        FixedIp::loop(staStatus == WL_CONNECTED);   // its gateway checked after the association (§483)
        if (staStatus == WL_CONNECTED) {
            if (!g_staWasConnected) {
                g_staWasConnected = true;
                NIDMI_WEB_LOG("[NiDMI] STA connectée, IP: %s", WiFi.localIP().toString().c_str());
            }
            g_staReconnectInterval = STA_RECONNECT_BASE_MS;
        } else {
            if (g_staWasConnected) {
                g_staWasConnected = false;
                NIDMI_WEB_LOG("[NiDMI] STA déconnectée");
            }
            if (now - g_lastStaConnectAttempt >= g_staReconnectInterval) {
                NIDMI_WEB_LOG("[NiDMI] STA non connecté, reconnexion auto (backoff %lus)...", g_staReconnectInterval / 1000);
                // Reconfigurer éventuellement l'IP statique (sauf repli DHCP, §483)
                if (FixedIp::applies() && g_staIpStr.length() > 0 && g_staGwStr.length() > 0 && g_staSnStr.length() > 0) {
                    IPAddress ip, gw, sn;
                    if (ip.fromString(g_staIpStr) && gw.fromString(g_staGwStr) && sn.fromString(g_staSnStr)) {
                        serverCore.setStaticStaIp(ip, gw, sn);
                    }
                }
                serverCore.connectSta(g_staSsid.c_str(), g_staPass.length() > 0 ? g_staPass.c_str() : nullptr);
                g_lastStaConnectAttempt = now;
                g_staReconnectInterval *= 2;
                if (g_staReconnectInterval > STA_RECONNECT_MAX_MS) g_staReconnectInterval = STA_RECONNECT_MAX_MS;
            }
        }
    }

    nidmi_chrono("sta", tc);
    serverCore.update();            // chronometre appel par appel (ServerCore.cpp)

    // Lien USB : épingle la tâche usbd au cœur de l'interruption (sans quoi
    // l'émission se fige, MESURES §147), suit le montage pour le netif, et
    // porte l'activation mDNS. N'annonce PAS l'état du lien : il appartient
    // au pilote NCM.
    tc = nidmi_section("usbnet");
    nidmi_usbnet::update();
    nidmi_chrono("usbnet", tc);

    // La sante de la carte : calculee une fois par seconde, annoncee si elle change.
    tc = nidmi_section("sante");
    if (upkeep) {
        verifierSante();
        announceLoad();                 // the load of the two cores, to the tabs that asked (§210)
        announceMemory();               // ... and who holds the memory (§217)
        HealthLog::tick();              // ... and kept in time, for Régler → Santé (§362)
    }
    nidmi_chrono("sante", tc);

    // Recharger pins si demandé (débounce 500 ms pour grouper les sauvegardes séquentielles)
    if (g_requestReloadPins && (millis() - g_reloadRequestTime >= 500)) {
        g_requestReloadPins = false;
        g_componentManager.reloadConfigs();
    }
    
    tc = nidmi_section("composants");
    processComponents();
    nidmi_chrono("composants", tc);
    /* Le rattrapage de la console web : une ligne par tour, hors du rappel
     * WebSocket (voir WebDebugConsole.cpp). */
    /* LA SEULE FENETRE ou l'on ecrit sur la WebSocket : loopTask, par le
     * registre des onglets et sous son verrou. Tout le reste du firmware
     * POUSSE dans la file. Voir ServerCore.h, « LES ONGLETS » (§171). */
    tc = nidmi_section("ws");
    /* Le resume de ce que la carte a recu (§167) : AVANT le drainage, pour
     * partir dans ce meme tour. Au plus une trame toutes les 150 ms. */
    if (upkeep) Activite::publier(millis());   // at most one frame every 150 ms
    impressionsDrainer();           // les print()/graph() des scripts (§173)
    nidmi_ws_drainer();
    nidmi_chrono("ws", tc); tc = nidmi_section("journal");
    nidmi_web_debug_pump();
    nidmi_chrono("journal", tc);
    tc = nidmi_section("sd");
    if (upkeep) SdCard::service();  // la carte SD : reprise, carte perdue, annonce (elle se limite a 250 ms)
    /* The shared clock (NiDMI Cuecast, CUECAST_SPEC.md): UDP 8010 opened once an interface exists
     * (asked once a second from 3 s on), then the beacons drained into the core. A few µs a turn. */
    static bool syncOpen = false;
    static uint32_t syncAsked = 0;
    if (!syncOpen && millis() > 3000 && millis() - syncAsked > 1000) { syncAsked = millis(); syncOpen = SharedClock::begin(); }
    if (upkeep) SharedClock::service();   // the beacons are dated by lwIP: drained and fitted at the upkeep's pace
    publishClock();                       // sys.clock, sys.time: what the scripts read of it
    /* The card's beacon (§477): UDP 8011 opened like the clock's; then, at the upkeep's pace, an
     * answer to whoever called — nothing at all when nobody does. */
    static bool beaconOpen = false;
    static uint32_t beaconAsked = 0;
    if (!beaconOpen && millis() > 3000 && millis() - beaconAsked > 1000) { beaconAsked = millis(); beaconOpen = CardBeacon::begin(); }
    if (upkeep) CardBeacon::service();
    if (beaconOpen) GroupGo::service();   // every turn: a dated click is due to the millisecond (§528)
    nidmi_section("hors boucle");

    /* LA BOUCLE DORT A CHAQUE TOUR (MESURES §170 ; elle cedait la main depuis
     * le §163). Sur le coeur 1, une tache devenue prete n'est pas toujours
     * elue (§161) : l'audio y restait « prete » pendant que loopTask (priorite
     * 1) tournait seule — d'ou taskYIELD() ici, qui faisait choisir
     * l'ordonnanceur a chaque tour. Mais la boucle reprenait aussitot : 93 %
     * du coeur 1, 7 000 tours par seconde a parcourir beaucoup de code. Or le
     * cache d'instructions de l'ESP32-S3 (16 Ko) est PARTAGE par les deux
     * coeurs : ce tourbillon en chassait le code des autres taches. Dormir un
     * battement (1 ms) fait choisir l'ordonnanceur tout autant, et rend le
     * coeur : mesure, la boucle tombe a 13-17 % du coeur 1, l'interpreteur de
     * scripts gagne 15 % (408 -> 346 µs par execution), l'audio ne perd rien.
     * Rien de ce qui reste dans la boucle ne se joue a la milliseconde : le
     * MIDI USB n'y passe plus (§170), le reste est du reseau, des minuteries
     * de cues et des ecritures au silence. */
    vTaskDelay(1);
}

// Instance globale
NiDMIServer nidmi;

// Implémentation de l'interface publique
void NiDMIServer::begin() {
    nidmi_begin();
}

void NiDMIServer::loop() {
    nidmi_loop();
}
