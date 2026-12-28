#include "../midi/MidiRest.h"
#include "../sync/SharedClock.h"
#include <esp_timer.h>
#include "../audio/SdStream.h"
#include "../diag/SurveillantFlash.h"
#include "../diag/HeapTrough.h"
#include "../diag/HealthLog.h"
extern "C" void nidmi_requestCrash();   // NiDMI.cpp: the loop panics (§244)
String nidmi_sections_json();            // NiDMI.cpp: where the loop spends its time (§349)
#include "../config/Occupations.h"
#include "../managers/ComponentManager.h"
#include "../Globals.h"
#include "APICommon.h"
#include <esp_intr_alloc.h>
#include <stdio.h>
#include "../audio/AudioEngine.h"
#include "../audio/I2sOut.h"
#include "../audio/SfzStore.h"
#include "../audio/SfzStream.h"
#include "../audio/Effects.h"       // the effects of the card (§210)
#include "../audio/Instruments.h"   // its instrument modules (§378)
#include "../audio/LiveChain.h"     // a live chain that waits for its externals (§467)
#include "../audio/modules/Module.h" // the modules this firmware carries (§284)
#include "../audio/modules/External.h" // externals (§395-397)
#include "../audio/ProcessCosts.h"  // what each process costs on this card (§231)
#include "../midi/MidiRouter.h"
#include "../midi/DinMidi.h"
#include "../audio/AudioIn.h"
#include "../audio/TestLane.h"
#include "../hardware/Board.h"
#include "../hardware/CvIo.h"
#include "../midi/CcMap.h"
#include "../osc/OscMap.h"
#include "../mapping/MappingEngine.h"
#include "../mapping/VocabulaireEmbarque.h"
#include "../mapping/ScriptStore.h"
#include "../config/StorageIndex.h"
#include "../mapping/CueStore.h"
#include "../mapping/CompoStore.h"
#include "../mapping/Repertoire.h"
#include "../config/Instrument.h"
#include "../network/FixedIp.h"
#include "../config/Live.h"       // le verrou du jeu : les routes mixtes (§197)

/* LE SUIVI S'ADRESSE A UNE COMPOSITION (CONVERGENCE §9.7, MESURES §186). Un
 * onglet qui ecrit dit laquelle il croit ouverte (`compo=N`) ; si un bouton ou
 * un autre onglet en a ouvert une autre entre-temps, la carte REFUSE — sinon
 * ses modifications iraient dans la nouvelle. Sans `compo` : la composition
 * ouverte (les outils, les bancs). */
static bool compositionAttendue(AsyncWebServerRequest* r) {
    String v;
    if (r->hasParam("compo", true)) v = r->getParam("compo", true)->value();
    else if (r->hasParam("compo"))  v = r->getParam("compo")->value();
    else return true;
    const uint8_t ouverte = Repertoire::numeroOuvert();
    if (v.toInt() == (long)ouverte) return true;
    r->send(409, "application/json",
            "{\"status\":\"error\",\"message\":\"la composition ouverte a change : n°"
            + String((unsigned)ouverte) + "\",\"ouverte\":" + String((unsigned)ouverte) + "}");
    return false;
}
#include "../config/EcrituresDifferees.h"
#include "../audio/SampleStore.h"
#include "../audio/Peaks.h"
#include "../config/SdCard.h"
#include "../diag/JournalAvant.h"
#include "../server/ServerCallbacks.h"   // demandeur, a vide, sante
#include "../server/ServerCore.h"        // serverCore.usbMidi() : le banc MIDI USB
#include "../diag/Chronos.h"             // ou passe le temps de la tache MIDI (§170)
#include <nvs.h>
#include <esp_heap_caps.h>   // le bloc contigu : le reservoir qui predit la panne
#include <memory>          // la carte du tas garde son texte jusqu'au dernier envoi
#include "../audio/InstData.h"   // /api/diag/instdata (§448)
#include <esp_timer.h>

/*
 * API audio — pilotage et MÉTROLOGIE.
 *
 * /api/audio/status est autant un outil de diagnostic qu'un état : il expose le
 * tas interne libre et surtout LE PLUS GROS BLOC CONTIGU, le seul chiffre de
 * la RAM interne qui decide (RESSOURCES_CARTE.md).
 */
/* The keys of a cue sent beside a live chain, as "key=…;": the request's, else the playing cue's. */
static String alsoFromCue(AsyncWebServerRequest* r, std::initializer_list<const char*> wanted) {
  String keys;
  Cues::Cue c;
  bool read = false;
  for (const char* key : wanted) {
    if (r->hasParam(key, true)) {
      keys += String(key) + "=" + r->getParam(key, true)->value() + ";";
      continue;
    }
    if (!read) { read = true; Cues::lire(Cues::indexCourant(), c); }
    const String k = String(key) + "=";
    int at = c.params.indexOf(k);
    while (at > 0 && c.params[at - 1] != ';') at = c.params.indexOf(k, at + 1);
    if (at < 0) continue;
    int end = c.params.indexOf(';', at);
    if (end < 0) end = c.params.length();
    keys += c.params.substring(at, end) + ";";
  }
  return keys;
}

/* `at=` of a dated GO, in local time. `clock=`: the session (hex) of the master that dates; `in=`: how far ahead
 * it was given, µs — what a card that does not follow THAT master goes by (MESURES §528). */
static int64_t datedLocalUs(AsyncWebServerRequest* request) {
    auto text = [&](const char* k) { return request->hasParam(k, true) ? request->getParam(k, true)->value() : String(); };
    const String in = text("in");
    return SharedClock::dueLocalUs(strtoll(text("at").c_str(), nullptr, 10), (uint32_t)strtoul(text("clock").c_str(), nullptr, 16),
                                   in.length() ? strtoll(in.c_str(), nullptr, 10) : -1);
}

void setupAudioAPI(AsyncWebServer& server) {

    server.on("/api/audio/status", HTTP_GET, [](AsyncWebServerRequest *request){
        const AudioEngine::Metriques m = AudioEngine::metriques();
        String json = "{";
        json += "\"started\":"            + String(m.demarre ? "true" : "false") + ",";
        json += "\"heap_free\":"          + String(m.heapLibre) + ",";
        json += "\"heap_largest_block\":" + String(m.heapPlusGrosBloc) + ",";
        json += "\"heap_before_init\":"   + String(m.heapAvantInit) + ",";
        json += "\"heap_after_init\":"    + String(m.heapApresInit) + ",";
        json += "\"psram_free\":"         + String(m.psramLibre) + ",";
        json += "\"sample_rate\":"        + String(m.sampleRateReel) + ",";
        json += "\"blocks\":"             + String(m.blocsRendus) + ",";
        json += "\"underruns\":"          + String(m.sousAlimentations) + ",";
        // dont ceux d'une ecriture flash faite en silence : inaudibles (§156)
        json += "\"underruns_ecritures\":" + String(m.retardsEcritures) + ",";
        // The output's latency (§526): what is open, what the composition asks, and the holes heard.
        json += "\"latency_ms\":" + String(I2sOut::latencyMs()) + ",\"latency_wanted\":" + String(AudioEngine::latencyWanted())
              + ",\"starved\":" + String(AudioEngine::starved()) + ",";
        // Les notes que la file vers le son n'a pas prises : 0 attendu (§170).
        json += "\"notes_perdues\":"     + String(AudioEngine::notesPerdues()) + ",";
        // The cross-fades the guard of core 1 shortened: two cues that cost too much together (§505).
        json += "\"fades_shortened\":"   + String(AudioEngine::fadesShortened()) + ",";
        json += "\"engine\":"             + String(m.moteur) + ",";
        json += "\"cycles_per_sample\":"  + String(m.cyclesParEch) + ",";
        // 5000 cycles/echantillon disponibles a 240 MHz et 48 kHz (MESURES.md).
        json += "\"load_percent\":" + String(m.cyclesParEch * 100.0f / 5000.0f, 1) + ",";
        json += "\"heap_min_ever\":"      + String(m.heapMiniJamais) + ",";
        json += "\"reset_reason\":\""      + String(m.causeResetTexte) + "\",";
        /* QUI a demande ce redemarrage — vide s'il n'a ete demande par personne
         * (coupure de courant, panique, chien de garde). Et s'il est a vide. */
        {
            String par = nidmi_redemarrageDemandePar();
            par.replace("\\", "\\\\"); par.replace("\"", "\\\"");
            json += "\"redemarrage_demande_par\":\"" + par + "\",";
            json += "\"demarre_a_vide\":" + String(nidmi_demarreAVide() ? "true" : "false") + ",";
        }
        /* LA VIE PRECEDENTE, en quelques chiffres (§162-163) : combien de temps
         * elle a dure, combien de decrochages on y a entendus, combien de lignes
         * de rapport (bloc lent, lien mort), et si une panique l'a terminee. Le
         * detail : /api/diag/avant.
         * null apres une mise sous tension : rien n'a ete garde. */
        if (JournalAvant::disponible()) {
            const JournalAvant::Resume r = JournalAvant::resume();
            JournalAvant::PaniqueAvant pq;
            json += "\"avant\":{\"duree_ms\":" + String(r.dureeMs) + ",\"underruns\":" + String(r.entendus())
                  + ",\"lignes_rapport\":" + String(JournalAvant::nbLignesRapport())
                  + ",\"panique\":" + (JournalAvant::panique(pq) ? "true" : "false") + "},";
        } else {
            json += "\"avant\":null,";
        }
        /* Marges de PILE, en octets. Celle de la tache MIDI est relevee par
         * elle-meme ; celle-ci est mesuree ici meme, donc c'est celle du
         * serveur web. Les deux portent les tableaux de sortie du moteur. */
        extern uint32_t g_margePileMidi;
        json += "\"stack_midi_libre\":"   + String(g_margePileMidi) + ",";
        json += "\"stack_web_libre\":"    +
                String((uint32_t)uxTaskGetStackHighWaterMark(nullptr) * sizeof(StackType_t)) + ",";
        /* And the loop's (loopTask: the sequencer applies the cues there, 8 KB) — the least it ever had free
         * since boot. Two panics came from it overflowing (MESURES §448, §451). */
        {
            TaskHandle_t loop = xTaskGetHandle("loopTask");
            json += "\"stack_loop_libre\":" +
                    String(loop ? (uint32_t)uxTaskGetStackHighWaterMark(loop) * sizeof(StackType_t) : 0u) + ",";
        }
        // Garde-fou du chargement au boot : combien de démarrages consécutifs
        // sans que l'interface ait pu être servie, et si le chargement est coupé.
        json += "\"plantages_consecutifs\":" + String(m.bootEssais) + ",";
        json += "\"boot_disabled\":"     + String(m.bootCoupe ? "true" : "false") + ",";
        json += "\"gated\":"             + String(m.silence ? "true" : "false") + ",";
        // Le verrou du jeu (§197) : la page de secours le dit, et les bancs le lisent.
        json += "\"verrouillee\":"       + String(Live::verrouille() ? "true" : "false") + ",";
        json += "\"niveau\":"            + String(m.niveau) + ",";
        json += "\"derniere_note\":"     + String(m.derniereNote) + ",";
        /* LES MOTEURS QUE CETTE IMAGE JOUE (CONVERGENCE §9.7, MESURES §190) : un
         * fichier de composition les compare aux siens avant d'arriver. Dits par
         * la carte, pas devines par l'app. Its modules, instruments and effects, are said by
         * /api/audio/modules; Plaits is one of them, an external (§414). */
        json += String("\"moteurs\":[\"play-sf\",\"play-list\",\"play-sfz\",\"midi-script\"],");
        /* LES PLAY LIST ARMEES (§196) : le clip que chacune joue — 0 aucun — et
         * son nombre de clips. L'app l'apprend par l'annonce NIDMI_LISTE ; ceci
         * pour les bancs et pour qui arrive. */
        {
            uint32_t blocs[AudioEngine::LISTES_MAX];
            uint8_t clips[AudioEngine::LISTES_MAX], nombres[AudioEngine::LISTES_MAX];
            const int n = AudioEngine::etatListes(blocs, clips, nombres, AudioEngine::LISTES_MAX);
            json += "\"listes\":[";
            for (int i = 0; i < n; i++) {
                json += String(i ? "," : "") + "{\"bloc\":" + String(blocs[i]) + ",\"clip\":"
                      + String(clips[i]) + ",\"n\":" + String(nombres[i]);
                /* Its streamed clips: how many, how many have their head, how many never will. */
                uint8_t st, rd, wo;
                if (AudioEngine::headsState(blocs[i], st, rd, wo) && st)
                    json += ",\"heads\":{\"streamed\":" + String(st) + ",\"ready\":" + String(rd)
                          + ",\"without\":" + String(wo) + "}";
                json += "}";
            }
            json += "],";
        }
        json += "\"sampler_oncue\":" + String(AudioEngine::declenchementSurCue() ? "true" : "false") + ",";
        json += "\"sampler_poly\":" + String(AudioEngine::keyboardPoly()) + ",";   // §219
        /* L'INSTRUMENT SFZ (§207) : ce qui joue — chemin, regions, samples,
           PCM tenu en PSRAM, voix actives — et le DERNIER REFUS, pour que
           l'app le dise AVANT le concert. gen bouge a chaque changement. */
        /* THE CUE THAT PLAYS (§212): its effects, its instruments, its kits (the first under `sfz`,
           whose `voix` counts every engine's; the second under `sfz2`, §234) — and the two
           slots, with what each one plays (`slots`, `current`, `leaving`). */
        const uint8_t ici = (AudioEngine::slotCourant() >= 0) ? (uint8_t)AudioEngine::slotCourant() : 0;
        const uint8_t kitIci = (AudioEngine::kitDuSlot(ici) >= 0) ? (uint8_t)AudioEngine::kitDuSlot(ici) : 0;
        json += "\"fx\":" + Effects::status(ici) + ",";
        json += "\"inst\":" + Instruments::status(ici) + ",";
        json += "\"slots\":" + AudioEngine::etatSlots() + ",";
        json += "\"sfz\":{";
        json += "\"chemin\":\"" + SfzStore::echapper(SfzStore::chemin(kitIci)) + "\",";
        json += "\"demande\":\"" + SfzStore::echapper(SfzStore::demande(kitIci)) + "\",";
        json += "\"chargement\":" + String(SfzStore::chargement() ? "true" : "false") + ",";
        json += "\"en_memoire\":" + String(SfzStore::enMemoire()) + ",";
        json += "\"bloc\":" + String((unsigned)SfzStore::blocId(kitIci)) + ",";
        json += "\"gain\":" + String(SfzStore::gainCible(kitIci), 3) + ",";
        json += "\"regions\":" + String(SfzStore::regions(kitIci)) + ",";
        json += "\"samples\":" + String(SfzStore::samples(kitIci)) + ",";
        json += "\"octets\":" + String((unsigned)SfzStore::octets()) + ",";
        int voixKits = 0;                                  // every engine's (§234: two kits a cue, two cues)
        for (uint8_t m = 0; m < SfzStore::MOTEURS; m++) voixKits += SfzStore::voixActives(m);
        json += "\"voix\":" + String(voixKits) + ",";
        json += "\"voices_max\":" + String(SfzStore::maxVoices(kitIci)) + ",";   // §220, 0 = all
        json += "\"gen\":" + String((unsigned)SfzStore::generation()) + ",";
        json += "\"arme\":" + String(SfzStore::notesArmees(kitIci) ? "true" : "false") + ",";
        json += "\"notes\":" + String((unsigned)SfzStore::notesRecues()) + ",";
        json += "\"blocs\":" + String((unsigned)SfzStore::blocsRendus()) + ",";
        json += "\"evenements\":" + String((unsigned)SfzStore::evenementsVus()) + ",";
        json += "\"moteur\":" + String(AudioEngine::moteurActif()) + ",";
        json += "\"inst\":" + String(SfzStore::moteurInstValide(kitIci) ? "true" : "false") + ",";
        json += "\"region0\":" + SfzStore::regionPremiere(kitIci) + ",";
        json += "\"refusal\":" + SfzStore::refusalJson() + ",";
        json += "\"stream\":" + SfzStream::diagnostics() + ",";
        json += "\"erreur\":\"" + SfzStore::echapper(SfzStore::erreur()) + "\"},";
        /* ITS SECOND KIT (§234), or null: what is the engine's own — its "voix" are its own. */
        const int8_t kit2Ici = AudioEngine::kitDuSlot(ici, 1);
        if (kit2Ici < 0) json += "\"sfz2\":null,";
        else {
            const uint8_t m = (uint8_t)kit2Ici;
            json += "\"sfz2\":{\"chemin\":\"" + SfzStore::echapper(SfzStore::chemin(m)) + "\",";
            json += "\"demande\":\"" + SfzStore::echapper(SfzStore::demande(m)) + "\",";
            json += "\"bloc\":" + String((unsigned)SfzStore::blocId(m)) + ",";
            json += "\"gain\":" + String(SfzStore::gainCible(m), 3) + ",";
            json += "\"regions\":" + String(SfzStore::regions(m)) + ",";
            json += "\"samples\":" + String(SfzStore::samples(m)) + ",";
            json += "\"voix\":" + String(SfzStore::voixActives(m)) + ",";
            json += "\"voices_max\":" + String(SfzStore::maxVoices(m)) + ",";
            json += "\"arme\":" + String(SfzStore::notesArmees(m) ? "true" : "false") + "},";
        }
        json.remove(json.length() - 1);   // the last field's comma
        json += "}";
        request->send(200, "application/json", json);
    });

    /* Bip de test — la preuve la plus courte que la chaîne I2S marche.
     * POST /api/audio/test  (freq=440&ms=500)  ou  (note=60&ms=500) */
    server.on("/api/audio/test", HTTP_POST, [](AsyncWebServerRequest *request){
        uint32_t ms = 500;
        if (request->hasParam("ms", true)) ms = request->getParam("ms", true)->value().toInt();
        if (ms == 0 || ms > 5000) ms = 500;

        if (request->hasParam("note", true)) {
            const int n = request->getParam("note", true)->value().toInt();
            AudioEngine::noteOn(0, (uint8_t)constrain(n, 0, 127), 100);
            request->send(200, "application/json",
                "{\"status\":\"ok\",\"note\":" + String(n) + "}");
            return;
        }
        float hz = 440.0f;
        if (request->hasParam("freq", true)) hz = request->getParam("freq", true)->value().toFloat();
        AudioEngine::testTone(hz, ms);
        request->send(200, "application/json",
            "{\"status\":\"ok\",\"freq\":" + String(hz, 1) + ",\"ms\":" + String(ms) + "}");
    });

    /* THE CAPTURE OF WHAT GOES TO THE DAC (§210, diagnostics): `?ms=N` arms N ms
     * (at most 10 s, PSRAM) from the next block; then, without `ms`, the WAV once
     * filled (stereo, 16 bits, the card's rate) — or its state as JSON. To compare
     * with the file the card plays: what the card SENDS, not what one hears. Arming
     * is refused under the live lock. */
    server.on("/api/diag/capture", HTTP_GET, [](AsyncWebServerRequest *request){
        if (request->hasParam("ms")) {
            if (Live::refuse(request, "capture refusee : la carte est verrouillee (en jeu)")) return;
            const uint32_t ms = (uint32_t)constrain(request->getParam("ms")->value().toInt(), 10, 10000);
            const uint32_t frames = ms * AudioEngine::SAMPLE_RATE / 1000;
            const bool ok = AudioEngine::armerCapture(frames);
            request->send(ok ? 200 : 507, "application/json",
                          String("{\"armed\":") + (ok ? "true" : "false") + ",\"frames\":" + frames + "}");
            return;
        }
        const int16_t* data; uint32_t frames; bool finie;
        if (!AudioEngine::capture(data, frames, finie) || !finie) {
            request->send(200, "application/json",
                          String("{\"finished\":false,\"frames\":") + frames + "}");
            return;
        }
        const uint32_t octets = frames * 4;
        uint8_t* entete = (uint8_t*)malloc(44);
        if (!entete) { request->send(507, "application/json", "{\"erreur\":\"memoire\"}"); return; }
        auto le32 = [&](int at, uint32_t v) { for (int i = 0; i < 4; i++) entete[at + i] = (uint8_t)(v >> (8 * i)); };
        auto le16 = [&](int at, uint16_t v) { entete[at] = (uint8_t)v; entete[at + 1] = (uint8_t)(v >> 8); };
        memcpy(entete, "RIFF", 4); le32(4, 36 + octets); memcpy(entete + 8, "WAVEfmt ", 8);
        le32(16, 16); le16(20, 1); le16(22, 2); le32(24, AudioEngine::SAMPLE_RATE);
        le32(28, AudioEngine::SAMPLE_RATE * 4); le16(32, 4); le16(34, 16);
        memcpy(entete + 36, "data", 4); le32(40, octets);
        AsyncWebServerResponse* r = request->beginResponse("audio/wav", 44 + octets,
            [entete, data, octets](uint8_t* out, size_t maxLen, size_t index) -> size_t {
                size_t n = 0;
                if (index < 44) { n = (44 - index < maxLen) ? 44 - index : maxLen; memcpy(out, entete + index, n); }
                if (n < maxLen && index + n >= 44) {
                    const size_t at = index + n - 44, k = (octets - at < maxLen - n) ? octets - at : maxLen - n;
                    memcpy(out + n, (const uint8_t*)data + at, k);
                    n += k;
                }
                return n;
            });
        r->addHeader("Cache-Control", "no-store");
        request->onDisconnect([entete]() { free(entete); });
        request->send(r);
    });

    /* WHAT EACH PROCESS COSTS ON THIS CARD (§231): measured while it plays, kept across
     * restarts — cycles per sample of its core, per effect or per voice, the mean and the 99th
     * percentile; `measures` 0: not measured yet. The inspector reads it when its process menu
     * opens — a gesture, never polled. */
    server.on("/api/audio/costs", HTTP_GET, [](AsyncWebServerRequest *request){
        request->send(200, "application/json", ProcessCosts::json());
    });

    /* THE MODULES THIS FIRMWARE CARRIES (§284): each one's module.json, as the registry was
     * generated from the recipe of the build — the app draws its menus, faceplates, CC prefixes
     * and cue keys from it; a module the image does not carry does not exist in the app. Read
     * once when the app starts; a constant of the flash, never walked. SIGNED (ETag, MESURES §511): 150 KB
     * with the externals — a browser, or the Dispositif's relay, that holds it already gets a 304. */
    server.on("/api/audio/modules", HTTP_GET, [](AsyncWebServerRequest *request){
        const String tag = Modules::signature();              // before the text: a change in between is seen next time
        AsyncWebServerResponse* rep = request->header("If-None-Match") == tag
            ? request->beginResponse(304) : request->beginResponse(200, "application/json", Modules::json());
        rep->addHeader("ETag", tag);
        rep->addHeader("Cache-Control", "no-cache");          // kept, asked again each time
        request->send(rep);
    });

    /* WHAT EACH BLOCK HOLDS IN MEMORY (§235), for the blocks of the grid: each sound in PSRAM
     * (a streamed one holds 0: its clips' heads are counted apart, `heads`), each kit held, what
     * one effect and one instrument voice hold once allocated. The app reads it when it connects and
     * when NIDMI_MEM changes — never polled. Single words of the stores: nothing walked on the SD. */
    server.on("/api/audio/memory", HTTP_GET, [](AsyncWebServerRequest *request){
        String j = String("{\"sounds\":") + SampleStore::memoryJson() + ",\"kits\":" + SfzStore::memoryJson()
                 + ",\"effects\":{";
        bool first = true;
        for (uint8_t i = 0; i < Modules::FX_KINDS; i++)          // the modules it carries (§284), loaded ones too (§397)
            if (const Modules::Module* m = Modules::fxAt(i)) {
                j += String(first ? "" : ",") + "\"" + m->id + "\":" + String((unsigned)m->bytes);
                first = false;
            }
        j += "},\"instruments\":{";                                // one voice of each (§378)
        first = true;
        for (uint8_t i = 0; i < Modules::INST_KINDS; i++)
            if (const Modules::Module* m = Modules::instAt(i)) {
                j += String(first ? "" : ",") + "\"" + m->id + "\":" + String((unsigned)m->bytes);
                first = false;
            }
        j += String("},\"heads\":") + String((unsigned)SdStream::headsBytes()) + "}";
        request->send(200, "application/json", j);
    });

    /* THE EFFECTS, LIVE (§210, §230): the chain of the cue that plays, whole — the cue's keys
     * `fx` (the effects in signal order, each with its block, its group and its settings) and
     * `fxmix` (the MIX zone's group); `fx` empty: none. An effect that stays the same block keeps
     * its state. A game gesture: allowed under the live lock. GET: their state. */
    /* The cue that plays (§212): its effects — or those of the slot `?slot=N`. */
    server.on("/api/audio/fx", HTTP_GET, [](AsyncWebServerRequest *request){
        const int8_t sc = AudioEngine::slotCourant();
        uint8_t ici = (sc >= 0) ? (uint8_t)sc : 0;
        if (request->hasParam("slot")) ici = (uint8_t)constrain(request->getParam("slot")->value().toInt(), 0, AudioEngine::CUE_SLOTS - 1);
        request->send(200, "application/json", Effects::status(ici));
    });
    server.on("/api/audio/fx", HTTP_POST, [](AsyncWebServerRequest *request){
        if (!request->hasParam("fx", true)) {
            request->send(400, "application/json", "{\"status\":\"error\",\"message\":\"fx manquant : la chaine entiere de la cue\"}");
            return;
        }
        String keys = "fx=" + request->getParam("fx", true)->value() + ";";
        if (request->hasParam("fxmix", true)) keys += "fxmix=" + request->getParam("fxmix", true)->value() + ";";
        /* THE SNAPSHOT FIELDS of the effects, sent with them; unsaid, the playing cue's: the chain is rebuilt from these keys. */
        keys += alsoFromCue(request, {"snapshotField"});
        String reason;
        const int8_t sc = AudioEngine::slotCourant();
        const uint8_t ici = (sc >= 0) ? (uint8_t)sc : 0;
        /* An external no cue names yet is loaded first; the chain waits for it (§467). */
        const LiveChain::Result r = LiveChain::submit(LiveChain::FX, keys, reason);
        if (r == LiveChain::PENDING) {
            request->send(202, "application/json", "{\"status\":\"pending\",\"message\":\"externals en chargement : la chaine suivra\"}");
            return;
        }
        if (r == LiveChain::REFUSED) {   // the others run: the chain says which
            request->send(422,"application/json", "{\"status\":\"error\",\"message\":\"" + reason + "\"}");
            return;
        }
        request->send(200, "application/json", Effects::status(ici));
    });

    /* THE INSTRUMENT MODULES, LIVE (§378): those of the cue that plays, whole — the cue's key `inst`
     * (each with its block, group, channel, voices, gain and settings); empty: none. One that stays the
     * same block keeps its ringing voices. A game gesture (Live.cpp). GET: their state. */
    server.on("/api/audio/inst", HTTP_GET, [](AsyncWebServerRequest *request){
        const int8_t sc = AudioEngine::slotCourant();
        uint8_t ici = (sc >= 0) ? (uint8_t)sc : 0;
        if (request->hasParam("slot")) ici = (uint8_t)constrain(request->getParam("slot")->value().toInt(), 0, AudioEngine::CUE_SLOTS - 1);
        request->send(200, "application/json", Instruments::status(ici));
    });
    server.on("/api/audio/inst", HTTP_POST, [](AsyncWebServerRequest *request){
        if (!request->hasParam("inst", true)) {
            request->send(400, "application/json", "{\"status\":\"error\",\"message\":\"inst manquant : les instruments entiers de la cue\"}");
            return;
        }
        String keys = "inst=" + request->getParam("inst", true)->value() + ";";
        /* WHAT THE MODULES READ (§448, §452) and THE SNAPSHOT FIELDS of the blocks: sent with the instruments. Without one, the
         * playing cue's — the instruments are rebuilt from these keys, and a dial turned by a sender that omits it
         * took the mold's model away: silence at the first turn. */
        keys += alsoFromCue(request, {"instdata", "snapshotField", "constellation"});
        String reason;
        const int8_t sc = AudioEngine::slotCourant();
        const uint8_t ici = (sc >= 0) ? (uint8_t)sc : 0;
        /* An external no cue names yet is loaded first; the instruments wait for it (§467). */
        const LiveChain::Result r = LiveChain::submit(LiveChain::INST, keys, reason);
        if (r == LiveChain::PENDING) {
            request->send(202, "application/json", "{\"status\":\"pending\",\"message\":\"externals en chargement : les instruments suivront\"}");
            return;
        }
        if (r == LiveChain::REFUSED) {
            request->send(422, "application/json", "{\"status\":\"error\",\"message\":\"" + reason + "\"}");
            return;
        }
        request->send(200, "application/json", Instruments::status(ici));
    });

    /* THE POLYPHONY OF A BLOCK and the output VOLUME, live — the charge of a CUE, short and rare, so
     * in the class of requests that do not dig the heap (MESURES §10). Both are game gestures.
     * `voices` with its `bloc` (§220): the play-sf keyboard or the SFZ kit of the cue that plays,
     * whichever is that block's. Plaits is an external module (§414): its params go by
     * /api/audio/inst like any instrument's. */
    server.on("/api/audio/params", HTTP_POST, [](AsyncWebServerRequest *request){
        if (request->hasParam("voices", true) && request->hasParam("bloc", true))
            Cues::setBlockVoices((uint32_t)request->getParam("bloc", true)->value().toInt(),
                                 request->getParam("voices", true)->value().toInt());
        if (request->hasParam("volume", true))
            AudioEngine::setVolume(request->getParam("volume", true)->value().toFloat());
        request->send(200, "application/json",
            "{\"status\":\"ok\",\"volume\":" + String(AudioEngine::volume(), 3) + "}");
    });

    /* ── Échantillons ────────────────────────────────────────────────────
     * La partition de fichiers (« mapfs », 1 Mo, aujourd'hui `storage`) était
     * partitionnée mais jamais montée — §12.5 de CONVERGENCE_NIDMI.md. Elle
     * sert enfin. Le fichier persiste en flash ; la
     * lecture se fait depuis la PSRAM, inutilisée jusqu'ici (8,37 Mo) pendant
     * que le tas interne se bat pour 13 ko. */

    server.on("/api/audio/samples", HTTP_GET, [](AsyncWebServerRequest *request){
        /* From storage's index (§241); right after a boot, its first walk may still run. */
        if (!StorageIndex::waitReady(3000)) {
            request->send(503, "application/json", "{\"erreur\":\"la carte range encore la liste de ses fichiers : quelques secondes apres le demarrage\"}");
            return;
        }
        String json = "{\"mounted\":" + String(SampleStore::monter() ? "true" : "false");
        json += ",\"total\":"  + String(SampleStore::espaceTotal());
        json += ",\"used\":"   + String(SampleStore::espaceUtilise());
        json += ",\"loaded\":\"" + String(AudioEngine::samplerNom()) + "\"";
        json += ",\"psram_bytes\":" + String(SampleStore::octetsPsram());
        /* THE HEADS BUDGET: what the app adds the streamed sounds' `head_bytes` up against. */
        json += ",\"heads_budget_bytes\":" + String((unsigned)SdStream::HEADS_BUDGET_BYTES);
        json += ",\"heads_anticipated_bytes\":" + String((unsigned)SdStream::ANTICIPATED_BUDGET_BYTES);
        json += ",\"files\":" + SampleStore::listerJson() + "}";
        request->send(200, "application/json", json);
    });

    /* Téléverser et supprimer un son : /api/fichier (FichiersAPI.cpp, §179) —
     * la carte y range chaque fichier selon son genre, et l'explorateur du
     * panneau Carte s'en sert. */

    /* ── PLAY LIST (MESURES §196) ──────────────────────────────────────────
     * L'ECOUTE D'UN CLIP depuis l'inspecteur : `bloc`, `clip` (0 arrete). Par
     * la file de la tache audio, comme une note. 404 : pas de liste armee
     * pour ce bloc, ou ce clip ne se joue pas (sans son).
     * AVANT « /api/audio/liste » : le prefixe l'avalerait. */
    server.on("/api/audio/liste/jouer", HTTP_POST, [](AsyncWebServerRequest *request){
        const uint32_t bloc = request->hasParam("bloc", true)
                            ? (uint32_t)request->getParam("bloc", true)->value().toInt() : 0;
        const int clip = request->hasParam("clip", true)
                       ? request->getParam("clip", true)->value().toInt() : 0;
        if (!AudioEngine::jouerClip(bloc, (uint8_t)constrain(clip, 0, 255))) {
            request->send(404, "application/json",
                "{\"status\":\"error\",\"message\":\"pas de liste armee pour ce bloc, "
                "ou ce clip ne se joue pas\"}");
            return;
        }
        request->send(200, "application/json",
            "{\"status\":\"ok\",\"bloc\":" + String(bloc) + ",\"clip\":" + String(clip) + "}");
    });

    /* LA LISTE D'UN BLOC, TOUT DE SUITE — le chemin VIVANT de l'inspecteur :
     * les cles d'une cue (liste, lbloc, lnote, lsuite, lgain, ldebut, lfin,
     * lboucle) pour UNE liste. Elle remplace celle du meme bloc, ou s'ajoute,
     * et s'arme pour les notes ; sans aucun son, elle se retire. Le lecteur
     * s'arme s'il ne l'est pas. Rend le nombre de clips et les sons que la
     * carte n'a pas. Rien ne s'ecrit en flash : la liste de cues, tenue a jour
     * par le suivi, la redira a la prochaine arrivee sur la cue. */
    server.on("/api/audio/liste", HTTP_POST, [](AsyncWebServerRequest *request){
        static const char* const CLES[] = { "liste", "lbloc", "lnote", "lsuite",
                                            "lgain", "ldebut", "lfin", "lboucle", "lpreload" };
        String params;
        for (const char* cle : CLES)
            if (request->hasParam(cle, true))
                params += String(params.length() ? ";" : "") + cle + "="
                        + request->getParam(cle, true)->value();
        if (!AudioEngine::samplerActif()) {
            String raison;
            if (!AudioEngine::setSampler("", raison)) {
                request->send(409, "application/json",
                    "{\"status\":\"error\",\"message\":\"" + raison + "\"}");
                return;
            }
        }
        String absents;
        uint32_t bloc = 0;
        uint8_t streamedClips = 0, clipsWithoutHead = 0;
        const int n = AudioEngine::poserListe(params, absents, bloc, &streamedClips, &clipsWithoutHead);
        if (n < 0) {
            request->send(bloc ? 507 : 400, "application/json", bloc
                ? "{\"status\":\"error\",\"message\":\"plus de place : "
                  + String(AudioEngine::LISTES_MAX) + " play list armees au plus\"}"
                : String("{\"status\":\"error\",\"message\":\"lbloc requis\"}"));
            return;
        }
        /* `clips_without_head`: the streamed clips that will NEVER get a head — the board's
         * head budget is full: they will not play. The app says so (playlist inspector). */
        String json = "{\"status\":\"ok\",\"bloc\":" + String(bloc) + ",\"clips\":" + String(n)
                    + ",\"streamed_clips\":" + String(streamedClips) + ",\"clips_without_head\":" + String(clipsWithoutHead)
                    + ",\"absents\":[";
        for (int i = 0, debut = 0; debut < (int)absents.length(); i++) {
            int fin = absents.indexOf(',', debut); if (fin < 0) fin = absents.length();
            json += String(i ? "," : "") + "\"" + absents.substring(debut, fin) + "\"";
            debut = fin + 1;
        }
        json += "]}";
        request->send(200, "application/json", json);
    });

    /* L'INSTRUMENT SFZ, TOUT DE SUITE — le chemin VIVANT de l'inspecteur :
     * sfz=kit-test/kit.sfz le demande (lecture SD) et l'arme pour les notes ;
     * vide, il le tait. La route REND LA MAIN AU PLUS VITE : la lecture de la SD
     * est le travail de la tache sd-card (async_tcp a un chien de garde de 5 s,
     * un kit prend ~1 s par Mo). Le resultat se lit dans /api/audio/status (sfz :
     * chargement, chemin, erreur) et s'annonce (NIDMI_SFZ:charge|pret|refus).
     * Seul un chemin impossible a essayer est refuse ici (422). Le lecteur
     * s'arme s'il ne l'est pas. Rien ne s'ecrit en flash — la liste de cues,
     * tenue a jour par le suivi, la redira a la prochaine arrivee sur la cue. */
    server.on("/api/audio/sfz", HTTP_POST, [](AsyncWebServerRequest *request){
        const String chemin = request->hasParam("sfz", true)
                            ? request->getParam("sfz", true)->value() : String("");
        /* `listen=1`: the kit editor plays it even when the transport is stopped (§490); `listen=0`: it
         * closed. Preparation: not in the live lock, where only the kit itself is a gesture. */
        const bool listen = request->hasParam("listen", true) && request->getParam("listen", true)->value() == "1";
        if (request->hasParam("listen", true)) {
            AudioEngine::listenToKit(listen && !Live::verrouille());
            if (!listen) { request->send(200, "application/json", "{\"status\":\"ok\"}"); return; }
        }
        if (!AudioEngine::samplerActif()) {
            String raison;
            if (!AudioEngine::setSampler("", raison)) {
                request->send(409, "application/json",
                    "{\"status\":\"error\",\"message\":\"" + SfzStore::echapper(raison) + "\"}");
                return;
            }
        }
        /* The engine of the cue that plays (§212): the one of its kits that `bloc` plays (§234: two),
         * else a kit of its own it does not play yet, else its first; without `bloc`, its first. A
         * kit it does not hold yet takes an engine no slot holds. */
        const int8_t sc = AudioEngine::slotCourant();
        const uint8_t ici = (sc >= 0) ? (uint8_t)sc : 0;
        const uint32_t blocDemande = request->hasParam("bloc", true)
                                   ? (uint32_t)request->getParam("bloc", true)->value().toInt() : 0;
        uint8_t i = 0;
        if (blocDemande) {
            int8_t sien = -1, libre = -1;
            for (uint8_t j = 0; j < AudioEngine::KITS_PER_SLOT; j++) {
                const int8_t m = AudioEngine::kitDuSlot(ici, j);
                if (m >= 0 && sien < 0 && SfzStore::blocId((uint8_t)m) == blocDemande) sien = (int8_t)j;
                if (m < 0 && libre < 0) libre = (int8_t)j;
            }
            i = (uint8_t)(sien >= 0 ? sien : (libre >= 0 ? libre : 0));
        }
        int8_t k = AudioEngine::kitDuSlot(ici, i);
        if (k < 0) {
            k = AudioEngine::moteurKitLibre();
            if (k < 0) {
                request->send(409, "application/json", "{\"status\":\"error\",\"message\":\"aucun moteur SFZ libre\"}");
                return;
            }
            AudioEngine::fixerKitSlot(ici, i, k);
        }
        /* Le bloc de l'app qui demande le kit, et son gain (faders compris) : la route vivante
         * du fader le retrouvera par cet identifiant, comme pour un son. */
        if (request->hasParam("bloc", true))
            SfzStore::fixerBloc((uint8_t)k, (uint32_t)request->getParam("bloc", true)->value().toInt(),
                                request->hasParam("gain", true)
                                    ? request->getParam("gain", true)->value().toFloat() : 1.0f);
        String raison;
        /* `fit`: what may be made of it if it does not fit — "mono", "kit" (as its .sfz says), "" nothing; absent
         * (or unknown): as the cues say. */
        const String fitName = request->hasParam("fit", true) ? request->getParam("fit", true)->value() : String("?");
        const int8_t fit = SfzStore::formNamed(fitName.c_str(), fitName.length());
        if (!SfzStore::proposer((uint8_t)k, chemin.c_str(), raison, fit)) {
            request->send(422, "application/json",
                "{\"status\":\"error\",\"message\":\"" + SfzStore::echapper(raison) + "\"}");
            return;
        }
        request->send(200, "application/json",
            "{\"status\":\"ok\",\"chemin\":\"" + SfzStore::echapper(chemin) + "\",\"chargement\":"
            + String(SfzStore::chargement() ? "true" : "false") + "}");
    });

    /* DECLENCHER L'ECHANTILLON MAINTENANT — le chemin VIVANT.
     * Cote navigateur, `play-sf` demarre son BufferSource au chargement de la
     * case ; poser un son dans l'inspecteur doit donc s'entendre tout de suite,
     * sans attendre un changement de cue. `loop` et `oncue` accompagnent le
     * declenchement : c'est le meme etat que la cue installerait. */
    /* THE FILE BROWSER'S PREVIEW (MESURES §251-252): `name=` plays that sound of the board, whole,
     * on the LISTENING PATH — a voice outside both cue slots, mixed after the STOP gate: stopped or
     * during a cue, neither the keyboard, a cue, its effects nor the general STOP touch it (Gaël:
     * each player has its own stop); a long SD sound is streamed. `stop=1` silences it.
     * Preparation, not playing: refused under the live lock (not a GESTE), it would sound in the
     * hall. `start_ms=`: from that point of the sound (a click in the waveform, §253).
     * `duration_ms`: how long the whole sound lasts, for the app's playhead. */
    server.on("/api/audio/preview", HTTP_POST, [](AsyncWebServerRequest *request){
        if (request->hasParam("stop", true)) {
            AudioEngine::stopPreview();
            request->send(200, "application/json", "{\"status\":\"ok\"}");
            return;
        }
        if (!request->hasParam("name", true)) {
            request->send(400, "application/json", "{\"status\":\"error\",\"message\":\"parametre name requis\"}");
            return;
        }
        const String name = request->getParam("name", true)->value();
        const uint32_t startMs = request->hasParam("start_ms", true)
            ? (uint32_t)request->getParam("start_ms", true)->value().toInt() : 0;
        uint32_t ms = 0; String reason;
        if (!AudioEngine::previewSound(name.c_str(), startMs, ms, reason)) {
            request->send(422, "application/json",
                "{\"status\":\"error\",\"message\":\"" + SfzStore::echapper(reason) + "\"}");
            return;
        }
        request->send(200, "application/json",
            "{\"status\":\"ok\",\"name\":\"" + SfzStore::echapper(name) + "\",\"duration_ms\":" + String(ms) + "}");
    });

    /* A SOUND THE APP SENDS (MESURES §490): its sound editor heard on the card's outputs. The body is the
     * PCM itself, 16 bits little-endian interleaved (application/octet-stream), 2 MB at most, copied to
     * PSRAM as it arrives; `rate=`, `channels=1|2`, `loop=1`, `keep=1` (goes on from where the one before
     * was). `stop=1` silences it. Refused under the live lock (not a GESTE). 413: no room, with `max`. */
    server.on("/api/audio/listen", HTTP_POST,
        [](AsyncWebServerRequest *request){
            auto num = [&](const char* k, long d) { return request->hasParam(k) ? request->getParam(k)->value().toInt() : d; };
            if (num("stop", 0)) {
                AudioEngine::stopListening();
                request->send(200, "application/json", "{\"status\":\"ok\"}");
                return;
            }
            const size_t bytes = request->contentLength();
            const long rate = num("rate", 0), channels = num("channels", 1);
            if (rate < 4000 || rate > 192000 || channels < 1 || channels > 2 || bytes / (2 * channels) < 2) {
                request->send(400, "application/json", "{\"status\":\"error\",\"message\":\"rate, channels (1 ou 2) et du PCM 16 bits requis\"}");
                return;
            }
            AudioEngine::ListenBuffer* buf = (AudioEngine::ListenBuffer*)request->_tempObject;
            if (!buf) {
                const size_t free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM), kept = 256 * 1024;
                const size_t room = free > kept ? free - kept : 0;
                request->send(413, "application/json", "{\"status\":\"error\",\"message\":\"pas la place d'ecouter ce son\",\"max\":"
                    + String((unsigned)(room < AudioEngine::LISTEN_MAX ? room : AudioEngine::LISTEN_MAX)) + "}");
                return;
            }
            request->_tempObject = nullptr;          // the engine's from now on
            buf->rate = (uint32_t)rate; buf->channels = (uint8_t)channels;
            buf->frames = (uint32_t)(bytes / (2 * channels));
            buf->loop = num("loop", 0) != 0; buf->keep = num("keep", 0) != 0;
            const uint32_t ms = (uint32_t)((uint64_t)buf->frames * 1000u / (uint32_t)rate);
            AudioEngine::startListening(buf);
            request->send(200, "application/json", "{\"status\":\"ok\",\"duration_ms\":" + String((unsigned)ms) + "}");
        },
        nullptr,
        [](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total){
            if (index == 0) request->_tempObject = AudioEngine::listenBuffer(total);
            AudioEngine::ListenBuffer* buf = (AudioEngine::ListenBuffer*)request->_tempObject;
            if (buf && index + len <= total) memcpy((uint8_t*)buf->pcm + index, data, len);
        });

    /* THE TEST LANE (MESURES §412, TestLane.h): `module=` one of the firmware's modules (the app offers
     * its generators: test, talk), its settings by their id (`what=1&level=-18`; the others: the
     * module's defaults), `seconds=` (30; 600 at most) — then it stops by itself. `stop=1` stops it.
     * Outside the cues, after the STOP's gate. Preparation: refused under the live lock (not a GESTE).
     * GET: what plays, and for how long still. */
    server.on("/api/audio/test-lane", HTTP_GET, [](AsyncWebServerRequest *request){
        request->send(200, "application/json", TestLane::status());
    });
    server.on("/api/audio/test-lane", HTTP_POST, [](AsyncWebServerRequest *request){
        if (request->hasParam("stop", true)) {
            TestLane::stop();
            request->send(200, "application/json", TestLane::status());
            return;
        }
        if (!request->hasParam("module", true)) {
            request->send(400, "application/json", "{\"status\":\"error\",\"message\":\"parametre module requis\"}");
            return;
        }
        const String id = request->getParam("module", true)->value();
        String settings;                       // by name: an external's are known once it is loaded (§515)
        for (size_t i = 0; i < request->params(); i++) {
            const AsyncWebParameter* p = request->getParam(i);
            if (p->isPost() && p->name() != "module" && p->name() != "seconds" && settings.length() < 1024)
                settings += p->name() + "=" + p->value() + ";";
        }
        const float seconds = request->hasParam("seconds", true)
            ? request->getParam("seconds", true)->value().toFloat() : TestLane::DEFAULT_SECONDS;
        String reason;
        if (!TestLane::start(id.c_str(), settings, seconds, reason)) {
            request->send(422, "application/json",
                "{\"status\":\"error\",\"message\":\"" + SfzStore::echapper(reason) + "\"}");
            return;
        }
        request->send(200, "application/json", TestLane::status());
    });

    /* THE WAVEFORM OF A SOUND (MESURES §253): `name=` — a sound in PSRAM is measured here, at once
     * (a pass over its PCM, no flash read); a sound streamed from the SD is a job of the SD card's
     * task (202 {"job"}), refused under the live lock (the bus is the streams'); `job=` then
     * serves it (200; 409 still reading; 422 failed; 404 another job took the SD). Asked on a
     * gesture — a sound selected in the file browser —, never polled beyond that wait. */
    server.on("/api/audio/peaks", HTTP_GET, [](AsyncWebServerRequest *request){
        static Peaks::Result r;                 // async_tcp serves one request at a time
        auto refuse = [&](int code, const String& why) {
            request->send(code, "application/json", "{\"status\":\"error\",\"message\":\"" + SfzStore::echapper(why) + "\"}");
        };
        if (request->hasParam("job")) {
            String reason, path;
            const uint32_t job = (uint32_t)request->getParam("job")->value().toInt();
            const int code = SdCard::takePeaks(job, r, path, reason);
            if (code != 200) { refuse(code, reason); return; }
            const String name = path.substring(path.lastIndexOf('/') + 1);
            request->send(200, "application/json", Peaks::json(r, name.c_str()));
            return;
        }
        if (!request->hasParam("name")) { refuse(400, "parametre name requis"); return; }
        const String name = request->getParam("name")->value();
        AudioEngine::bringForListening(name.c_str());     // its data in memory, if storage holds it
        const int i = SampleStore::indexDe(name.c_str());
        if (i < 0) {
            const char* why = SampleStore::refusalOf(name.c_str());
            refuse(422, String("« ") + name + " » n'est pas dans la carte" + (why && *why ? String(" : ") + why : String("")));
            return;
        }
        const uint8_t k = (uint8_t)i;
        const uint8_t ch = SampleStore::stereo(k) ? 2 : 1;
        if (SampleStore::isStreamed(k)) {
            if (Live::refuse(request, "forme d'onde d'un son de la SD refusee : la carte est verrouillee (en jeu)")) return;
            uint32_t job = 0; String reason;
            const String path = String(SdCard::FOLDER) + "/" + name;
            if (!SdCard::requestPeaks(path.c_str(), SampleStore::dataOffset(k), (uint32_t)SampleStore::trames(k),
                                      SampleStore::frequence(k), ch, job, reason)) { refuse(409, reason); return; }
            request->send(202, "application/json", "{\"status\":\"ok\",\"job\":" + String((unsigned long)job) + "}");
            return;
        }
        const int16_t* pcm = SampleStore::donnees(k);
        if (!pcm) { refuse(422, "pas jouable maintenant (retire, ou vide)"); return; }
        const uint32_t frames = (uint32_t)SampleStore::trames(k);
        Peaks::begin(r, frames, SampleStore::frequence(k), ch, true);
        Peaks::feed(r, pcm, 0, frames);
        request->send(200, "application/json", Peaks::json(r, name.c_str()));
    });

    server.on("/api/audio/sampler/jouer", HTTP_POST, [](AsyncWebServerRequest *request){
        if (!AudioEngine::samplerActif()) {
            request->send(409, "application/json",
                "{\"status\":\"error\",\"message\":\"aucun echantillon charge\"}");
            return;
        }
        /* `name` DESIGNE LEQUEL. Le lecteur est polyphonique et le magasin tient
         * tous les echantillons : « celui qui est charge » n'existe plus, il
         * faut nommer. Sans nom, on retombe sur celui du clavier. */
        const String nom = request->hasParam("name", true)
                         ? request->getParam("name", true)->value()
                         : String(AudioEngine::samplerNom());
        const bool boucle = request->hasParam("loop", true)
                         && request->getParam("loop", true)->value() != "0";
        const bool surCue = !request->hasParam("oncue", true)
                         || request->getParam("oncue", true)->value() != "0";
        /* LE BLOC ET SON VOLUME (MESURES §165). L'apercu partait a plein, quel
         * que soit le potentiometre, et sans etiquette : le volume ne pouvait
         * ni le doser ni le retrouver ensuite. Absents, c'est l'ancien
         * comportement — plein, sans bloc. */
        const uint32_t bloc = request->hasParam("bloc", true)
                            ? (uint32_t)request->getParam("bloc", true)->value().toInt() : 0;
        const float gain = request->hasParam("gain", true)
                         ? request->getParam("gain", true)->value().toFloat() : 1.0f;
        AudioEngine::fixerDeclenchementSurCue(surCue);
        /* L'apercu vient de designer ce son comme celui du clavier (POST
         * /api/audio/sampler) : le clavier prend aussi son bloc et son volume. */
        AudioEngine::fixerClavier(bloc, gain);
        bool lance = false;
        if (surCue) lance = AudioEngine::startWhenReady(nom.c_str(), boucle, gain, bloc);
        else        AudioEngine::arreterEchantillonNomme(nom.c_str());  // au clavier de jouer
        if (surCue && !lance) {
            request->send(404, "application/json",
                String("{\"status\":\"error\",\"message\":\"echantillon « ")
                + nom + " » absent de la carte\"}");
            return;
        }
        request->send(200, "application/json",
            String("{\"status\":\"ok\",\"name\":\"") + nom
            + "\",\"loop\":" + (boucle ? "true" : "false")
            + ",\"oncue\":" + (surCue ? "true" : "false") + "}");
    });

    /* LE VOLUME D'UN BLOC QUI JOUE (MESURES §165) — le chemin VIVANT du
     * potentiometre Volume et des faders. Le gain d'une voix etait fixe a son
     * declenchement : tourner Volume ne s'entendait qu'a la cue suivante.
     * `bloc=106,215&gain=0.500,1.000` : meme position, et la meme completion
     * que la cue (un seul gain vaut pour tous les blocs). La voix glisse vers
     * son nouveau gain en ~10 ms. Rien ne s'ecrit en flash : la liste de cues,
     * que l'app tient a jour par ailleurs, redira ce gain a la prochaine
     * arrivee sur la cue. Rend le nombre de voix touchees — 0 n'est pas une
     * erreur, le bloc ne joue pas.
     * AVANT "/api/audio/sampler" : ce gestionnaire-la prend aussi tout ce qui
     * commence par son chemin suivi de « / ». */
    server.on("/api/audio/sampler/gain", HTTP_POST, [](AsyncWebServerRequest *request){
        if (!request->hasParam("bloc", true) || !request->hasParam("gain", true)) {
            request->send(400, "application/json",
                "{\"status\":\"error\",\"message\":\"bloc et gain requis\"}");
            return;
        }
        const String blocs = request->getParam("bloc", true)->value();
        const String gains = request->getParam("gain", true)->value();
        int db = 0, dg = 0, voix = 0;
        float g = 1.0f;
        while (db < (int)blocs.length()) {
            int fb = blocs.indexOf(',', db); if (fb < 0) fb = blocs.length();
            if (dg < (int)gains.length()) {
                int fg = gains.indexOf(',', dg); if (fg < 0) fg = gains.length();
                g = gains.substring(dg, fg).toFloat();
                dg = fg + 1;
            }
            voix += AudioEngine::fixerGainBloc((uint32_t)blocs.substring(db, fb).toInt(), g);
            db = fb + 1;
        }
        request->send(200, "application/json",
            "{\"status\":\"ok\",\"voix\":" + String(voix) + "}");
    });

    /* THE PAN OF BLOCKS (MESURES §391): bloc=<id>,<id>…&pan=<p>,<p>… (-1 left, 1 right) — the
     * living path of a block's Pan and its track's, as `pan=` carries them on the cue line. A play
     * gesture, allowed in concert. */
    server.on("/api/audio/pan", HTTP_POST, [](AsyncWebServerRequest *request){
        if (!request->hasParam("bloc", true) || !request->hasParam("pan", true)) {
            request->send(400, "application/json", "{\"status\":\"error\",\"message\":\"bloc et pan requis\"}");
            return;
        }
        const String blocs = request->getParam("bloc", true)->value();
        const String pans = request->getParam("pan", true)->value();
        int db = 0, dp = 0, took = 0;
        float p = 0.0f;
        while (db < (int)blocs.length()) {
            int fb = blocs.indexOf(',', db); if (fb < 0) fb = blocs.length();
            if (dp < (int)pans.length()) {
                int fp = pans.indexOf(',', dp); if (fp < 0) fp = pans.length();
                p = pans.substring(dp, fp).toFloat();
                dp = fp + 1;
            }
            took += AudioEngine::setBlockPan((uint32_t)blocs.substring(db, fb).toInt(), p);
            db = fb + 1;
        }
        request->send(200, "application/json", "{\"status\":\"ok\",\"slots\":" + String(took) + "}");
    });

    /* Choix de l'échantillon à jouer. name vide = on arrête le lecteur.
     * Tout de suite, et rien n'est mémorisé : au démarrage, la carte arme ce
     * que les cues de la composition ouverte emploient (MESURES §187). Un choix
     * humain réarme quand même le garde-fou. */
    server.on("/api/audio/sampler", HTTP_POST, [](AsyncWebServerRequest *request){
        const String nom = request->hasParam("name", true)
                         ? request->getParam("name", true)->value() : String("");
        if (!nom.length()) {
            AudioEngine::arreterSampler();
            AudioEngine::rearmerGardeFou();                  // action humaine
            request->send(200, "application/json", "{\"status\":\"ok\",\"sampler\":\"\"}");
            return;
        }
        String raison;
        if (AudioEngine::setSampler(nom.c_str(), raison)) {
            AudioEngine::rearmerGardeFou();
            request->send(200, "application/json",
                "{\"status\":\"ok\",\"sampler\":\"" + nom + "\"}");
        } else {
            request->send(400, "application/json",
                "{\"status\":\"error\",\"message\":\"" + raison + "\"}");
        }
    });

    /* Extinction — utile quand un noteOn de test reste accroché. */
    /* PLAY : ouvre la porte de silence. Symetrique de /api/audio/stop, et
     * volontairement SANS reallocation — le moteur reste charge, pour que le
     * play suivant reparte instantanement. */
    /* Script .nms applique au MIDI ENTRANT, par la CARTE. Le navigateur ne fait
     * que POUSSER le script — il ne l'execute jamais (regle du headless : tout
     * est fait dans la carte). Corps = le script, vide = passage direct. */
    /* Les scripts .nms vivent dans storage — la partition prevue pour eux
     * (« scripts de mapping », table de partitions). Le moteur de script est le
     * COEUR du boitier : une carte peut n'avoir que des .nms et des cues, sans
     * aucun audio. Ces routes sont donc de l'image de base, pas un accessoire. */
        /* ── CUES SUR LA CARTE ──────────────────────────────────────────────
     * Une carte deployee n'a pas de navigateur pour lui dire quelle cue jouer.
     * Elle tient sa liste (storage:/cues.txt), la parcourt et applique elle-meme
     * ce que chaque cue decrit. L'app devient un outil d'ECRITURE de cette
     * liste, pas un maillon de son execution.
     *
     * ⚠️ ORDRE D'ENREGISTREMENT CRITIQUE. ESPAsyncWebServer fait du PREFIXE,
     * pas de l'exact : un handler "/api/cues" intercepte aussi
     * "/api/cues/play". Enregistre en premier, il a avale les commandes de
     * transport — un POST /api/cues/play a ete traite comme un envoi de liste
     * et a EFFACE les cues. Les routes SPECIFIQUES passent donc d'abord. */
    /* ── UNE INSTRUCTION REND L'ETAT QU'ELLE PRODUIT ──────────────────────
     * L'app applique CETTE reponse, sans attendre l'annonce WebSocket. Sinon
     * le transport dependrait d'une socket : si elle est tombee — et elle
     * tombe, la carte ferme quand son bloc contigu s'effondre — la carte
     * jouerait pendant que l'ecran resterait fige, et « le bouton play ne
     * fonctionne plus ». L'annonce reste utile pour ce que la carte decide
     * SEULE (l'enchainement minute) ; elle n'est plus le seul chemin. */
    server.on("/api/cues/play", HTTP_POST, [](AsyncWebServerRequest *request){
        Cues::demarrer();
        /* « ok » NE DOIT PAS VOULOIR DIRE « j'ai repondu ». La route rendait
         * status ok alors que la lecture n'avait pas demarre — mesure, avec
         * « lecture: false » dans la meme reponse. Un appelant qui lit le statut
         * et pas le detail croyait donc que ca jouait. */
        const bool parti = Cues::enLecture();
        request->send(200, "application/json",
                      String("{\"status\":\"") + (parti ? "ok" : "rien a jouer")
                      + "\",\"index\":" + Cues::indexCourant()
                      + ",\"lecture\":" + String(Cues::enLecture() ? "true" : "false")
                      + ",\"restant\":" + String(Cues::restantSec(), 2)
                      + ",\"pause\":" + String(Cues::enPause() ? "true" : "false")
                      /* `waiting`: the cue a jump waits for, its externals loading (§431) — `index` is still the
                         one that plays; -1 none (MESURES 450) */
                      + ",\"waiting\":" + String(Cues::enAttente()) + Cues::meterJson() + "}");
    });
    /* PAUSE : le TEMPS gele, le SON continue. La porte de silence ne bouge
     * pas — seul l'arret la ferme — donc une note tenue reste tenue.
     * « play » reprend la ou l'on en etait, sans recharger la cue. */
    server.on("/api/cues/pause", HTTP_POST, [](AsyncWebServerRequest *request){
        Cues::pauser();
        request->send(200, "application/json",
                      String("{\"status\":\"ok\",\"index\":") + Cues::indexCourant()
                      + ",\"lecture\":" + String(Cues::enLecture() ? "true" : "false")
                      + ",\"restant\":" + String(Cues::restantSec(), 2)
                      + ",\"pause\":" + String(Cues::enPause() ? "true" : "false")
                      /* `waiting`: the cue a jump waits for, its externals loading (§431) — `index` is still the
                         one that plays; -1 none (MESURES 450) */
                      + ",\"waiting\":" + String(Cues::enAttente()) + Cues::meterJson() + "}");
    });
    server.on("/api/cues/stop", HTTP_POST, [](AsyncWebServerRequest *request){
        Cues::arreter();
        request->send(200, "application/json", String("{\"status\":\"ok\",\"index\":") + Cues::indexCourant()
                      + ",\"lecture\":" + String(Cues::enLecture() ? "true" : "false")
                      + ",\"restant\":" + String(Cues::restantSec(), 2)
                      + ",\"pause\":" + String(Cues::enPause() ? "true" : "false")
                      /* `waiting`: the cue a jump waits for, its externals loading (§431) — `index` is still the
                         one that plays; -1 none (MESURES 450) */
                      + ",\"waiting\":" + String(Cues::enAttente()) + Cues::meterJson() + "}");
    });
    server.on("/api/cues/go", HTTP_POST, [](AsyncWebServerRequest *request){
        /* `at=<µs>`: dated, as goto's (PROPOSITION_HORLOGE.md §6.4). */
        if (request->hasParam("at", true)) {
            Cues::gotoAt(-1, false, datedLocalUs(request));
        }
        else Cues::suivant();
        request->send(200, "application/json", String("{\"status\":\"ok\",\"index\":") + Cues::indexCourant()
                      + ",\"lecture\":" + String(Cues::enLecture() ? "true" : "false")
                      + ",\"restant\":" + String(Cues::restantSec(), 2)
                      + ",\"pause\":" + String(Cues::enPause() ? "true" : "false")
                      /* `waiting`: the cue a jump waits for, its externals loading (§431) — `index` is still the
                         one that plays; -1 none (MESURES 450) */
                      + ",\"waiting\":" + String(Cues::enAttente()) + Cues::meterJson() + "}");
    });
    server.on("/api/cues/goto", HTTP_POST, [](AsyncWebServerRequest *request){
        const int i = request->hasParam("i", true)
                    ? request->getParam("i", true)->value().toInt() : 0;
        /* `bar=1`: a GO by hand, not a jump — held for the barline of a measured cue (§329). */
        const bool held = request->hasParam("bar", true) && request->getParam("bar", true)->value() == "1";
        /* `play=1`: « play cue N », as the Dispositif's GO says it (/cue N). Stopped, the head goes to N
           and PLAY plays it: the cue is applied ONCE. goto then play applied it twice — the second
           moved what the first had started to the other slot, and that was a click at the start
           (Gaël, 29/11). Playing, it is a jump, as goto. */
        const bool play = request->hasParam("play", true) && request->getParam("play", true)->value() == "1";
        bool ok;
        /* `at=<µs>`: the MASTER's time it is to happen at (PROPOSITION_HORLOGE.md §6.4) — every card
           that follows the master does it at the same instant, whatever the network took. A card
           that follows none does it at once. Done by the sequencer's loop, never here. */
        if (request->hasParam("at", true)) {
            ok = Cues::gotoAt(i, play, datedLocalUs(request));
        }
        else if (play && !Cues::enLecture()) { ok = Cues::placeHead(i); if (ok) Cues::demarrer(); }
        else ok = held ? Cues::go(i) : Cues::aller(i);
        request->send(ok ? 200 : 404, "application/json",
                      String("{\"status\":\"") + (ok ? "ok" : "hors liste")
                      + "\",\"index\":" + Cues::indexCourant()
                      + ",\"lecture\":" + String(Cues::enLecture() ? "true" : "false")
                      + ",\"restant\":" + String(Cues::restantSec(), 2)
                      + ",\"pause\":" + String(Cues::enPause() ? "true" : "false")
                      /* `waiting`: the cue a jump waits for, its externals loading (§431) — `index` is still the
                         one that plays; -1 none (MESURES 450) */
                      + ",\"waiting\":" + String(Cues::enAttente()) + Cues::meterJson() + "}");
    });
    /* THE ARMED CUE (MESURES §431): `i` the cue GO will play (0 = the first), -1 back to the cue's own
       next one. The card prepares it at once — its externals, its kits, its play lists' heads. A
       gesture of the show: permitted when the card is locked. AVANT « /api/cues » (prefixe). */
    server.on("/api/cues/arm", HTTP_POST, [](AsyncWebServerRequest *request){
        const int i = request->hasParam("i", true) ? request->getParam("i", true)->value().toInt() : -1;
        const bool ok = Cues::armer(i);
        request->send(ok ? 200 : 404, "application/json",
                      String("{\"status\":\"") + (ok ? "ok" : "hors liste") + "\",\"armed\":" + Cues::armee()
                      + ",\"waiting\":" + Cues::enAttente()
                      + ",\"index\":" + Cues::indexCourant()
                      + ",\"lecture\":" + String(Cues::enLecture() ? "true" : "false")
                      + ",\"restant\":" + String(Cues::restantSec(), 2)
                      + ",\"pause\":" + String(Cues::enPause() ? "true" : "false")
                      /* `waiting`: the cue a jump waits for, its externals loading (§431) — `index` is still the
                         one that plays; -1 none (MESURES 450) */
                      + ",\"waiting\":" + String(Cues::enAttente()) + Cues::meterJson() + "}");
    });
    server.on("/api/cues/texte", HTTP_GET, [](AsyncWebServerRequest *request){
        request->send(200, "text/plain; charset=utf-8", Cues::contenu());
    });
    /* LA CUE PRECEDENTE (§181) — le pendant de /api/cues/go. C'est la CARTE
     * qui decide ou elle mene : la derniere si la liste boucle, rien a la
     * premiere sinon. L'app calculait l'index elle-meme et ne pouvait pas
     * savoir. AVANT « /api/cues » (prefixe). */
    server.on("/api/cues/prev", HTTP_POST, [](AsyncWebServerRequest *request){
        Cues::precedent();
        request->send(200, "application/json", String("{\"status\":\"ok\",\"index\":") + Cues::indexCourant()
                      + ",\"lecture\":" + String(Cues::enLecture() ? "true" : "false")
                      + ",\"restant\":" + String(Cues::restantSec(), 2)
                      + ",\"pause\":" + String(Cues::enPause() ? "true" : "false")
                      /* `waiting`: the cue a jump waits for, its externals loading (§431) — `index` is still the
                         one that plays; -1 none (MESURES 450) */
                      + ",\"waiting\":" + String(Cues::enAttente()) + Cues::meterJson() + "}");
    });
    /* LES OPTIONS DU TRANSPORT (MESURES §181) : `boucle` (apres la derniere cue,
     * la suivante est la premiere) et `au_demarrage` (la carte lance la cue 1 a
     * chaque allumage). L'une, l'autre ou les deux ; valent tout de suite, se
     * memorisent au silence. AVANT « /api/cues » : le serveur fait correspondre
     * par prefixe, le generique avalerait la route. */
    server.on("/api/cues/options", HTTP_POST, [](AsyncWebServerRequest *request){
        if (!compositionAttendue(request)) return;
        auto oui = [&](const char* n) { return request->getParam(n, true)->value() != "0"; };
        if (request->hasParam("boucle", true))       Cues::fixerBoucle(oui("boucle"));
        if (request->hasParam("au_demarrage", true)) Cues::fixerLectureAuDemarrage(oui("au_demarrage"));
        request->send(200, "application/json",
            String("{\"status\":\"ok\",\"boucle\":") + (Cues::boucleActive() ? "true" : "false")
            + ",\"au_demarrage\":" + (Cues::lectureAuDemarrage() ? "true" : "false")
            + ",\"message\":\"applique tout de suite, memorise au premier silence\"}");
    });
    server.on("/api/cues", HTTP_GET, [](AsyncWebServerRequest *request){
        String j = "{\"n\":" + String(Cues::nombre())
                 + ",\"index\":" + String(Cues::indexCourant())
                 + ",\"lecture\":" + String(Cues::enLecture() ? "true" : "false")
                 /* DEUX TRANSPORTS, ET ILS NE DISENT PAS LA MEME CHOSE.
                  * `lecture` = le SEQUENCEUR EMBARQUE deroule sa liste (cas
                  * headless). `horloge_scripts` = l'horloge des scripts bat —
                  * elle est ouverte aussi bien par Cues::demarrer que par le
                  * transport de l'app (/api/audio/resume), qui pilote les cues
                  * lui-meme et ne fait donc pas courir celui de la carte.
                  * Les confondre, c'etait annoncer « lecture: false » pendant
                  * qu'un metro() battait : un etat faux, constate. On les
                  * NOMME tous les deux plutot que d'en inventer un seul. */
                 + ",\"horloge_scripts\":" + String(g_midiRouter.enLecture() ? "true" : "false")
                 + ",\"restant\":" + String(Cues::restantSec(), 2)
                 /* TROISIEME etat, et pas une nuance des deux premiers : gelee
                  * n'est pas arretee. La porte de silence reste ouverte en
                  * pause — ce qui sonnait sonne encore — alors qu'un arret la
                  * ferme. Le deduire d'un decompte non nul etait faux pour une
                  * cue infinie, qui ne decompte rien. */
                 + ",\"pause\":" + String(Cues::enPause() ? "true" : "false")
                 + Cues::meterJson()   // the measured cue's count, the GO it holds (§329)
                 // The armed cue — what GO plays —, and a jump that waits for its externals (§431).
                 + ",\"armed\":" + String(Cues::armee()) + ",\"waiting\":" + String(Cues::enAttente())
                 // Les options du transport (§181).
                 + ",\"boucle\":" + String(Cues::boucleActive() ? "true" : "false")
                 + ",\"au_demarrage\":" + String(Cues::lectureAuDemarrage() ? "true" : "false") + "}";
        request->send(200, "application/json", j);
    });
    server.on("/api/cues", HTTP_POST, [](AsyncWebServerRequest *request){
        if (!compositionAttendue(request)) return;
        /* `cues` ABSENT = on NE TOUCHE PAS a la liste.
         *
         * L'absence valait chaine vide, donc EFFACAIT tout : une requete mal
         * formee — un nom de parametre errone, par exemple — repondait 200 et
         * rendait une liste vide. Constate en direct, sur les cues de l'usager.
         * Exactement le defaut deja corrige sur /api/midi/script ; il etait
         * reste ici. Pour EFFACER, on envoie donc `cues` explicitement vide. */
        if (!request->hasParam("cues", true)) {
            request->send(400, "application/json",
                "{\"status\":\"error\",\"message\":\"parametre 'cues' absent — "
                "rien n'a ete modifie. Envoyer 'cues' vide pour effacer.\"}");
            return;
        }
        const String texte = request->getParam("cues", true)->value();
        const bool ok = Cues::ecrireTout(texte);
        /* The externals the list names, loaded before it is answered: its first cue finds them (§404). */
        if (ok) Modules::External::follow();
        request->send(ok ? 200 : 507, "application/json",
                      String("{\"status\":\"") + (ok ? "ok" : "error")
                      + "\",\"n\":" + Cues::nombre() + "}");
    });

    /* ── LA COMPOSITION, GARDEE PAR LA CARTE (MESURES §156) ─────────────────
     * La source de cues.txt et des .nms — le JSON que l'app serialise —, pour
     * que l'app la recharge en se connectant : la page montre alors ce que la
     * carte porte. La carte ne la lit pas ; elle la garde et la rend.
     * GET : 204 si elle n'en a pas. POST : le corps JSON brut (pas un
     * formulaire : il depasse les parametres), recu en PSRAM morceau par
     * morceau ; rendu aussitot, ecrit en flash au premier silence. */
    server.on("/api/compo", HTTP_GET, [](AsyncWebServerRequest *request){
        size_t n = 0;
        uint32_t rev = 0;
        auto t = Compo::courante(n, &rev);
        if (!t || !n) { request->send(204); return; }
        /* LA REVISION DE CE QU'ON LIT, dans la meme reponse : le client sait de
         * quelle version est la source qu'il reprend, et la dit a l'ecriture
         * suivante (`base`). Prise sous le meme verrou que le tampon — une
         * seconde requete pourrait tomber apres l'ecriture d'un autre onglet. */
        AsyncWebServerResponse* rep = nidmi_reponse_tampon(request, "application/json", t, n);
        char h[9];
        snprintf(h, sizeof h, "%08x", (unsigned)rev);
        rep->addHeader("X-Nidmi-Rev", h);
        request->send(rep);
    });
    server.on("/api/compo", HTTP_POST,
        [](AsyncWebServerRequest *request){
            if (!compositionAttendue(request)) return;   // le tampon sera libere avec la requete
            char* p = (char*)request->_tempObject;
            const size_t n = request->contentLength();
            if (!p || !n) {
                request->send(n > Compo::MAX_OCTETS ? 413 : 400, "application/json",
                    n > Compo::MAX_OCTETS
                    ? String("{\"status\":\"error\",\"message\":\"composition trop grosse : plafond ")
                      + String((unsigned)Compo::MAX_OCTETS) + " octets\"}"
                    : String("{\"status\":\"error\",\"message\":\"corps JSON attendu\"}"));
                return;
            }
            if (p[0] != '{') {
                request->send(400, "application/json",
                    "{\"status\":\"error\",\"message\":\"une composition est un objet JSON\"}");
                return;
            }
            request->_tempObject = nullptr;   // la carte le garde : le serveur ne le liberera pas
            /* `base` : la revision d'ou l'ecriture derive (MESURES §198), en hexa —
             * en parametre de formulaire ou d'adresse, comme `compo`. Absente :
             * les outils, les bancs. */
            bool aBase = false;
            uint32_t base = 0;
            {
                String b;
                if (request->hasParam("base", true))      b = request->getParam("base", true)->value();
                else if (request->hasParam("base"))       b = request->getParam("base")->value();
                if (b.length()) { aBase = true; base = (uint32_t)strtoul(b.c_str(), nullptr, 16); }
            }
            String raison;
            bool obsolete = false;
            uint32_t rev = 0;
            if (!Compo::adopter(std::shared_ptr<char>(p, [](char* q) { heap_caps_free(q); }), n, raison,
                                aBase, base, &obsolete, &rev)) {
                raison.replace("\"", "'");
                char h[9];
                snprintf(h, sizeof h, "%08x", (unsigned)rev);
                if (obsolete) {
                    /* 409, et DIT pourquoi : ce n'est pas la composition ouverte
                     * qui a change (`ouverte`), c'est son contenu (`obsolete`). */
                    request->send(409, "application/json",
                        "{\"status\":\"error\",\"obsolete\":true,\"message\":\"" + raison
                        + "\",\"revision\":\"" + String(h) + "\",\"ouverte\":"
                        + String((unsigned)Repertoire::numeroOuvert()) + "}");
                    return;
                }
                request->send(503, "application/json",
                    "{\"status\":\"error\",\"message\":\"" + raison + "\"}");
                return;
            }
            char h[9];
            snprintf(h, sizeof h, "%08x", (unsigned)rev);
            request->send(200, "application/json",
                String("{\"status\":\"ok\",\"octets\":") + String((unsigned)n)
                + ",\"revision\":\"" + String(h) + "\""
                + ",\"message\":\"rendue tout de suite, ecrite en flash au premier silence\"}");
        },
        nullptr,
        [](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total){
            if (index == 0) {
                if (!total || total > Compo::MAX_OCTETS) return;   // refusee a la fin
                request->_tempObject = heap_caps_malloc(total, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            }
            if (request->_tempObject && index + len <= total)
                memcpy((char*)request->_tempObject + index, data, len);
        });

/* LE LIEU D'UN SCRIPT (MESURES §186) : `lieu=interface` pour ceux des broches
     * (interface/scripts/), la composition ouverte sinon — celle des cues et de
     * la chaine, ce que l'app envoie a l'installation. */
    auto lieuDe = [](AsyncWebServerRequest* r, bool corps) {
        return (r->hasParam("lieu", corps) && r->getParam("lieu", corps)->value() == "interface")
               ? ScriptStore::Lieu::Interface : ScriptStore::Lieu::Composition;
    };

    /* LE REPERTOIRE DES COMPOSITIONS (CONVERGENCE §9.7, MESURES §186).
     * Les gestes d'abord — le serveur fait correspondre par prefixe —, puis la
     * liste. Chacun repond la liste a jour, ou 409 avec la raison. */
    auto parametre = [](AsyncWebServerRequest* r, const char* n) -> String {
        if (r->hasParam(n, true)) return r->getParam(n, true)->value();
        if (r->hasParam(n))       return r->getParam(n)->value();
        return String();
    };
    auto repondreRepertoire = [](AsyncWebServerRequest* r, bool ok, const String& raison) {
        if (ok) { r->send(200, "application/json", Repertoire::listerJson()); return; }
        String m = raison; m.replace("\"", "'");
        r->send(409, "application/json", "{\"status\":\"error\",\"message\":\"" + m + "\"}");
    };
    server.on("/api/compositions/ouvrir", HTTP_POST, [=](AsyncWebServerRequest *request){
        String raison;
        const bool ok = Repertoire::ouvrir((uint8_t)parametre(request, "numero").toInt(), raison);
        repondreRepertoire(request, ok, raison);
    });
    server.on("/api/compositions/nouvelle", HTTP_POST, [=](AsyncWebServerRequest *request){
        String raison; uint8_t obtenu = 0;
        const bool ok = Repertoire::nouvelle(parametre(request, "nom"),
                                             (uint8_t)parametre(request, "numero").toInt(), raison, obtenu);
        repondreRepertoire(request, ok, raison);
    });
    server.on("/api/compositions/enregistrer-sous", HTTP_POST, [=](AsyncWebServerRequest *request){
        String raison; uint8_t obtenu = 0;
        const bool ok = Repertoire::enregistrerSous(parametre(request, "nom"),
                                                    (uint8_t)parametre(request, "numero").toInt(), raison, obtenu);
        repondreRepertoire(request, ok, raison);
    });
    server.on("/api/compositions/renommer", HTTP_POST, [=](AsyncWebServerRequest *request){
        String raison;
        const bool ok = Repertoire::renommer((uint8_t)parametre(request, "numero").toInt(),
                                             parametre(request, "nom"), raison);
        repondreRepertoire(request, ok, raison);
    });
    server.on("/api/compositions/numero", HTTP_POST, [=](AsyncWebServerRequest *request){
        String raison;
        const bool ok = Repertoire::changerNumero((uint8_t)parametre(request, "de").toInt(),
                                                  (uint8_t)parametre(request, "vers").toInt(), raison);
        repondreRepertoire(request, ok, raison);
    });
    server.on("/api/compositions/supprimer", HTTP_POST, [=](AsyncWebServerRequest *request){
        String raison;
        const bool ok = Repertoire::supprimer((uint8_t)parametre(request, "numero").toInt(), raison);
        repondreRepertoire(request, ok, raison);
    });
    /* La liste : leurs numeros et leurs noms, et laquelle est ouverte. Ce sont
     * les dossiers : la carte la lit a chaque appel — un geste, jamais un
     * sondage. */
    server.on("/api/compositions", HTTP_GET, [](AsyncWebServerRequest *request){
        /* `verrouillee` (§197) : la barre de titre le lit ici, au demarrage et a
         * chaque annonce du repertoire — pas de requete de plus. */
        String j = Repertoire::listerJson();
        j.remove(j.length() - 1);                       // le « } » final
        j += ",\"verrouillee\":";
        j += Live::verrouille() ? "true" : "false";
        j += "}";
        request->send(200, "application/json", j);
    });

    /* L'INSTRUMENT : son nom (CONVERGENCE §9.7, MESURES §188) — en tete de la
     * barre de titre, pour s'y retrouver dans les sauvegardes. Hors de
     * l'interface ; vide : pas de nom. */
    server.on("/api/instrument", HTTP_GET, [](AsyncWebServerRequest *request){
        request->send(200, "application/json", "{\"nom\":" + Repertoire::jsonDe(Instrument::nom()) +
                      ",\"number\":" + String(Instrument::number()) +
                      ",\"fixed_ip\":\"" + FixedIp::stored() + "\",\"num_ip\":\"" + FixedIp::state() + "\"}");
    });
    server.on("/api/instrument", HTTP_POST, [=](AsyncWebServerRequest *request){
        String raison;
        // The device number (§482): `number=N` alone changes the number, not the name. With
        // `fixip=1` the number gives the WiFi address <network>.N, `fixip=0` takes the fixed IP away
        // (§483) — written, then a reboot: never a radio reconfigured while it runs.
        if (request->hasParam("number", true) || request->hasParam("number")) {
            const int n = parametre(request, "number").toInt();
            const String fix = parametre(request, "fixip");
            bool reboot = false;
            if (fix.length() && !FixedIp::setFromNumber((uint8_t)constrain(n, 0, 254), fix == "1", raison, reboot)) {
                request->send(409, "application/json", "{\"status\":\"error\",\"message\":\"" + raison + "\"}");
                return;
            }
            if (!Instrument::setNumber(n, raison)) {
                request->send(409, "application/json", "{\"status\":\"error\",\"message\":\"" + raison + "\"}");
                return;
            }
            if (reboot) nidmi_requestReboot((String("ip fixe · ") + request->client()->remoteIP().toString()).c_str());
            if (!request->hasParam("nom", true) && !request->hasParam("nom")) {
                request->send(200, "application/json", "{\"status\":\"ok\",\"number\":" + String(Instrument::number()) +
                              ",\"fixed_ip\":\"" + FixedIp::stored() + "\",\"reboot\":" + (reboot ? "true" : "false") + "}");
                return;
            }
        }
        if (!Instrument::renommer(parametre(request, "nom"), raison)) {
            raison.replace("\"", "'");
            request->send(409, "application/json", "{\"status\":\"error\",\"message\":\"" + raison + "\"}");
            return;
        }
        request->send(200, "application/json",
                      "{\"status\":\"ok\",\"nom\":" + Repertoire::jsonDe(Instrument::nom()) + "}");
    });

    /* LES README.txt (CONVERGENCE §9.7, MESURES §188) : le texte d'instructions,
     * ecrit a la main, a chaque niveau — quoi=composition (numero=N ; sans
     * numero, l'ouverte), quoi=interface, quoi=instrument. GET le rend (204 : il
     * n'y en a pas). POST le pose, en corps brut (texte, UTF-8) : il vaut tout
     * de suite et s'ecrit au silence (Differe) ; un corps vide le retire. Une
     * composition visee par son numero peut dire le nom qu'on lui connait
     * (nom=…) : renommee ou renumerotee entre-temps par un autre geste, la carte
     * refuse (409) plutot que d'ecrire dans une autre. */
    constexpr size_t LISEZMOI_MAX = 16 * 1024;
    auto cheminLisezmoi = [=](AsyncWebServerRequest* r, String& chemin, String& raison) -> bool {
        const String quoi = parametre(r, "quoi");
        if (quoi == "instrument") { chemin = Instrument::LISEZMOI; return true; }
        if (quoi == "interface")  { chemin = Instrument::LISEZMOI_INTERFACE; return true; }
        if (quoi != "composition") { raison = "quoi : composition, interface ou instrument"; return false; }
        const String n = parametre(r, "numero");
        const uint8_t numero = n.length() ? (uint8_t)n.toInt() : Repertoire::numeroOuvert();
        String nom;
        const String dossier = Repertoire::dossierDe(numero, &nom, raison);
        if (!dossier.length()) return false;
        const String attendu = parametre(r, "nom");
        if (attendu.length() && attendu != nom) {
            raison = "le n°" + String((unsigned)numero) + " s'appelle maintenant « " + nom + " »";
            return false;
        }
        chemin = dossier + "/" + Repertoire::LISEZMOI;
        return true;
    };
    auto refuserLisezmoi = [](AsyncWebServerRequest* r, String raison) {
        raison.replace("\"", "'");
        r->send(409, "application/json", "{\"status\":\"error\",\"message\":\"" + raison + "\"}");
    };
    server.on("/api/lisezmoi", HTTP_GET, [=](AsyncWebServerRequest *request){
        String chemin, raison;
        if (!cheminLisezmoi(request, chemin, raison)) { refuserLisezmoi(request, raison); return; }
        std::shared_ptr<char> t; size_t n = 0;
        if (!Differe::lire(chemin.c_str(), t, n) || !n) { request->send(204); return; }
        request->send(nidmi_reponse_tampon(request, "text/plain; charset=utf-8", t, n));
    });
    server.on("/api/lisezmoi", HTTP_POST,
        [=](AsyncWebServerRequest *request){
            String chemin, raison;
            if (!cheminLisezmoi(request, chemin, raison)) { refuserLisezmoi(request, raison); return; }
            const size_t n = request->contentLength();
            if (n > LISEZMOI_MAX) {
                request->send(413, "application/json", "{\"status\":\"error\",\"message\":\"README trop long : "
                              + String((unsigned)LISEZMOI_MAX) + " octets au plus\"}");
                return;
            }
            char* p = (char*)request->_tempObject;
            if (n && !p) {
                request->send(507, "application/json",
                    "{\"status\":\"error\",\"message\":\"pas de place en PSRAM pour le recevoir\"}");
                return;
            }
            bool pose;
            if (!n) {
                pose = Differe::supprimerFichier(chemin.c_str());
            } else {
                request->_tempObject = nullptr;   // Differe le garde : le serveur ne le liberera pas
                pose = Differe::poserFichier(chemin.c_str(),
                                             std::shared_ptr<char>(p, [](char* q) { heap_caps_free(q); }), n);
            }
            if (!pose) {
                request->send(503, "application/json",
                    "{\"status\":\"error\",\"message\":\"trop d'ecritures en attente du silence : reessayer\"}");
                return;
            }
            request->send(200, "application/json", "{\"status\":\"ok\",\"octets\":" + String((unsigned)n)
                          + ",\"message\":\"vaut tout de suite, ecrit en flash au premier silence\"}");
        },
        nullptr,
        [](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total){
            if (index == 0) {
                if (!total || total > LISEZMOI_MAX) return;       // refuse a la fin
                request->_tempObject = heap_caps_malloc(total, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            }
            if (request->_tempObject && index + len <= total)
                memcpy((char*)request->_tempObject + index, data, len);
        });

server.on("/api/midi/scripts", HTTP_GET, [lieuDe](AsyncWebServerRequest *request){
        /* `actif` : le nom de l'emplacement 0 — conserve pour ne pas casser
         * les clients existants. `emplacements` dit ce que TOUS portent, ce
         * qu'un seul nom ne pouvait pas exprimer. */
        String emps = "[";
        for (uint8_t e = 0; e < g_midiRouter.nEmplacements(); e++) {
            if (e) emps += ",";
            emps += "\"" + g_midiRouter.nomEmplacement(e) + "\"";
        }
        emps += "]";
        /* `n` et `plafond` : l'app n'a plus a savoir combien la carte tient, et
         * surtout elle n'a plus a l'ECRIRE EN DUR — c'etait un 4 recopie des
         * deux cotes, donc deux nombres a maintenir d'accord. */
        request->send(200, "application/json",
                      "{\"actif\":\"" + g_midiRouter.nomScript() + "\",\"emplacements\":" + emps
                      + ",\"n\":" + String((unsigned)g_midiRouter.nEmplacements())
                      + ",\"plafond\":" + String((unsigned)MidiRouter::PLAFOND_SCRIPTS_MAP)
                      + ",\"permanents\":" + String((unsigned)g_midiRouter.nMaillonsPermanents())
                      /* La branche de la cue qui part, pendant son Release (§212) : ses maillons
                       * de cue, rang pour rang ceux qui suivent les permanents. */
                      + ",\"sortants\":" + g_midiRouter.nomsSortantsJson()
                      + ",\"groups\":" + g_midiRouter.linkGroupsJson()   // each link's group (§221)
                      + ",\"fichiers\":" + (StorageIndex::waitReady(3000) ? ScriptStore::listerJson(lieuDe(request, false))
                                                                       : String("null")) + "}");
    });

    /* LA LONGUEUR DE LA CHAINE, dictee par la COMPOSITION.
     * L'app compte ses pistes map et le dit ; la carte alloue ce qu'elle peut et
     * REND ce qu'elle a obtenu. Si la memoire a manque, c'est elle qui le dit —
     * l'app n'a pas a le deviner, ni a porter une copie de la limite. */
    server.on("/api/midi/chaine/taille", HTTP_POST, [](AsyncWebServerRequest *request){
        if (!compositionAttendue(request)) return;
        if (!request->hasParam("n", true)) {
            request->send(400, "application/json",
                          "{\"status\":\"error\",\"message\":\"parametre n requis\"}");
            return;
        }
        const int voulu = request->getParam("n", true)->value().toInt();
        if (voulu < 0 || voulu > MidiRouter::PLAFOND_SCRIPTS_MAP) {
            request->send(400, "application/json",
                String("{\"status\":\"error\",\"message\":\"n hors bornes (0..")
                + String((unsigned)MidiRouter::PLAFOND_SCRIPTS_MAP) + ")\"}");
            return;
        }
        const uint8_t obtenu = g_midiRouter.dimensionnerChaine((uint8_t)voulu);
        /* `permanents` : combien de maillons de tete appartiennent a la zone
         * MAIN. Meme requete que la longueur — c'est une seule decision de la
         * composition, et deux requetes laisseraient une fenetre ou la carte
         * aurait la nouvelle longueur avec l'ancienne frontiere. */
        if (request->hasParam("permanents", true)) {
            const int perm = request->getParam("permanents", true)->value().toInt();
            g_midiRouter.fixerMaillonsPermanents((uint8_t)((perm < 0) ? 0 : perm));
        }
        request->send(obtenu == voulu ? 200 : 507, "application/json",
            String("{\"status\":\"") + (obtenu == voulu ? "ok" : "partiel")
            + "\",\"demande\":" + String(voulu)
            + ",\"obtenu\":" + String((unsigned)obtenu)
            + ",\"permanents\":" + String((unsigned)g_midiRouter.nMaillonsPermanents()) + "}");
    });

    /* ── CE QUE LA CARTE EXECUTE VRAIMENT ─────────────────────────────────
     * Le CONTENU d'un maillon, et celui d'un fichier de storage. Il n'y avait
     * aucun moyen de les lire : on poussait un script, on observait un
     * comportement, et quand les deux ne s'accordaient pas il ne restait qu'a
     * deviner lequel des deux mentait.
     *
     * Constate a l'usage : un script de 43 caracteres, un fichier de 61 octets
     * sur la carte, et rien pour dire ce qu'il y avait dedans. Trois allers et
     * retours pour ne pas trancher.
     *
     * « La page montre l'etat REEL de la carte » — la regle vaut aussi pour les
     * scripts. En texte brut : c'est du code, on veut le LIRE. */
    server.on("/api/midi/script", HTTP_GET, [](AsyncWebServerRequest *request){
        const uint8_t emp = request->hasParam("slot")
                          ? (uint8_t)request->getParam("slot")->value().toInt() : 0;
        if (emp >= g_midiRouter.nEmplacements()) {
            request->send(404, "text/plain; charset=utf-8",
                          "maillon inexistant (la chaine en tient "
                          + String((unsigned)g_midiRouter.nEmplacements()) + ")");
            return;
        }
        request->send(200, "text/plain; charset=utf-8", g_midiRouter.contenuEmplacement(emp));
    });

    /* Le contenu d'un FICHIER de storage. Pendant du precedent : l'un dit ce qui
     * TOURNE, l'autre ce qui est RANGE — et c'est en les comparant qu'on voit
     * qu'une cue n'a pas charge ce qu'on croyait. */
    /* ⚠ PAS « /api/midi/scripts/lire » : le serveur fait correspondre par
     * PREFIXE, si bien que la route etait avalee par le GET de la liste — elle
     * rendait le JSON de l'inventaire au lieu du fichier, sans erreur. Un nom
     * qui ne prefixe rien. */
    server.on("/api/midi/fichier", HTTP_GET, [lieuDe](AsyncWebServerRequest *request){
        if (!request->hasParam("name")) {
            request->send(400, "text/plain; charset=utf-8", "parametre name requis");
            return;
        }
        String contenu;
        if (!ScriptStore::lire(lieuDe(request, false), request->getParam("name")->value().c_str(), contenu)) {
            request->send(404, "text/plain; charset=utf-8", "introuvable dans storage");
            return;
        }
        request->send(200, "text/plain; charset=utf-8", contenu);
    });

    /* Depose un script dans storage. name = nom du fichier, script = contenu. */
    server.on("/api/midi/scripts", HTTP_POST, [lieuDe](AsyncWebServerRequest *request){
        if (!compositionAttendue(request)) return;
        if (!request->hasParam("name", true)) {
            request->send(400, "application/json",
                          "{\"status\":\"error\",\"message\":\"parametre name requis\"}");
            return;
        }
        const String nom = request->getParam("name", true)->value();
        /* `seq` = the settings of its sequencers, all of them ("" for none), kept beside it. Alone: the script is not touched,
         * and a link that runs it is not loaded again. */
        const bool seul = request->hasParam("seq", true) && !request->hasParam("script", true);
        String contenu;
        if (request->hasParam("script", true)) contenu = request->getParam("script", true)->value();
        const ScriptStore::Lieu lieu = lieuDe(request, true);
        /* The same text again (the app sends both when one changes): nothing to write, and a link that runs it plays on. */
        String had;
        const bool pareil = !seul && contenu.length() && ScriptStore::lire(lieu, nom.c_str(), had) && had == contenu;
        if ((!seul && !pareil && !ScriptStore::ecrire(lieu, nom.c_str(), contenu))
            || (request->hasParam("seq", true)
                && !ScriptStore::writeSettings(lieu, nom.c_str(), request->getParam("seq", true)->value()))) {
            request->send(507, "application/json",
                          "{\"status\":\"error\",\"message\":\"ecriture impossible\"}");
            return;
        }
        // Si c'est le script ACTIF qu'on vient de reecrire, on le recharge.
        if (!seul && !pareil && lieu == ScriptStore::Lieu::Composition && g_midiRouter.nomScript() == nom)
            g_midiRouter.chargerScriptNomme(nom.c_str(), false);
        request->send(200, "application/json",
                      "{\"status\":\"ok\",\"name\":\"" + nom + "\"}");
    });

    server.on("/api/midi/scripts", HTTP_DELETE, [lieuDe](AsyncWebServerRequest *request){
        if (!compositionAttendue(request)) return;
        if (!request->hasParam("name")) {
            request->send(400, "application/json",
                          "{\"status\":\"error\",\"message\":\"parametre name requis\"}");
            return;
        }
        const String nom = request->getParam("name")->value();
        request->send(ScriptStore::supprimer(lieuDe(request, false), nom.c_str()) ? 200 : 404, "application/json",
                      "{\"status\":\"ok\"}");
    });

    /* Choisit le script ACTIF, par nom. persist=1 le memorise en NVS : la carte
     * le rechargera seule au demarrage, sans navigateur. Seul le NOM est
     * persiste — le contenu reste dans LittleFS. */
    /* Ce que la CHAINE des emplacements fait d'un CC entrant, sans rien emettre.
     * Le pendant de /api/mapping/essai pour le routage : celle-la eprouve un
     * script isole, celle-ci la chaine complete telle qu'elle tourne. */
    server.on("/api/midi/chaine", HTTP_POST, [](AsyncWebServerRequest *request){
        auto par = [&](const char* n, int d) -> int {
            return request->hasParam(n, true) ? request->getParam(n, true)->value().toInt() : d;
        };
        /* Each group's chain apart (§222): what its links make of the CC, for every group a
         * message walks through. */
        const uint8_t c0 = (uint8_t)par("ch", 1), n0 = (uint8_t)par("cc", 0), v0 = (uint8_t)par("val", 0);
        const uint32_t groupes = g_midiRouter.groupesDesMessages();
        String j = "{\"groupes\":[";
        bool premier = true;
        for (uint8_t g = 0; g <= AudioEngine::GROUP_MAX; g++) {
            if (!(groupes & (1u << g))) continue;
            uint8_t c = c0, n = n0, v = v0;
            const bool passe = g_midiRouter.chaineScriptsCc(g, c, n, v);
            j += String(premier ? "" : ",") + "{\"groupe\":" + String((int)g)
               + ",\"passe\":" + (passe ? "true" : "false")
               + ",\"ch\":" + String((int)c) + ",\"cc\":" + String((int)n) + ",\"val\":" + String((int)v) + "}";
            premier = false;
        }
        request->send(200, "application/json", j + "]}");
    });

    server.on("/api/midi/script/select", HTTP_POST, [](AsyncWebServerRequest *request){
        if (!compositionAttendue(request)) return;
        const String nom = request->hasParam("name", true)
                         ? request->getParam("name", true)->value() : String("");
        const bool persister = request->hasParam("persist", true)
                            && request->getParam("persist", true)->value() != "0";
        const uint8_t emp = request->hasParam("slot", true)
                          ? (uint8_t)request->getParam("slot", true)->value().toInt() : 0;
        const bool ok = g_midiRouter.chargerScriptNomme(nom.c_str(), persister, emp);
        request->send(ok ? 200 : 404, "application/json",
                      String("{\"status\":\"") + (ok ? "ok" : "introuvable")
                      + "\",\"actif\":\"" + g_midiRouter.nomScript() + "\"}");
    });

    server.on("/api/midi/script", HTTP_POST, [](AsyncWebServerRequest *request){
        if (!compositionAttendue(request)) return;
        /* VERROUILLEE (§197) : les REGLAGES d'un script (un potentiometre) sont un
         * geste de jeu, ceux de ses sequenceurs aussi ; son CODE est de la structure. */
        if (request->hasParam("script", true)
            && Live::refuse(request, "le code d'un script ne change pas en jeu : la carte est verrouillee")) return;
        // `script` ABSENT = on ne touche pas au code. Auparavant l'absence
        // valait chaine vide et EFFACAIT le script : impossible d'envoyer les
        // seuls reglages. Or un tour de potentiometre en produit une douzaine,
        // et les faire porter le .nms entier (jusqu'a 8 ko) noyait une carte
        // dont le plus grand bloc contigu descend sous 15 ko — elle acceptait
        // la requete sans plus servir de reponse. Pour EFFACER le script, on
        // envoie donc `script` explicitement vide.
        const uint8_t emp = request->hasParam("slot", true)
                          ? (uint8_t)request->getParam("slot", true)->value().toInt() : 0;
        /* THE SETTINGS OF ITS SEQUENCERS: with the script, all of them, and first, so that it never plays without them; alone,
         * the ones that changed, while they play. */
        const bool script = request->hasParam("script", true), seq = request->hasParam("seq", true);
        String why;
        if (seq && script) g_midiRouter.setSequencers(request->getParam("seq", true)->value(), emp);
        else if (seq && !g_midiRouter.changeSequencers(request->getParam("seq", true)->value(), emp, why)) {
            request->send(422, "application/json", "{\"status\":\"error\",\"message\":\"" + why + "\"}");
            return;
        }
        if (script) g_midiRouter.setScriptMidi(request->getParam("script", true)->value(), emp);
        if ((seq || script) && !Live::verrouille()) g_midiRouter.keepSequencers(emp);
        // Les REGLAGES du script. Sans eux, r("param","nom",min,max,defaut)
        // retombe sur son defaut et le script parait inerte : c'est ce qui
        // rendait un bloc transpose sans effet alors que son code etait bien
        // charge et correctement interprete.
        if (request->hasParam("params", true))
            g_midiRouter.setParamsScript(request->getParam("params", true)->value());
        request->send(200, "application/json",
                      String("{\"status\":\"ok\",\"len\":")
                          + g_midiRouter.scriptMidi().length() + "}");
    });

    /* ── CE QUE CETTE CARTE-CI EXECUTE ───────────────────────────────────
     * L'app colorie les scripts de broche et previent quand un objet « n'est
     * pas execute par la carte ». Elle le SAVAIT EN DUR : une liste de dix
     * noms ecrite a la main, figee au temps ou le moteur n'en executait que
     * dix, si bien qu'elle signalait comme inexistants des objets parfaitement
     * executes ici — `in` et `graph`, mesure faite.
     *
     * Une liste recopiee derive, et une liste copiee DEPUIS UN AUTRE DEPOT
     * decrit de surcroit un firmware de reference, pas LA carte branchee, qui
     * peut tourner une version plus ancienne. Donc la carte le dit elle-meme.
     * C'est la regle du projet — la page montre l'etat exact de ce qui tourne —
     * appliquee au langage : l'app ne suppose plus, elle demande.
     *
     * La reponse est un litteral en flash (VocabulaireEmbarque.h, genere par
     * scripts/generer-vocabulaire.py depuis MappingEngine.cpp) : la route ne
     * construit rien, pas un octet de tas pris a AsyncTCP.                    */
    /* ── GIGUE D'ORDONNANCEMENT ───────────────────────────────────────────
     * « Si quelque chose doit ralentir, c'est l'UI web — jamais le MIDI »
     * (CONVERGENCE §1.5). Le serveur web tourne a la priorite 10 ; les taches
     * temps reel etaient dessous (5 et 4) et il les preemptait par
     * construction — elles sont au-dessus depuis le §149 (20 et 19). Le
     * prejudice se mesure, et c'est ici.
     *
     * Les deux taches ont une periode fixe (10 et 5 ms). On publie donc
     * l'ECART a cette periode : pire cas, moyenne, et nombre de tours ou
     * l'ecart depasse la moitie de la periode. Et depuis le §170, ce que le
     * MIDI USB entrant ATTEND (entree_usb) — et ce qu'il attendait quand la
     * boucle le lisait (boucle). `?reset=1` ouvre une fenetre propre —
     * mesurer au repos, puis sous charge, et comparer.
     *
     * La lecture elle-meme est une requete HTTP, donc une charge : c'est
     * pourquoi on RESET avant la charge et on LIT apres, jamais pendant.   */
    server.on("/api/diag/gigue", HTTP_GET, [](AsyncWebServerRequest *request){
        extern volatile uint32_t g_gigueMidiMaxUs, g_gigueMidiTours,
                                 g_gigueMidiRetards, g_gigueMidiCumulUs;
        extern volatile uint32_t g_gigueMuxMaxUs, g_gigueMuxTours,
                                 g_gigueMuxRetards, g_gigueMuxCumulUs;
        extern volatile uint32_t g_gigueMidiMaxAtMs, g_gigueMidiFirstLateMs, g_gigueMidiLastLateMs;
        extern void nidmi_gigue_midi_reset();
        extern void nidmi_gigue_mux_reset();
        extern volatile uint32_t g_boucleMaxUs, g_boucleTours, g_boucleCumulUs,
                                 g_boucleRetards1ms, g_boucleRetards5ms;
        extern void nidmi_boucle_reset();
        if (request->hasParam("reset")) {
            nidmi_gigue_midi_reset();
            nidmi_gigue_mux_reset();
            nidmi_boucle_reset();
            UsbMidiManager::reinitStatsEntree();
            MidiRest::reset();
            Chronos::razTout();
            request->send(200, "application/json", "{\"reset\":true}");
            return;
        }
        const uint32_t nMidi = g_gigueMidiTours, nMux = g_gigueMuxTours;
        String json = "{";
        /* CE gestionnaire s'execute DANS la tache async_tcp : il peut donc dire
         * sa propre priorite et son coeur. Un reglage qu'on croit pose et qui ne
         * l'est pas est pire que pas de reglage — ici la carte le prouve
         * elle-meme, au lieu qu'on deduise d'un drapeau de compilation. */
        json += "\"web\":{\"tache\":\"" + String(pcTaskGetName(nullptr)) + "\"";
        json += ",\"priorite\":"  + String((unsigned)uxTaskPriorityGet(nullptr));
        json += ",\"coeur\":"     + String((int)xPortGetCoreID());
        /* Les priorites LUES, pas ecrites en dur : elles etaient recopiees ici
         * (5, 4, 11), et ont change au §149 — une valeur recopiee finit par
         * mentir. */
        auto prio = [](const char* nom) -> int {
            TaskHandle_t t = xTaskGetHandle(nom);
            return t ? (int)uxTaskPriorityGet(t) : -1;
        };
        json += "},\"temps_reel\":{\"mux\":" + String(prio("MuxTask"));
        json += ",\"midi\":" + String(prio("MidiTask"));
        json += ",\"audio\":" + String(prio("audio")) + "},";
        json += "\"midi\":{\"periode_us\":10000";
        json += ",\"tours\":"     + String(nMidi);
        json += ",\"max_us\":"    + String(g_gigueMidiMaxUs);
        json += ",\"moy_us\":"    + String(nMidi ? (g_gigueMidiCumulUs / nMidi) : 0);
        json += ",\"retards\":"   + String(g_gigueMidiRetards);
        json += ",\"max_at_ms\":" + String(g_gigueMidiMaxAtMs);
        json += ",\"first_late_ms\":" + String(g_gigueMidiFirstLateMs);
        json += ",\"last_late_ms\":" + String(g_gigueMidiLastLateMs) + "},";
        {
            uint32_t us, atMs; char tache[16];
            SurveillantFlash::pireDepuisLeBoot(us, atMs, tache, sizeof tache);
            json += "\"flash_worst\":{\"us\":" + String(us) + ",\"read_at_ms\":" + String(atMs)
                  + ",\"task\":\"" + String(tache) + "\"},";
        }
        json += "\"mux\":{\"periode_us\":5000";
        json += ",\"tours\":"     + String(nMux);
        json += ",\"max_us\":"    + String(g_gigueMuxMaxUs);
        json += ",\"moy_us\":"    + String(nMux ? (g_gigueMuxCumulUs / nMux) : 0);
        json += ",\"retards\":"   + String(g_gigueMuxRetards) + "},";
        /* L'ENTREE MIDI USB (§170) : ce que chaque message a attendu, de son
         * arrivee a son traitement par MidiTask. */
        UsbMidiManager::StatsEntree eu;
        UsbMidiManager::statsEntree(eu);
        json += "\"entree_usb\":{\"messages\":" + String(eu.messages);
        json += ",\"max_us\":"        + String(eu.attenteMax);
        json += ",\"moy_us\":"        + String(eu.attenteMoy);
        json += ",\"retards_1ms\":"   + String(eu.retards1ms);
        json += ",\"retards_5ms\":"   + String(eu.retards5ms);
        json += ",\"retenues\":"      + String(eu.retenues);
        json += ",\"file_max\":"      + String((unsigned)eu.fileMax);
        json += ",\"capacite\":"      + String((unsigned)eu.capacite) + "},";
        /* What the MIDI task left to the others when core 0 was full (MidiRest.h), and the longest IDLE0 was kept out. */
        MidiRest::Stats mr;
        MidiRest::stats(mr);
        json += "\"midi_rest\":{\"rests\":" + String(mr.rests) + ",\"rested_ms\":" + String(mr.restedMs)
              + ",\"idle_gap_max_ms\":" + String(mr.idleGapMaxMs) + "},";
        /* L'intervalle entre deux tours de la boucle : ce qu'une note USB
         * attendait AVANT le §170, quand la boucle la lisait. */
        const uint32_t nB = g_boucleTours;
        json += "\"boucle\":{\"tours\":" + String(nB);
        json += ",\"max_us\":"        + String(g_boucleMaxUs);
        json += ",\"moy_us\":"        + String(nB ? (g_boucleCumulUs / nB) : 0);
        json += ",\"retards_1ms\":"   + String(g_boucleRetards1ms);
        json += ",\"retards_5ms\":"   + String(g_boucleRetards5ms);
        json += ",\"sections\":"      + nidmi_sections_json() + "},";
        /* OU PASSE LE TEMPS DE LA TACHE MIDI (§170) : chaque etape, pire et
         * moyenne en µs, et combien de fois. Voir diag/Chronos.h. */
        auto chrono = [](const char* nom, const Chronos::Chrono& c, bool dernier) {
            const uint32_t n = c.n.load();
            return String("\"") + nom + "\":{\"max_us\":" + String(c.max.load())
                 + ",\"moy_us\":" + String(n ? c.cumul.load() / n : 0)
                 + ",\"n\":" + String(n) + (dernier ? "}" : "},");
        };
        json += "\"chronos\":{";
        json += chrono("horloge", Chronos::horloge, false);
        json += chrono("differes", Chronos::differes, false);
        json += chrono("mux", Chronos::mux, false);
        json += chrono("composants", Chronos::composants, false);
        json += chrono("execution", Chronos::execution, false);
        json += chrono("emission", Chronos::emission, false);
        json += chrono("impression", Chronos::impression, false);
        json += chrono("traitement_usb", Chronos::traitementUsb, false);
        json += chrono("retard_cue", Chronos::retardCue, false);
        json += chrono("application_cue", Chronos::applicationCue, true);
        json += "},\"last_cue\":\"" + String(Cues::lastApplied()) + "\"}";
        request->send(200, "application/json", json);
    });

    /* ── OU PASSE LE TEMPS DE CALCUL : TACHE PAR TACHE, COEUR PAR COEUR ─────
     * Compteurs de FreeRTOS (horloge esp_timer, µs, 32 bits : ils repassent par
     * zero toutes les 71 min — ne comparer que des ecarts courts). Le client lit
     * AVANT et APRES une charge et fait la difference : n = nom, p = priorite,
     * c = coeur impose (-1 : aucun), t = temps cumule. IDLE0/IDLE1 donnent la
     * part libre de chaque coeur. Limite : le temps passe en INTERRUPTION est
     * compte a la tache interrompue. MESURES §149.
     * Et pour la memoire (§150) : m = marge de pile jamais entamee depuis le
     * demarrage (octets), b = adresse de la pile, h = celle du TCB — que
     * /api/diag/tas retrouve dans la carte du tas. */
    server.on("/api/diag/taches", HTTP_GET, [](AsyncWebServerRequest *request){
        const UBaseType_t n = uxTaskGetNumberOfTasks() + 4;
        TaskStatus_t* st = (TaskStatus_t*)malloc(n * sizeof(TaskStatus_t));
        if (!st) { request->send(503, "application/json", "{\"erreur\":\"memoire\"}"); return; }
        uint32_t total = 0;
        const UBaseType_t k = uxTaskGetSystemState(st, n, &total);
        String j = "{\"total_us\":" + String((unsigned long)total) + ",\"taches\":[";
        for (UBaseType_t i = 0; i < k; ++i) {
            if (i) j += ',';
            const int coeur = (st[i].xCoreID == 0 || st[i].xCoreID == 1) ? (int)st[i].xCoreID : -1;
            j += "{\"n\":\"" + String(st[i].pcTaskName) + "\",\"p\":" + String((unsigned)st[i].uxCurrentPriority);
            j += ",\"c\":" + String(coeur) + ",\"t\":" + String((unsigned long)st[i].ulRunTimeCounter);
            j += ",\"m\":" + String((unsigned long)st[i].usStackHighWaterMark * sizeof(StackType_t));
            j += ",\"b\":" + String((unsigned long)(uintptr_t)st[i].pxStackBase);
            j += ",\"h\":" + String((unsigned long)(uintptr_t)st[i].xHandle) + "}";
        }
        free(st);
        j += "]}";
        request->send(200, "application/json", j);
    });

    /* QUI PARTAGE LES INTERRUPTIONS (MESURES §161) : la table d'allocation —
     * coeur, niveau, source — telle qu'ESP-IDF la tient. L'interruption du DMA
     * de l'I2S y est : sur quel coeur, et avec qui. */
    server.on("/api/diag/interruptions", HTTP_GET, [](AsyncWebServerRequest *request){
        char* texte = nullptr;
        size_t n = 0;
        FILE* f = open_memstream(&texte, &n);
        if (!f) { request->send(503, "text/plain", "memoire"); return; }
        esp_intr_dump(f);
        fclose(f);
        request->send(200, "text/plain", texte ? texte : "");
        free(texte);
    });

    /* L'AUTOPSIE DES BLOCS LENTS, A LA DEMANDE (MESURES §161) : les
     * photographies des taches, qui disent QUI tenait chaque coeur et dans
     * quel etat etait l'audio. Eteinte par defaut (une photo coute ~3 ms,
     * interruptions coupees, sur le coeur de l'audio). etat=on|off ; en RAM.
     * etat=boot : on, and on again at every software restart until etat=off (a late
     * block at boot comes before any request could switch it on). */
    server.on("/api/diag/autopsie", HTTP_ANY, [](AsyncWebServerRequest *request){
        extern void nidmi_autopsie(bool);
        extern bool nidmi_autopsieActive();
        extern void nidmi_autopsyAtBoot(bool);
        extern bool nidmi_autopsyAtBootArmed();
        if (request->hasParam("etat", true) || request->hasParam("etat")) {
            const String e = request->hasParam("etat", true) ? request->getParam("etat", true)->value()
                                                             : request->getParam("etat")->value();
            nidmi_autopsie(e == "on" || e == "boot");
            nidmi_autopsyAtBoot(e == "boot" || (e == "on" && nidmi_autopsyAtBootArmed()));
        }
        request->send(200, "application/json",
            String("{\"autopsie\":") + (nidmi_autopsieActive() ? "true" : "false")
            + ",\"au_demarrage\":" + (nidmi_autopsyAtBootArmed() ? "true" : "false") + "}");
    });

    /* A CRASH ON DEMAND (MESURES §244), for the bench: POST confirm=crash. The loop panics at its
     * next turn. Refused when the board is locked (live), like every write. */
    server.on("/api/diag/crash", HTTP_POST, [](AsyncWebServerRequest *request){
        const String c = request->hasParam("confirm", true) ? request->getParam("confirm", true)->value() : String();
        if (c != "crash" && c != "freeze") {
            request->send(400, "application/json", "{\"erreur\":\"confirm=crash, ou confirm=freeze (l'audio se fige, §247)\"}");
            return;
        }
        request->send(200, "application/json", c == "crash" ? "{\"status\":\"ok\",\"crash\":true}"
                                                            : "{\"status\":\"ok\",\"freeze\":true}");
        if (c == "crash") nidmi_requestCrash();
        else AudioEngine::freezeForBench();
    });

    /* A LOAD ON DEMAND, for the bench of the cue changes (AudioEngine::loadForBench): POST percent=, seconds=.
     * Refused when the board is locked (live), like every write. */
    server.on("/api/diag/load", HTTP_POST, [](AsyncWebServerRequest *request){
        auto n = [&](const char* k, int d) { return request->hasParam(k, true) ? (int)request->getParam(k, true)->value().toInt() : d; };
        const int percent = n("percent", 0), seconds = n("seconds", 30);
        AudioEngine::loadForBench((uint8_t)constrain(percent, 0, 90), (uint8_t)constrain(seconds, 0, 120));
        request->send(200, "application/json", String("{\"status\":\"ok\",\"percent\":") + constrain(percent, 0, 90) + "}");
    });

    /* EXTERNALS (MESURES §395-397). POST with a raw body: load the image
     * (scripts/externals/build.sh) — a module of its own takes a free place, a module of a
     * built-in's id stands in for it; POST ?id=…&use=1|0: play a stand-in in place of the built-in,
     * or not; POST ?id=…&remove=1: remove it; GET: what is loaded and what the firmware lets an image
     * import; GET ?id=…&compare=N: a stand-in and its built-in, N blocks each, side by side.
     * Refused when the board is locked (live), like every write. */
    /* WHAT THE INSTRUMENTS READ (§448, InstData.h): the files the store keeps, read or being read, and why one
     * failed. A reading; the app never polls it. */
    server.on("/api/diag/instdata", HTTP_GET, [](AsyncWebServerRequest *request){
        request->send(200, "application/json", InstData::status());
    });

    /* THE OBJECTS ON THE SD (§448): the models in a module's data folder (`folder=/mold`), `<folder>/<name>.mold`,
     * said by their names. A gesture — the inspector's menu opened —, never polled; read through the
     * web server's guard (SdCard::listForWeb: an empty list while the card is being checked). */
    server.on("/api/instdata/objects", HTTP_GET, [](AsyncWebServerRequest *request){
        const String folder = request->hasParam("folder") ? request->getParam("folder")->value() : String(InstData::KINDS[0].folder);
        const InstData::Kind* kind = InstData::kindOf(folder.c_str());
        if (!kind) { request->send(400, "application/json", "{\"error\":\"dossier inconnu\"}"); return; }
        String j = "{\"folder\":\"" + folder + "\",\"sd\":" + (SdCard::mounted() ? "true" : "false") + ",\"objects\":[";
        struct Ctx { String* j; const char* ext; bool first; } c{&j, kind->ext, true};
        if (SdCard::mounted())
            SdCard::listForWeb(folder.c_str(), [](const char* name, bool dir, uint32_t, void* x) -> bool {
                Ctx* c = (Ctx*)x;
                const size_t n = strlen(name), e = strlen(c->ext);
                if (dir || name[0] == '.' || n <= e || strcasecmp(name + n - e, c->ext)) return true;
                for (size_t k = 0; k < n - e; k++)
                    if (!isalnum((unsigned char)name[k]) && name[k] != '-' && name[k] != '_') return true;
                *c->j += (c->first ? "\"" : ",\"") + String(name).substring(0, n - e) + "\"";
                c->first = false;
                return true;
            }, &c);
        request->send(200, "application/json", j + "]}");
    });

    server.on("/api/diag/externals", HTTP_ANY, [](AsyncWebServerRequest *request){
        if (request->method() == HTTP_POST) {
            if (Live::refuse(request, "en jeu")) return;
            const uint8_t* image = (const uint8_t*)request->_tempObject;   // freed by the server
            String id = request->hasParam("id") ? request->getParam("id")->value() : String();
            String reason;
            bool ok;
            if (request->hasParam("use")) {
                ok = Modules::External::use(id.c_str(), request->getParam("use")->value() == "1", reason);
            } else if (request->hasParam("remove")) {
                ok = Modules::External::remove(id.c_str(), reason);
            } else if (image) {
                ok = Modules::External::load(image, request->contentLength(), id, reason);
                if (ok) nidmi_ws_pousser("NIDMI_MODULES");   // the tabs ask GET /api/audio/modules again
            } else {
                ok = false; reason = "ni image, ni use=, ni remove=";
            }
            if (!ok) { request->send(400, "application/json", "{\"error\":\"" + reason + "\"}"); return; }
            if (request->hasParam("remove")) nidmi_ws_pousser("NIDMI_MODULES");
        }
        if (request->hasParam("compare")) {
            const long n = request->getParam("compare")->value().toInt();
            const String id = request->hasParam("id") ? request->getParam("id")->value() : String();
            request->send(200, "application/json", Modules::External::compare(id.c_str(), (uint16_t)constrain(n, 1L, 2000L)));
            return;
        }
        request->send(200, "application/json", Modules::External::status());
    }, nullptr,
    [](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) {
        /* The image, gathered in PSRAM. */
        if (index == 0 && !request->_tempObject && total && total < 1024 * 1024)
            request->_tempObject = heap_caps_malloc(total, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (request->_tempObject && index + len <= total)
            memcpy((uint8_t*)request->_tempObject + index, data, len);
    });

    /* THE HEALTH LOG (MESURES §362): the past the card kept, for Régler → Santé — asked once when the
     * page opens or the duration changes, never polled; range = 1m, 10m, 1h or boot. */
    server.on("/api/health/history", HTTP_GET, [](AsyncWebServerRequest *request){
        /* Locked, nothing is built for a tab (§363) — even a rehearsal's history: read it after unlocking. */
        if (Live::refuse(request, "en jeu : mesures suspendues, l'historique se lit apres le deverrouillage")) return;
        const String range = request->hasParam("range") ? request->getParam("range")->value() : String("10m");
        char* text = nullptr;
        size_t len = 0;
        if (!HealthLog::json(range, text, len)) {
            request->send(503, "application/json", "{\"error\":\"pas encore de mesures\"}");
            return;
        }
        std::shared_ptr<char> keep(text, [](char* p) { heap_caps_free(p); });
        request->send(nidmi_reponse_tampon(request, "application/json", keep, len));
    });

    /* THE INTERNAL HEAP AT BOOT (MESURES §243): state=boot arms the sampler for the next
     * software restarts, state=off disarms it; without `state`, what this boot recorded. */
    server.on("/api/diag/heaptrough", HTTP_ANY, [](AsyncWebServerRequest *request){
        const bool posted = request->hasParam("state", true);
        if (posted || request->hasParam("state")) {
            const String s = (posted ? request->getParam("state", true) : request->getParam("state"))->value();
            HeapTrough::arm(s == "boot");
            request->send(200, "application/json",
                String("{\"armed\":") + (HeapTrough::armed() ? "true" : "false") + "}");
            return;
        }
        char* text = nullptr;
        size_t len = 0;
        if (!HeapTrough::json(text, len)) {
            request->send(200, "application/json",
                String("{\"armed\":") + (HeapTrough::armed() ? "true" : "false") + ",\"recorded\":false}");
            return;
        }
        std::shared_ptr<char> keep(text, [](char* p) { heap_caps_free(p); });
        request->send(nidmi_reponse_tampon(request, "application/json", keep, len));
    });

    /* LA VIE PRECEDENTE (MESURES §162-163). Ce que la carte a garde en memoire
     * RTC avant ce demarrage : sa duree, ses compteurs du son, les dernieres
     * lignes des surveillants (audio, lien du cable) et les dernieres lignes
     * tout court, dans leur ordre d'arrivee (`t` : ms depuis SON demarrage),
     * et la panique qui l'a terminee s'il y en a eu une. Un redemarrage demande,
     * une panique, un chien de garde la gardent ; pas une coupure de courant :
     * `disponible` faux. */
    server.on("/api/diag/avant", HTTP_GET, [](AsyncWebServerRequest *request){
        if (!JournalAvant::disponible()) {
            request->send(200, "application/json", "{\"disponible\":false}");
            return;
        }
        const JournalAvant::Resume r = JournalAvant::resume();
        String j;
        j.reserve(512 + 230 * JournalAvant::nbLignes());
        j = "{\"disponible\":true";
        j += ",\"duree_ms\":" + String(r.dureeMs);
        j += ",\"blocs\":" + String(r.blocs);
        j += ",\"underruns\":" + String(r.retards);
        j += ",\"underruns_ecritures\":" + String(r.retardsEcritures);
        j += ",\"fin\":\"" + String(AudioEngine::causeResetTexte()) + "\"";
        j += ",\"demandee_par\":\"" + nidmi_json_chaine(String(nidmi_redemarrageDemandePar())) + "\"";
        /* La panique qui l'a terminee (§163) : de quoi relire l'ELF de l'image
         * (addr2line sur les piles, la raison a son adresse si elle n'etait pas
         * en RAM). null si la vie s'est finie autrement. */
        JournalAvant::PaniqueAvant pq;
        if (JournalAvant::panique(pq)) {
            char h[12];
            auto hex = [&h](uint32_t x) { snprintf(h, sizeof h, "\"%08lx\"", (unsigned long)x); return String(h); };
            j += ",\"panique\":{\"coeur\":" + String(pq.coeur);
            j += ",\"raison\":\"" + nidmi_json_chaine(String(pq.raison)) + "\"";
            j += ",\"raison_adr\":" + hex(pq.raisonAdr);
            j += ",\"adresse\":" + hex(pq.adresse);
            j += ",\"pc\":" + hex(pq.pc);
            j += ",\"exccause\":" + String(pq.exccause);
            j += ",\"excvaddr\":" + hex(pq.excvaddr);
            j += ",\"piles\":[";
            for (uint8_t c = 0; c < 2; c++) {
                if (c) j += ',';
                j += '[';
                for (uint8_t i = 0; i < pq.profondeur[c]; i++) { if (i) j += ','; j += hex(pq.pile[c][i]); }
                j += ']';
            }
            j += "]";
            // Les paniques survenues pendant son traitement : ce qui l'a interrompu.
            if (pq.imbriquees) {
                j += ",\"imbriquees\":{\"nb\":" + String(pq.imbriquees);
                j += ",\"coeur\":" + String(pq.imbriqueeCoeur);
                j += ",\"raison_adr\":" + hex(pq.imbriqueeRaisonAdr);
                j += ",\"pc\":" + hex(pq.imbriqueePc);
                j += ",\"pile\":[";
                for (uint8_t i = 0; i < pq.imbriqueeProfondeur; i++) { if (i) j += ','; j += hex(pq.imbriqueePile[i]); }
                j += "]}";
            } else {
                j += ",\"imbriquees\":null";
            }
            j += "}";
        } else {
            j += ",\"panique\":null";
        }
        j += ",\"lignes\":[";
        for (uint8_t i = 0; i < JournalAvant::nbLignes(); i++) {
            uint32_t t; const char* texte;
            if (!JournalAvant::ligne(i, t, texte)) break;
            if (i) j += ',';
            j += "{\"t\":" + String(t) + ",\"texte\":\"" + nidmi_json_chaine(String(texte)) + "\"}";
        }
        j += "]}";
        request->send(200, "application/json", j);
    });

#ifdef NIDMI_ESSAI_PANIQUE
    /* ESSAI SEULEMENT (-DNIDMI_ESSAI_PANIQUE, jamais dans une image livree) :
     * bloque ce coeur interruptions masquees — le chien de garde des
     * interruptions tire comme le 26/09 — pour eprouver le releve de
     * panique du journal d'avant (MESURES §163). */
    server.on("/api/diag/panique-essai", HTTP_POST, [](AsyncWebServerRequest *request){
        portDISABLE_INTERRUPTS();
        for (;;) {}
    });
#endif

    /* ── BANC : UNE RAFALE MIDI SUR L'USB ─────────────────────────────────
     * Un accord de `notes` notes (128 au plus) par canal, sur `canaux` canaux
     * a partir de `canal` : toutes les note-on, puis toutes les note-off,
     * d'un seul coup — ce qu'un script ou un GO de cue peut produire. Envoye
     * DIRECTEMENT a la sortie USB (sans l'echo audio ni les autres transports
     * de MidiRouter) : c'est elle qu'on eprouve. `direct=1` rejoue l'ancien
     * chemin (ecriture dans la file de TinyUSB, retour ignore) pour mesurer
     * ce qu'il perdait, dans le meme demarrage. `nettoyer=1` envoie seulement
     * un CC 123 (toutes notes eteintes) par canal, par le chemin normal —
     * apres un essai `direct`, qui laisse des notes bloquees chez l'hote.
     * Lecteur : hardware/bench/midi/rafale-usb.py. MESURES §151. */
    server.on("/api/diag/midi-rafale", HTTP_POST, [](AsyncWebServerRequest *request){
        auto entier = [request](const char* nom, long defaut, long mini, long maxi) {
            long v = request->hasParam(nom, true) ? request->getParam(nom, true)->value().toInt() : defaut;
            return v < mini ? mini : (v > maxi ? maxi : v);
        };
        const uint16_t notes = (uint16_t)entier("notes", 64, 1, 128);
        const uint8_t canal = (uint8_t)entier("canal", 16, 1, 16);
        const uint8_t canaux = (uint8_t)entier("canaux", 1, 1, (long)(17 - canal));
        const uint8_t velocite = (uint8_t)entier("velocite", 1, 1, 127);
        const bool direct = entier("direct", 0, 0, 1) == 1;
        const bool nettoyer = entier("nettoyer", 0, 0, 1) == 1;
        UsbMidiManager& usb = serverCore.usbMidi();
        if (!usb.isConnected()) {
            request->send(409, "application/json", "{\"erreur\":\"MIDI USB non demarre\"}");
            return;
        }
        const int64_t t0 = esp_timer_get_time();
        for (uint8_t k = 0; k < canaux; ++k) {
            if (nettoyer) {
                usb.sendControlChange((uint8_t)(canal + k), 123, 0);
            } else {
                usb.rafaleBanc(notes, (uint8_t)(canal + k), velocite, direct);
            }
        }
        const uint32_t duree = (uint32_t)(esp_timer_get_time() - t0);
        const unsigned messages = nettoyer ? canaux : 2u * notes * canaux;
        request->send(200, "application/json",
            String("{\"messages\":") + messages + ",\"direct\":" + (direct ? "true" : "false") +
            ",\"duree_us\":" + duree + "}");
    });

    /* ── LA CARTE DU TAS INTERNE ──────────────────────────────────────────
     * Le plus gros bloc contigu est le chiffre qui decide ; mais un chiffre ne
     * dit pas CE QUI le borne. Cette route parcourt le tas interne bloc par
     * bloc (heap_caps_walk) et rend, region par region, chaque bloc : decalage
     * depuis le debut de la region, taille, occupe (1) ou libre (0). Croisee
     * avec /api/diag/taches (adresse de chaque pile et de chaque TCB), elle dit
     * qui est ou. Lecteur : hardware/bench/memoire/tas.py. MESURES §150.
     *
     * Le releve est pris AVANT d'allouer quoi que ce soit pour la reponse, dans
     * des tampons en PSRAM : il ne deplace pas ce qu'il mesure. Le parcours
     * tient le verrou du tas — une section critique, interruptions masquees sur
     * ce coeur — le temps de ranger quelques centaines de blocs : un outil de
     * banc, jamais une sonde. */
    server.on("/api/diag/tas", HTTP_GET, [](AsyncWebServerRequest *request){
        struct Bloc { uint32_t adr; uint32_t taille; uint8_t occupe; uint8_t region; };
        struct Releve {
            enum { MAX_BLOCS = 2048, MAX_REGIONS = 8 };
            uint32_t debut[MAX_REGIONS], fin[MAX_REGIONS];
            int nRegions, nBlocs;
            bool tronque;
            Bloc blocs[MAX_BLOCS];
        };
        constexpr size_t TEXTE_MAX = Releve::MAX_BLOCS * 28 + 1024;
        Releve* r = (Releve*)heap_caps_calloc(1, sizeof(Releve), MALLOC_CAP_SPIRAM);
        char* texte = (char*)heap_caps_malloc(TEXTE_MAX, MALLOC_CAP_SPIRAM);
        if (!r || !texte) {
            heap_caps_free(r);
            heap_caps_free(texte);
            request->send(503, "application/json", "{\"erreur\":\"psram\"}");
            return;
        }
        const size_t gros = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
        const size_t libre = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
        const size_t mini = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
        heap_caps_walk(MALLOC_CAP_INTERNAL, [](walker_heap_into_t h, walker_block_info_t b, void* u) -> bool {
            Releve* r = static_cast<Releve*>(u);
            int reg = r->nRegions - 1;
            if (reg < 0 || r->debut[reg] != (uint32_t)h.start) {
                if (r->nRegions >= Releve::MAX_REGIONS) { r->tronque = true; return false; }
                reg = r->nRegions++;
                r->debut[reg] = (uint32_t)h.start;
                r->fin[reg] = (uint32_t)h.end;
            }
            if (r->nBlocs >= Releve::MAX_BLOCS) { r->tronque = true; return false; }
            Bloc& x = r->blocs[r->nBlocs++];
            x.adr = (uint32_t)(uintptr_t)b.ptr;
            x.taille = (uint32_t)b.size;
            x.occupe = b.used ? 1 : 0;
            x.region = (uint8_t)reg;
            return true;
        }, r);

        // Borne par construction (2 048 blocs de 18 caracteres au plus) ; la
        // garde tient quand meme : jamais d'ecriture au-dela du tampon.
        size_t n = 0;
        auto ecrire = [&](const char* fmt, auto... a) {
            if (n >= TEXTE_MAX - 1) return;
            const int k = snprintf(texte + n, TEXTE_MAX - n, fmt, a...);
            if (k > 0) n = (n + (size_t)k < TEXTE_MAX - 1) ? n + (size_t)k : TEXTE_MAX - 1;
        };
        ecrire("{\"gros\":%u,\"libre\":%u,\"mini\":%u,\"tronque\":%s,\"regions\":[",
               (unsigned)gros, (unsigned)libre, (unsigned)mini, r->tronque ? "true" : "false");
        for (int g = 0; g < r->nRegions; ++g) {
            ecrire("%s{\"d\":%lu,\"f\":%lu,\"blocs\":[", g ? "," : "",
                   (unsigned long)r->debut[g], (unsigned long)r->fin[g]);
            bool premier = true;
            for (int i = 0; i < r->nBlocs; ++i) {
                const Bloc& x = r->blocs[i];
                if (x.region != g) continue;
                ecrire("%s[%lu,%lu,%u]", premier ? "" : ",",
                       (unsigned long)(x.adr - r->debut[g]), (unsigned long)x.taille, (unsigned)x.occupe);
                premier = false;
            }
            ecrire("%s", "]}");
        }
        ecrire("%s", "]}");
        heap_caps_free(r);

        // Le texte vit en PSRAM jusqu'au dernier morceau envoye.
        std::shared_ptr<char> garde(texte, [](char* p) { heap_caps_free(p); });
        request->send(nidmi_reponse_tampon(request, "application/json", garde, n));
    });

    /* ── LES RESERVOIRS, DITS PAR LA CARTE ────────────────────────────────
     *
     * Trois reservoirs se remplissaient sans que rien ne le dise, chacun d'une
     * espece differente — et c'est pour ca qu'un seul chiffre ne suffisait pas :
     *
     *   NVS      — 20 480 o pour TOUT (WiFi, mDNS, OSC, noms des scripts, table
     *              CC, seuils du mux, et les configurations de broches). La
     *              carte accepte 1 900 o par broche et en tient 32 : trois fois
     *              la partition. La borne par broche est verifiee, le TOTAL ne
     *              l'etait nulle part.
     *   storage  — 1,56 Mo, mais alloue par bloc : un script de 30 octets en occupe
     *              plusieurs milliers. Un pourcentage d'octets rassure a tort ;
     *              c'est le NOMBRE DE FICHIERS qui bute en premier. D'ou les
     *              deux mesures cote a cote — l'ecart EST le surcout.
     *   reprises — le seul qu'on ne puisse pas dimensionner a la configuration
     *              (voir MappingEngine::statsReprises). Seize places pour toute
     *              la carte ; au-dela, un lag() ne partait pas, en silence.
     *
     * `?reset=1` ouvre une fenetre propre sur les reprises, comme pour la
     * gigue : remettre a zero AVANT la charge, lire APRES.
     *
     * Lecture seule et hors du chemin temps reel : cette route ne fait que
     * lire des compteurs et parcourir un repertoire. */
    /* LA SANTE, DECIDEE PAR LA CARTE. Lue UNE fois par l'app a la connexion ;
     * ensuite la carte annonce elle-meme chaque changement (« NIDMI_SANTE: »),
     * sans etre sondee. Causes separees par des virgules ; vide = rien a
     * signaler. La liste et ses seuils : NiDMI.cpp, « LA SANTE DE LA CARTE ». */
    server.on("/api/diag/sante", HTTP_GET, [](AsyncWebServerRequest *request){
        char causes[160];
        nidmi_santeTexte(nidmi_sante(), causes, sizeof causes);
        request->send(200, "application/json", String("{\"causes\":\"") + causes + "\"}");
    });

    /* THE STORAGE WALK, STEP BY STEP (bench, §240): the measure the board panel made, run
     * here in the web server as it was, each step said on the console before it is taken —
     * after a restart, /api/diag/avant names the step that hung. `max` bounds the steps (to
     * halve the walk), `info=1` counts the blocks first. Never during a concert. */
    server.on("/api/diag/walk", HTTP_GET, [](AsyncWebServerRequest *request){
        if (Live::refuse(request, "banc refuse : la carte est verrouillee (en jeu)")) return;
        const int max = request->hasParam("max") ? request->getParam("max")->value().toInt() : 1000;
        const bool info = request->hasParam("info") && request->getParam("info")->value() == "1";
        request->send(200, "application/json", ScriptStore::walkTrace(max > 0 ? max : 1000, info));
    });

    server.on("/api/diag/reservoirs", HTTP_GET, [](AsyncWebServerRequest *request){
        if (request->hasParam("reset")) {
            MappingEngine::reinitStatsReprises();
            UsbMidiManager::reinitStatsSortie();
            request->send(200, "application/json", "{\"reset\":true}");
            return;
        }
        String json = "{";

        /* NVS : les chiffres viennent du systeme (nvs_get_stats), pas d'un
         * comptage a nous. Une entree fait 32 octets — c'est la structure de
         * l'ESP-IDF, pas une constante du projet. */
        /* ── LE RESERVOIR LE PLUS CONTRAINT, ET CELUI QUI MANQUAIT ────────
         * Le PLUS GROS BLOC CONTIGU, pas le tas libre. La distinction est toute
         * la panne : mesure le 2026-09-12, une carte a 22 372 o LIBRES mais
         * 7 668 o de plus grand bloc repondait a chaque requete prise une par
         * une — et ne servait plus une page, parce qu'un navigateur en ouvre
         * trente de front. Les octets etaient la ; ils etaient en miettes.
         * Il se fragmente a chaque chargement de page (4 a 11 ko, §81) et ne se
         * defragmente JAMAIS : seul un redemarrage le rend. C'est donc le seul
         * chiffre qui PREDIT la panne, et il n'etait sur aucun ecran.
         * `min_ever` dit de combien on est passe pres sans le voir. */
        json += "\"tas\":{\"bloc_contigu\":"
              + String((unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
        json += ",\"libre\":"     + String((unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
        json += ",\"min_jamais\":" + String((unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
        json += ",\"plancher\":"  + String((unsigned)MidiRouter::PLANCHER_BLOC_CONTIGU);
        /* DEPUIS COMBIEN DE TEMPS LA CARTE TOURNE. Le tas n'est PAS stabilise
         * au demarrage : mesure le 2026-09-12, +1 s apres un redemarrage la
         * carte annonce 13 812 o de bloc contigu, +3 s 26 612. Lire le panneau
         * a ce moment-la fait croire au plancher alors que WiFi et lwIP
         * finissent de s'installer — faux positif constate, et alarmant pour
         * rien. L'app a besoin de savoir que la mesure est encore tiede. */
        json += ",\"uptime_ms\":" + String((unsigned long)millis()) + "},";

        nvs_stats_t st = {};
        if (nvs_get_stats(nullptr, &st) == ESP_OK) {
            json += "\"nvs\":{\"entrees_utilisees\":" + String((unsigned)st.used_entries);
            json += ",\"entrees_libres\":"  + String((unsigned)st.free_entries);
            json += ",\"entrees_total\":"   + String((unsigned)st.total_entries);
            json += ",\"espaces\":"         + String((unsigned)st.namespace_count);
            json += ",\"octets_par_entree\":32}";
        } else {
            json += "\"nvs\":null";          // le dire, plutot que d'inventer des zeros
        }

        /* From the index, never a walk (§240-241); null until its first walk is done. */
        const StorageIndex::Stats si = StorageIndex::stats();
        if (si.measured) {
            json += ",\"storage\":{\"fichiers\":" + String((unsigned)si.files);
            json += ",\"scripts\":"        + String((unsigned)si.scripts);
            json += ",\"octets_contenu\":" + String((unsigned)si.content);
            json += ",\"octets_utilises\":"+ String((unsigned)si.used);
            json += ",\"octets_total\":"   + String((unsigned)si.total) + "}";
        } else {
            json += ",\"storage\":null";
        }
        // La composition gardee pour l'app (§156) : recue, rendue, ecrite au silence.
        json += ",\"compo\":" + Compo::etatJson();
        // Ce qui attend le silence pour s'ecrire en flash (§157).
        json += ",\"ecritures_differees\":" + Differe::etatJson();

        uint16_t enCours = 0, maxVu = 0, capacite = 0; uint32_t refus = 0;
        MappingEngine::statsReprises(enCours, maxVu, refus, capacite);
        json += ",\"reprises\":{\"en_cours\":" + String((unsigned)enCours);
        json += ",\"max\":"      + String((unsigned)maxVu);
        json += ",\"refus\":"    + String((unsigned)refus);
        json += ",\"capacite\":" + String((unsigned)capacite) + "}";

        /* La sortie MIDI USB (MESURES §151) : notre file devant celle de
         * TinyUSB. `debordes` et `sans_hote` ne sont pas des pertes de
         * note-off — la reconciliation les rattrape (`relaches`). */
        UsbMidiManager::StatsSortie mu;
        UsbMidiManager::statsSortie(mu);
        json += ",\"midi_usb\":{\"envoyes\":" + String((unsigned long)mu.envoyes);
        json += ",\"attentes\":"  + String((unsigned long)mu.attentes);
        json += ",\"debordes\":"  + String((unsigned long)mu.debordes);
        json += ",\"sans_hote\":" + String((unsigned long)mu.sansHote);
        json += ",\"relaches\":"  + String((unsigned long)mu.relaches);
        json += ",\"max\":"       + String((unsigned)mu.fileMax);
        json += ",\"capacite\":"  + String((unsigned)mu.capacite) + "}";
        /* Le RTP sortant, depose puis emis par la boucle (§175) : ce que sa
         * file pleine a jete. */
        json += ",\"rtp_sortant\":{\"jetes\":" + String((unsigned long)MidiRouter::rtpJetes()) + "}";
        /* The CCs a script emitted whose local application was lost (§225): more distinct CCs
         * in one go than the router sets aside. Their MIDI output was not. */
        json += ",\"script_cc_lost\":" + String((unsigned long)g_midiRouter.ccEmisPerdus());
        json += ",\"input_notes_direct\":" + String((unsigned long)g_midiRouter.notesInputDirectes());   // §280
        /* L'OSC des scripts, depose puis emis par la boucle (§176). */
        uint32_t od = 0, oe = 0, oj = 0;
        ComponentManager::statsOscScripts(od, oe, oj);
        json += ",\"osc_scripts\":{\"deposes\":" + String((unsigned long)od)
              + ",\"emis\":" + String((unsigned long)oe) + ",\"jetes\":" + String((unsigned long)oj) + "}";

        /* La borne par broche, pour que le client n'ait pas a la recopier :
         * elle est deja publiee par /api/pins/caps, et deux copies d'un meme
         * nombre finissent toujours par diverger. On dit seulement ce qui
         * manquait — la partition qui les accueille TOUTES. */
        json += "}";
        request->send(200, "application/json", json);
    });

    /* ── LE BUS INTER-BLOCS, RENDU VISIBLE ────────────────────────────────
     * s("nom") ecrit ici, r("nom") y lit. C'est le SEUL lien entre un script de
     * broche et un script map — et il etait entierement invisible : quand ca ne
     * marchait pas, rien ne disait si l'ecriture avait eu lieu, sous quel nom,
     * ni avec quelle valeur. On cherchait donc dans les deux scripts a la fois,
     * sans moyen de trancher.
     *
     * Trois choses que la seule lecture du code ne donne pas :
     *   - le NOM tel qu'il est arrive ;
     *   - la VALEUR, qui dit l'echelle — in() rend 0..1, et un r() suivi d'un
     *     ctl.out() sort alors 0 ou 1, ce qui ressemble a « rien recu » ;
     *   - le NOMBRE d'entrees, partagees par toutes les broches et tous les
     *     maillons, et ce qui a ete REFUSE (§349 : 256 noms de 31 caracteres).
     * Lecture seule, hors du chemin temps reel. */
    server.on("/api/diag/registre", HTTP_GET, [](AsyncWebServerRequest *request){
        const int n = FluxRegistry::count();
        String json = "{\"n\":" + String(n)
                    + ",\"capacite\":" + String(FluxRegistry::CAPACITY)
                    + ",\"max_nom\":" + String(FluxRegistry::NAME_LENGTH)
                    + ",\"refus_plein\":" + String(FluxRegistry::refusedFull())
                    + ",\"refus_long\":" + String(FluxRegistry::refusedLong())
                    + ",\"entrees\":[";
        json.reserve(64 + n * 48);
        for (int i = 0; i < n; i++) {
            if (i) json += ",";
            json += "{\"nom\":\"" + nidmi_json_chaine(String(FluxRegistry::nameAt(i)))
                  + "\",\"valeur\":" + String(FluxRegistry::valueAt(i), 4) + "}";
        }
        json += "]}";
        request->send(200, "application/json", json);
    });

    server.on("/api/mapping/vocabulaire", HTTP_GET, [](AsyncWebServerRequest *request){
        request->send(200, "application/json", VOCABULAIRE_EMBARQUE_JSON);
    });

    /* ── Essai a blanc d'un script .nms ───────────────────────────────────
     * Execute un script sur un evenement DONNE et rend ce qu'il emettrait,
     * sans rien jouer ni envoyer. Deux usages :
     *   - mettre au point un mapping sans cabler de potentiometre ;
     *   - rejouer sur la CARTE la suite de conformite du banc
     *     (hardware/bench/nms/), qui ne tournait que sur le poste. C'est ce qui
     *     transforme « conforme au moteur web » en « conforme SUR LA CIBLE » —
     *     le banc hote compile avec un ersatz d'Arduino, pas avec le vrai.
     * L'etat de pipeline est le SIEN : essayer un script ne derange pas celui
     * qui tourne.                                                            */
    server.on("/api/mapping/essai", HTTP_POST, [](AsyncWebServerRequest *request){
        /* `in` et `raw` : les ENTREES du composant et leurs lectures natives,
         * en virgules. Elles ne passent plus par le registre — celui-ci est un
         * bus PARTAGE, et in(n)/raw.in(n) lisent ce que le composant donne. */
        static MappingEngine::Etat etats[8];
        auto par = [&](const char* n) -> String {
            return request->hasParam(n, true) ? request->getParam(n, true)->value() : String("");
        };
        /* Le texte du script doit SURVIVRE a la requete : un differe garde un
         * pointeur dessus et ne sera rejoue qu'a la requete suivante. On le
         * garde donc ici, et on oublie les reprises de l'ancien AVANT de le
         * remplacer — sinon on rejouerait sur de la memoire rendue. */
        static String scriptEssai;
        const String demande = par("script");
        const bool anew = par("reset") == "1";   // what the last trial held is forgotten, not closed
        if (demande != scriptEssai || anew) {
            MappingEngine::viderDifferes(scriptEssai.c_str(), anew);
            scriptEssai = demande;
        }
        if (anew) for (auto& e : etats) e.reinitialiser();
        /* The settings of its sequencers, as a link has them. */
        if (anew || request->hasParam("seq", true)) MappingEngine::setSequencers(etats, par("seq").c_str());
        // genre=reset : on remet a zero et on N'EXECUTE PAS. Sans ce
        // court-circuit, la requete de remise a zero jouait aussi un evenement
        // et faisait avancer toggle/seq/counter d'un cran avant meme le premier
        // cas — decalage constate en rejouant la suite sur la carte.
        if (par("genre") == "reset") {
            request->send(200, "application/json", "{\"reset\":true,\"out\":[]}");
            return;
        }

        MappingEngine::Evenement ev;
        const String genre = par("genre");
        const int a = par("a").toInt(), b = par("b").toInt(), c = par("c").toInt();
        if      (genre == "note")    { ev.type = MappingEngine::Evenement::NoteOn;    ev.a = a; ev.b = b; }
        else if (genre == "noteoff") { ev.type = MappingEngine::Evenement::NoteOff;   ev.a = a; ev.b = b; }
        else if (genre == "cc")      { ev.type = MappingEngine::Evenement::Cc;        ev.a = a; ev.b = b; }
        else if (genre == "bend")    { ev.type = MappingEngine::Evenement::Bend;      ev.valeur14 = a; }
        else if (genre == "touch")   { ev.type = MappingEngine::Evenement::Touch;     ev.a = a; }
        else if (genre == "ptouch")  { ev.type = MappingEngine::Evenement::PolyTouch; ev.a = a; ev.b = b; }
        else if (genre == "pgm")     { ev.type = MappingEngine::Evenement::Pgm;       ev.a = a; }
        // Les sources d'horloge : « tick » porte l'instant dans `a`, « init »
        // tire loadbang(). Sans elles, le banc ne pouvait pas prouver metro().
        else if (genre == "tick")    { ev.type = MappingEngine::Evenement::Tick; ev.instant = (uint32_t)a; }
        else if (genre == "init")    { ev.type = MappingEngine::Evenement::Init; }
        /* « osc » : un message OSC entrant, pour eprouver osc.in(). L'adresse
         * arrive en clair ; le premier argument est lu en FLOTTANT, un OSC ne
         * comptant pas en entiers de 0 a 127. */
        else if (genre == "osc") {
            ev.type = MappingEngine::Evenement::Osc;
            ev.reel = par("a").toFloat();
            snprintf(ev.adresse, sizeof ev.adresse, "%s", par("adresse").c_str());
        }
        else if (genre == "capteur") {
            ev.type = MappingEngine::Evenement::Capteur;
            snprintf(ev.origine, sizeof ev.origine, "essai");
            auto listeFlottants = [](const String& t, float* out, int max) -> int {
                int n = 0, i = 0;
                while (i <= (int)t.length() && n < max) {
                    int j = t.indexOf(',', i);
                    if (j < 0) j = t.length();
                    if (j > i) out[n++] = t.substring(i, j).toFloat();
                    i = j + 1;
                }
                return n;
            };
            float vs[MappingEngine::MAX_INLETS], rs[MappingEngine::MAX_INLETS];
            int nv = listeFlottants(par("in"), vs, MappingEngine::MAX_INLETS);
            if (!nv) { vs[0] = par("a").toFloat(); nv = 1; }
            const int nr = listeFlottants(par("raw"), rs, MappingEngine::MAX_INLETS);
            ev.nInlets = (uint8_t)nv;
            for (int i = 0; i < nv; i++) {
                ev.inlets[i] = vs[i];
                ev.raws[i]   = (i < nr) ? rs[i] : vs[i];
            }
        }
        else {
            request->send(400, "application/json",
                          "{\"status\":\"error\",\"message\":\"genre inconnu\"}");
            return;
        }
        if (ev.type != MappingEngine::Evenement::Capteur) ev.canal = (uint8_t)c;

        /* Rend une sortie OSC sous la meme forme que le banc hote :
         * les arguments en texte, a trois decimales, pour que deux moteurs qui
         * ne comptent pas dans le meme flottant restent comparables. */
        auto oscEnJson = [](const MappingEngine::Sortie& s) -> String {
            String args = String(s.reel, 3);
            for (int k = 0; k < s.nArgsSup; k++) args += "," + String(s.argsSup[k], 3);
            return String("{\"t\":\"osc\",\"a\":\"") + s.adresse
                 + "\",\"b\":\"" + args + "\",\"c\":" + String((int)s.hote) + "}";
        };
        MappingEngine::Sortie liste[MappingEngine::MAX_SORTIES];
        bool traite = false;
        // Un COMPOSANT n'a qu'UN slot d'etat pour tous ses pipelines (il vit
        // dans ComponentState, et il y a jusqu'a 64 composants). L'essai doit
        // donc en donner un seul lui aussi, sinon il repondrait mieux que la
        // realite et un script a deux « toggle() » paraitrait correct ici tout
        // en se marchant dessus sur la carte.
        const int slots = (genre == "capteur") ? 1 : 8;
        int n = MappingEngine::executer(scriptEssai.c_str(), ev, liste,
                                              MappingEngine::MAX_SORTIES, traite,
                                              etats, slots, /*horsLigne=*/true);
        /* Un battement vide aussi la file des DIFFERES — del(), makenote()...
         * Sans ca ces verbes seraient invisibles a l'essai : leur sortie ne
         * vient pas de l'appel qui les a rencontres, mais d'un battement
         * ulterieur. Le banc hote fait exactement pareil. */
        if (ev.type == MappingEngine::Evenement::Tick && n < MappingEngine::MAX_SORTIES)
            n += MappingEngine::battreDifferes(ev.instant, liste + n,
                                               MappingEngine::MAX_SORTIES - n,
                                               /*horsLigne=*/true);
        // PASSAGE : quand aucun pipeline n'a pris l'evenement en charge, il
        // ressort tel quel — c'est ce que fait MidiRouter a partir de `traite`,
        // et ce que fait le moteur web. La route le montre donc aussi, sans
        // quoi elle repondrait « rien » la ou la carte laisse passer.
        // Quirk du moteur web reproduit : pour une note, le canal est omis (0).
        String passage;
        if (!traite) {
            switch (ev.type) {
                case MappingEngine::Evenement::NoteOn:
                    passage = String("{\"t\":\"note\",\"a\":") + ev.a + ",\"b\":" + ev.b + ",\"c\":0}"; break;
                case MappingEngine::Evenement::NoteOff:
                    passage = String("{\"t\":\"noteoff\",\"a\":") + ev.a + ",\"b\":0,\"c\":0}"; break;
                case MappingEngine::Evenement::Cc:
                    passage = String("{\"t\":\"cc\",\"a\":") + ev.a + ",\"b\":" + ev.b + ",\"c\":" + ev.canal + "}"; break;
                case MappingEngine::Evenement::Bend:
                    passage = String("{\"t\":\"bend\",\"a\":") + ev.valeur14 + ",\"c\":" + ev.canal + "}"; break;
                case MappingEngine::Evenement::Touch:
                    passage = String("{\"t\":\"touch\",\"a\":") + ev.a + ",\"b\":0,\"c\":" + ev.canal + "}"; break;
                case MappingEngine::Evenement::PolyTouch:
                    passage = String("{\"t\":\"ptouch\",\"a\":") + ev.a + ",\"b\":" + ev.b + ",\"c\":" + ev.canal + "}"; break;
                case MappingEngine::Evenement::Pgm:
                    passage = String("{\"t\":\"pgm\",\"a\":") + ev.a + ",\"b\":0,\"c\":" + ev.canal + "}"; break;
                default: break;
            }
        }

        String j = String("{\"traite\":") + (traite ? "true" : "false") + ",\"out\":[";
        j += passage;
        for (int i = 0; i < n; i++) {
            if (i || passage.length()) j += ",";
            const MappingEngine::Sortie& o = liste[i];
            const char* t = "note";
            switch (o.type) {
                case MappingEngine::Sortie::Note:      t = "note";    break;
                case MappingEngine::Sortie::NoteOff:   t = "noteoff"; break;
                case MappingEngine::Sortie::Cc:        t = "cc";      break;
                case MappingEngine::Sortie::Bend:      t = "bend";    break;
                case MappingEngine::Sortie::Touch:     t = "touch";   break;
                case MappingEngine::Sortie::PolyTouch: t = "ptouch";  break;
                case MappingEngine::Sortie::Pgm:       t = "pgm";     break;
                case MappingEngine::Sortie::Print:     t = "print";   break;
                case MappingEngine::Sortie::Osc:       t = "osc";     break;
            }
            if (o.type == MappingEngine::Sortie::Osc)
                j += oscEnJson(o);
            else if (o.type == MappingEngine::Sortie::Bend)
                j += String("{\"t\":\"bend\",\"a\":") + o.valeur14 + ",\"c\":" + o.canal + "}";
            else
                j += String("{\"t\":\"") + t + "\",\"a\":" + o.a + ",\"b\":" + o.b
                   + ",\"c\":" + o.canal + "}";
        }
        j += "]}";
        request->send(200, "application/json", j);
    });

    /* ── Table CC -> parametre ────────────────────────────────────────────
     * Le CC learn vivait entierement dans le navigateur : il cessait des
     * qu'on le debranchait. La table vit maintenant dans la carte, en NVS.
     *
     * ORDRE : /api/midi/cc/learn AVANT /api/midi/cc — ESPAsyncWebServer fait
     * du prefixe, pas de l'exact, et le generique avalerait la commande
     * (meme piege que /api/cues, qui avait efface la liste des cues).       */
    /* LA TABLE DES CC EST CELLE DE LA COMPOSITION OUVERTE (cc.txt, §187) :
     * l'apprendre ou la remplacer est une ecriture dans une composition, que
     * l'app adresse (compo=N) comme les autres. */
    server.on("/api/midi/cc/learn", HTTP_POST, [](AsyncWebServerRequest *request){
        if (!compositionAttendue(request)) return;
        String cible;
        if (request->hasParam("cible", true)) cible = request->getParam("cible", true)->value();
        if (!cible.length()) {
            CcMap::desarmer();
            request->send(200, "application/json", "{\"status\":\"ok\",\"arme\":\"\"}");
            return;
        }
        // Bornes de la cible. Un parametre continu de moteur vit dans 0..1, un
        // parametre de script dans ce que declare son r("param",…) — c'est
        // l'app qui sait, elle les envoie. Sans elles on etalerait tout dans
        // 0..1 et « semitones » ne bougerait jamais que d'un demi-ton.
        float mn = 0.0f, mx = 1.0f;
        if (request->hasParam("min", true)) mn = request->getParam("min", true)->value().toFloat();
        if (request->hasParam("max", true)) mx = request->getParam("max", true)->value().toFloat();
        /* The group of the block it is learnt for (§222): the CC as that group's scripts leave it. */
        const int groupe = request->hasParam("groupe", true) ? request->getParam("groupe", true)->value().toInt() : 0;
        CcMap::armer(cible.c_str(), mn, mx, (uint8_t)constrain(groupe, 0, (int)AudioEngine::GROUP_MAX));
        request->send(200, "application/json",
                      String("{\"status\":\"ok\",\"arme\":\"") + cible + "\"}");
    });

    /* OSC LEARN (OscMap, §413): the card has no native OSC address — an address does what was learnt for it.
     * Two tables: the open composition's (osc.txt, addressed compo=N as every write to it) and the interface's
     * (sys.*, NVS). Not under /api/osc: ESPAsyncWebServer matches by prefix. A preparation: not a GESTE. */
    server.on("/api/osc-map", HTTP_GET, [](AsyncWebServerRequest *request){
        String j = "{\"composition\":\"" + nidmi_json_chaine(OscMap::text(false)) + "\"";
        j += ",\"interface\":\"" + nidmi_json_chaine(OscMap::text(true)) + "\"";
        j += ",\"armed\":\"" + nidmi_json_chaine(OscMap::armed()) + "\"";
        j += ",\"max\":" + String(OscMap::MAX) + "}";
        request->send(200, "application/json", j);
    });
    server.on("/api/osc-map", HTTP_POST, [](AsyncWebServerRequest *request){
        const bool iface = request->hasParam("lieu", true) && request->getParam("lieu", true)->value() == "interface";
        if (!iface && !compositionAttendue(request)) return;
        const String t = request->hasParam("table", true) ? request->getParam("table", true)->value() : "";
        int refused = 0;
        const int n = OscMap::setText(iface, t, refused);
        request->send(200, "application/json", "{\"status\":\"ok\",\"entries\":" + String(n)
                      + ",\"refused\":" + String(refused) + "}");
    });
    server.on("/api/osc-learn", HTTP_POST, [](AsyncWebServerRequest *request){
        const String target = request->hasParam("cible", true) ? request->getParam("cible", true)->value() : "";
        if (!target.length()) {
            OscMap::disarm();
            request->send(200, "application/json", "{\"status\":\"ok\",\"armed\":\"\"}");
            return;
        }
        if (!OscMap::isInterfaceTarget(target.c_str()) && !compositionAttendue(request)) return;
        float mn = 0.0f, mx = 1.0f;
        if (request->hasParam("min", true)) mn = request->getParam("min", true)->value().toFloat();
        if (request->hasParam("max", true)) mx = request->getParam("max", true)->value().toFloat();
        const int group = request->hasParam("groupe", true) ? request->getParam("groupe", true)->value().toInt() : 0;
        OscMap::arm(target.c_str(), mn, mx, (uint8_t)constrain(group, 0, (int)AudioEngine::GROUP_MAX));
        request->send(200, "application/json", "{\"status\":\"ok\",\"armed\":\"" + nidmi_json_chaine(target) + "\"}");
    });

    /* THE TRS MIDI (AMYboard, §348): its state, and its output standard, A or B.
     * POST type=A|B moves the output leg at once; kept at the silence. Not a gesture of play. */
    server.on("/api/midi/trs", HTTP_GET, [](AsyncWebServerRequest *request){
        request->send(200, "application/json", DinMidi::json());
    });
    server.on("/api/midi/trs", HTTP_POST, [](AsyncWebServerRequest *request){
        const String t = request->hasParam("type", true) ? request->getParam("type", true)->value() : "";
        if (!DinMidi::present()) {
            request->send(404, "application/json", "{\"status\":\"error\",\"message\":\"pas de MIDI TRS sur cette carte\"}");
            return;
        }
        if (t.length() != 1 || !DinMidi::setType(t[0])) {
            request->send(400, "application/json", "{\"status\":\"error\",\"message\":\"type : A ou B\"}");
            return;
        }
        request->send(200, "application/json", DinMidi::json());
    });

    /* THE AMYboard'S AUDIO INPUT (AudioIn.h): its state and peaks; `enabled` the option (at the
     * next start: it opens the I2S RX), `monitor` the test listening (no cue). */
    server.on("/api/audio/input", HTTP_GET, [](AsyncWebServerRequest *request){
        request->send(200, "application/json", AudioIn::json());
    });
    server.on("/api/audio/input", HTTP_POST, [](AsyncWebServerRequest *request){
        if (!Board::HAS_AUDIO_IN) {
            request->send(404, "application/json", "{\"status\":\"error\",\"message\":\"pas d'entree audio sur cette carte\"}");
            return;
        }
        bool restart = false;
        if (request->hasParam("enabled", true)) {
            const bool on = request->getParam("enabled", true)->value().toInt() != 0;
            restart = AudioIn::setWanted(on) && on != AudioIn::present();
        }
        if (request->hasParam("monitor", true)) {
            const bool on = request->getParam("monitor", true)->value().toInt() != 0;
            if (on && !AudioIn::present()) {
                request->send(409, "application/json", "{\"status\":\"error\",\"message\":\"entree audio fermee : l'activer, puis redemarrer\"}");
                return;
            }
            AudioIn::setMonitor(on);
        }
        String j = AudioIn::json();
        j.remove(j.length() - 1);
        j += restart ? ",\"restart\":true}" : ",\"restart\":false}";
        request->send(200, "application/json", j);
    });

    /* THE AMYboard'S CV JACKS (CvIo.h): the inputs and outputs in volts; POST out=1|2 volts=V sets
     * an output — a test of the jack (a script sets it with s("sys.cvout1", v)). */
    server.on("/api/cv", HTTP_GET, [](AsyncWebServerRequest *request){
        request->send(200, "application/json", CvIo::json());
    });
    server.on("/api/cv", HTTP_POST, [](AsyncWebServerRequest *request){
        if (!CvIo::outputsPresent()) {
            request->send(404, "application/json", "{\"status\":\"error\",\"message\":\"pas de sortie CV sur cette carte\"}");
            return;
        }
        const int out = request->hasParam("out", true) ? request->getParam("out", true)->value().toInt() : 0;
        if ((out != 1 && out != 2) || !request->hasParam("volts", true)) {
            request->send(400, "application/json", "{\"status\":\"error\",\"message\":\"out=1|2 et volts=…\"}");
            return;
        }
        CvIo::setOutput((uint8_t)(out - 1), request->getParam("volts", true)->value().toFloat());
        request->send(200, "application/json", CvIo::json());
    });

    server.on("/api/midi/cc", HTTP_GET, [](AsyncWebServerRequest *request){
        String json = "{\"table\":\"" + CcMap::texte() + "\"";
        json += ",\"arme\":\"" + String(CcMap::cibleArmee()) + "\"";
        json += ",\"max\":" + String(CcMap::MAX) + "}";
        request->send(200, "application/json", json);
    });

    server.on("/api/midi/cc", HTTP_POST, [](AsyncWebServerRequest *request){
        if (!request->hasParam("table", true)) {
            request->send(400, "application/json",
                          "{\"status\":\"error\",\"message\":\"parametre 'table' manquant\"}");
            return;
        }
        if (!compositionAttendue(request)) return;
        CcMap::setTexte(request->getParam("table", true)->value());
        request->send(200, "application/json",
                      String("{\"status\":\"ok\",\"table\":\"") + CcMap::texte() + "\"}");
    });

    server.on("/api/midi/cc", HTTP_DELETE, [](AsyncWebServerRequest *request){
        if (!compositionAttendue(request)) return;
        CcMap::vider();
        request->send(200, "application/json", "{\"status\":\"ok\",\"table\":\"\"}");
    });

    server.on("/api/audio/resume", HTTP_POST, [](AsyncWebServerRequest *request){
        AudioEngine::ouvrirSon();
        g_midiRouter.fixerTransport(true);   // l'horloge des scripts repart
        request->send(200, "application/json", "{\"status\":\"ok\"}");
    });

    /* THE CARD'S OUTPUT GAIN (§369): `gain` linear (0 = silent, 1 = as composed), the Dispositif's
     * strip for this card. A gesture of play (Live GESTES). Announced: NIDMI_OUTPUT:<gain>. */
    server.on("/api/audio/output", HTTP_POST, [](AsyncWebServerRequest *request){
        if (request->hasParam("gain", true)) {
            AudioEngine::setOutputGain(request->getParam("gain", true)->value().toFloat());
            char trame[32];
            snprintf(trame, sizeof trame, "NIDMI_OUTPUT:%.4f", AudioEngine::outputGain());
            nidmi_ws_pousser(trame);
        }
        request->send(200, "application/json", String("{\"status\":\"ok\",\"gain\":") + String(AudioEngine::outputGain(), 4) + "}");
    });
    server.on("/api/audio/output", HTTP_GET, [](AsyncWebServerRequest *request){
        request->send(200, "application/json", String("{\"gain\":") + String(AudioEngine::outputGain(), 4) + "}");
    });
    server.on("/api/audio/stop", HTTP_POST, [](AsyncWebServerRequest *request){
        // couperSon() ferme la porte de silence : un instrument qui ignore le
        // note-off (le LPG de Plaits gere l'extinction) ne se tait pas par les
        // note-off ci-dessous — la porte, si. Elle rouvre a la note
        // suivante (jeu live apres un STOP).
        AudioEngine::couperSon();
        g_midiRouter.fixerTransport(false);  // et l'horloge des scripts s'arrete
        for (int n = 0; n < 128; n++) AudioEngine::noteOff(0, (uint8_t)n);
        AudioEngine::testTone(0.0f, 0);
        request->send(200, "application/json", "{\"status\":\"ok\"}");
    });
}
