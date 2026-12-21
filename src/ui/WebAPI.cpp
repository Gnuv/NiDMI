#include "../server/ServerCore.h"
#include "../diag/HeapTrough.h"
#include "ui_index.h"
#include "ui_bundle.h"
#include "WebApp.h"
#include "../utils/PinMapper.h"
#include "../api/APICommon.h"
#include "../api/NetworkAPI.h"
#include "../api/RTPAPI.h"
#include "../api/UsbMidiAPI.h"
#include "../server/WebDebugConsole.h"
#include "../Globals.h"
#include "../server/ServerCallbacks.h"
#include "../components/ComponentRegistry.h"
#include "../processors/TouchProcessor.h"
#include <cstdio>
#include <Preferences.h>
#include <ESPAsyncWebServer.h>
#include <AsyncWebSocket.h>
#include <pgmspace.h>
#include <esp_heap_caps.h>

// Forward declarations pour les APIs
void setupPinAPI(AsyncWebServer& server);
void setupOSC_API(AsyncWebServer& server);
void setupCacheAPI(AsyncWebServer& server);
void setupComponentsAPI(AsyncWebServer& server);
void setupSystemAPI(AsyncWebServer& server);
void setupOtaAPI(AsyncWebServer& server);
void setupAudioAPI(AsyncWebServer& server);
void setupFichiersAPI(AsyncWebServer& server);
void setupInterfaceAPI(AsyncWebServer& server);
void setupTransportNotesAPI(AsyncWebServer& server);   // the transport notes (§215)
extern "C" void nidmi_announce_memory_now();           // NiDMI.cpp: the memory, to a tab that asked (§217)
void setupLiveAPI(AsyncWebServer& server);
void setupSyncAPI(AsyncWebServer& server);         // the shared clock (PROPOSITION_HORLOGE.md)
void setupLibraryAPI(AsyncWebServer& server);         // script models and presets (§249)

Preferences preferences;

// Fonction pour obtenir la configuration par défaut d'une pin
String getDefaultConfig(String pin) {
    // Pins analogiques (A0, A1, A2, ... A10) - dynamique selon le MCU
    if (pin.startsWith("A")) {
        PinMapper::detectMcu();
        uint8_t gpio = PinMapper::labelToGpio(pin.c_str());
        if (gpio != 255 && PinMapper::hasAdc(gpio)) {
            // Sur ESP32-S3, si la pin supporte le touch, proposer par défaut un Touch avec note incrémentée
            #if defined(CONFIG_IDF_TARGET_ESP32S3) || defined(ARDUINO_ESP32S3_DEV) || defined(ARDUINO_ESP32S3)
            if (PinMapper::hasTouch(gpio)) {
                int pinNum = pin.substring(1).toInt();
                int noteVal = 60 + pinNum; // A0 -> 60, A1 -> 61, etc.
                if (noteVal > 127) noteVal = 127;
                String config = "{\"role\":\"touch\",\"rtpMidiEnabled\":true,";
                config += "\"midiMessageType\":\"Note + Key Pressure\",";
                config += "\"midiNote\":" + String(noteVal) + ",\"midiChannel\":1,";
                // OSC en mode raw par défaut pour faciliter le calibrage
                config += "\"oscEnabled\":true,\"oscAddress\":\"/touch\",\"oscFormat\":\"raw\",";
                config += "\"dbgEnabled\":false,\"dbgHeader\":\"\"}";
                return config;
            }
            #endif

            // Sinon, comportement historique : potentiomètre CC avec CC basé sur l’index de pin
            int pinNum = pin.substring(1).toInt();
            int default_cc = pinNum + 1; // A0 -> CC1, A1 -> CC2, etc.
            if (default_cc > 127) default_cc = 127;

            String config = "{\"role\":\"potentiometer\",\"rtpMidiEnabled\":true,\"midiMessageType\":\"Control Change\",";
            config += "\"midiCc\":" + String(default_cc) + ",\"midiChannel\":1,";
            config += "\"filterIntensity\":5,\"oscEnabled\":true,\"oscAddress\":\"/ctl\",";
            config += "\"oscFormat\":\"float\",\"dbgEnabled\":false,\"dbgHeader\":\"\"}";
            return config;
        }
    }
    
    // Pins MUX (M0_0 à M1_15) - traiter comme potentiomètres
    if (pin.startsWith("M")) {
        // Extraire le numéro de mux et canal : M0_0 -> mux=0, ch=0
        int underscore_pos = pin.indexOf('_');
        if (underscore_pos > 0 && underscore_pos < pin.length() - 1) {
            int mux_id = pin.substring(1, underscore_pos).toInt();
            int channel = pin.substring(underscore_pos + 1).toInt();
            // CC par défaut : 1 + (mux_id * 16) + channel
            int default_cc = 1 + (mux_id * 16) + channel;
            if (default_cc > 127) default_cc = 127; // Limiter à 127
            
            String config = "{\"role\":\"potentiometer\",\"rtpMidiEnabled\":true,\"midiMessageType\":\"Control Change\",";
            config += "\"midiCc\":" + String(default_cc) + ",\"midiChannel\":1,";
            config += "\"filterIntensity\":5,\"oscEnabled\":true,\"oscAddress\":\"/ctl\",";
            config += "\"oscFormat\":\"float\",\"dbgEnabled\":false,\"dbgHeader\":\"\"}";
            return config;
        }
    }
    
    // Exemples dynamiques basés sur les composants disponibles
    // Chercher les composants pour générer des exemples
    const ComponentDefinition* buttonDef = ComponentRegistry::findById("button");
    const ComponentDefinition* ledDef = ComponentRegistry::findById("led");
    
    // Générer des exemples pour D0-D3 avec button
    if (buttonDef && (pin == "D0" || pin == "D1" || pin == "D2" || pin == "D3")) {
        int pinNum = pin.charAt(1) - '0';
        int noteVal = 60 + pinNum;
        String example = "{\"role\":\"button\",\"rtpMidiEnabled\":true,\"midiMessageType\":\"Note\",\"midiNote\":" + String(noteVal) + ",\"midiChannel\":1";
        if (buttonDef->formFieldCount > 0) {
            for (uint8_t i = 0; i < buttonDef->formFieldCount && i < MAX_FORM_FIELDS; i++) {
                const FormFieldDef& field = buttonDef->formFields[i];
                if (field.id && field.defaultValue) {
                    example += ",\"" + String(field.id) + "\":\"" + String(field.defaultValue) + "\"";
                }
            }
        }
        example += ",\"oscEnabled\":true,\"oscAddress\":\"/note\",\"oscFormat\":\"float\",\"dbgEnabled\":false,\"dbgHeader\":\"\"}";
        return example;
    }
    
    // Générer des exemples pour D7-D10 avec LED
    if (ledDef && (pin == "D7" || pin == "D8" || pin == "D9" || pin == "D10")) {
        int noteVal = 36;
        if (pin == "D8") noteVal = 37;
        else if (pin == "D9") noteVal = 38;
        
        String rtpType = "Note";
        String rtpParam = "\"midiNote\":" + String(noteVal);
        
        // Pour D10, utiliser CC
        if (pin == "D10") {
            rtpType = "Control Change";
            rtpParam = "\"midiCc\":10";
            // Chercher le message CC
            for (uint8_t i = 0; i < ledDef->midiMessageCount && i < MAX_MIDI_MESSAGES; i++) {
                if (ledDef->midiMessages[i].id && strcmp(ledDef->midiMessages[i].id, "cc") == 0) {
                    rtpType = ledDef->midiMessages[i].displayName ? ledDef->midiMessages[i].displayName : "Control Change";
                    break;
                }
            }
        }
        
        String example = "{\"role\":\"led\",\"rtpMidiEnabled\":true,\"midiMessageType\":\"" + rtpType + "\"," + rtpParam + ",\"midiChannel\":1";
        
        // Ajouter les formFields par défaut
        if (ledDef->formFieldCount > 0) {
            for (uint8_t i = 0; i < ledDef->formFieldCount && i < MAX_FORM_FIELDS; i++) {
                const FormFieldDef& field = ledDef->formFields[i];
                if (field.id) {
                    if (pin == "D10" && strcmp(field.id, "ledMode") == 0 && field.options) {
                        // Pour D10, utiliser "pwm" si disponible
                        String options = field.options;
                        if (options.indexOf("pwm") >= 0) {
                            example += ",\"ledMode\":\"pwm\"";
                        } else if (field.defaultValue) {
                            example += ",\"ledMode\":\"" + String(field.defaultValue) + "\"";
                        }
                    } else if (field.defaultValue) {
                        example += ",\"" + String(field.id) + "\":\"" + String(field.defaultValue) + "\"";
                    }
                }
            }
        }
        
        String oscAddr = (pin == "D10") ? "/ctl" : "/note";
        example += ",\"oscEnabled\":true,\"oscAddress\":\"" + oscAddr + "\",\"oscFormat\":\"float\",\"dbgEnabled\":false,\"dbgHeader\":\"\"}";
        return example;
    }
    
    // Bus
    if (pin == "SDA" || pin == "SCL" || pin == "I2C") return "{\"role\":\"I2C\",\"rtpMidiEnabled\":false,\"oscEnabled\":true,\"oscAddress\":\"/ctl\",\"dbgEnabled\":false,\"dbgHeader\":\"\"}";
    if (pin == "MOSI" || pin == "MISO" || pin == "SCK" || pin == "SPI") return "{\"role\":\"SPI\",\"rtpMidiEnabled\":false,\"oscEnabled\":true,\"oscAddress\":\"/ctl\",\"dbgEnabled\":false,\"dbgHeader\":\"\"}";
    if (pin == "TX" || pin == "RX") return "{\"role\":\"UART\",\"rtpMidiEnabled\":false,\"oscEnabled\":true,\"oscAddress\":\"/ctl\",\"dbgEnabled\":false,\"dbgHeader\":\"\"}";
    
    // Défaut
    return "{\"role\":\"button\",\"rtpMidiEnabled\":true,\"midiMessageType\":\"Note\",\"midiNote\":60,\"midiChannel\":1,\"btnMode\":\"pulse\",\"btnPulseTiming\":\"release\",\"oscEnabled\":true,\"oscAddress\":\"/note\",\"dbgEnabled\":false,\"dbgHeader\":\"\"}";
}

#include "../audio/AudioEngine.h"
#include "../midi/MidiRouter.h"
#include "../config/Live.h"      // le verrou du jeu : la garde HTTP, et la calibration par WebSocket (§197)

void onWsEvent(AsyncWebSocket *server, AsyncWebSocketClient *client, AwsEventType type, void *arg, uint8_t *data, size_t len) {
    if (type == WS_EVT_CONNECT) {
        Serial.println("WebSocket client connected");
        /* LE REGISTRE DES ONGLETS, tenu ici, dans la tache qui ajoute et retire
         * les clients : personne d'autre ne parcourt plus la liste de la
         * bibliotheque. Voir ServerCore.h, « LES ONGLETS » (MESURES §171). */
        nidmi_ws_client_arrive(client);
    } else if (type == WS_EVT_DISCONNECT) {
        Serial.println("WebSocket client disconnected");
        nidmi_ws_client_parti(client);   // ses abonnements partent avec lui, pas ceux des autres (§200)
    } else if (type == WS_EVT_DATA) {
        AwsFrameInfo *info = (AwsFrameInfo*)arg;
        if (!info || info->opcode != WS_TEXT) return;
        // Frame texte complète (1er fragment) — ne pas exiger info->len==len (certaines stacks divergent)
        if (!(info->final && info->index == 0)) return;
        if (!data || len == 0) return;

        String message;
        message.reserve(len);
        for (size_t i = 0; i < len; i++) {
            message += (char)data[i];
        }

        /* CE QUE L'ONGLET DIT DE LUI (MESURES §199) : « CLIENT:<jeton>|<nom>|<mode>|
         * <visible>|<rev> ». Il n'y a rien a repondre : la carte retient, et dit a
         * tous que la liste a change. Un jeton SEUL (« CLIENT:<jeton> ») rattache cette
         * socket a sa page sans rien dire d'autre : celle de la console d'io.js (§203). */
        if (message.startsWith("CLIENT:")) {
            if (client) nidmi_ws_client_etat(client->id(), message.c_str() + 7);
            return;
        }

#if NIDMI_WEB_DEBUG_CONSOLE
        if (message.startsWith("DEBUG_CONSOLE:")) {
            nidmi_web_debug_handle_ws_text(client, message);
            return;
        }
#endif

        /* Notes jouées depuis l'interface — clavier à l'écran ou MIDI entrant.
         *
         * Pourquoi le WebSocket et pas une route HTTP : une requête par note,
         * c'est exactement la charge concurrente qui creuse le tas de la carte
         * (plancher mesuré à 1 348 o, hardware/bench/MESURES.md §10), et la
         * latence relevée allait de 0,27 à 2,4 s sous charge — injouable. Ici,
         * une seule connexion, aucune allocation par note.
         *
         * Format, aligné sur les préfixes déjà en place :
         *   NOTE_ON:<note>,<velocite>     NOTE_OFF:<note>
         *   CC:<controleur>,<valeur>
         * Volontairement sans accusé de réception : une note perdue vaut mieux
         * qu'un aller-retour sur le chemin temps réel. */
        // A browser-attached MIDI controller retains its member channel on the card.
        if (message.startsWith("MIDI:")) {
            int status, a, b;
            if (sscanf(message.c_str() + 5, "%3d,%3d,%3d", &status, &a, &b) != 3 ||
                status < 0x80 || status >= 0xF0 || a < 0 || a > 127 || b < 0 || b > 127) return;
            const uint8_t c = (uint8_t)((status & 15) + 1);
            switch (status & 0xF0) {
            case 0x80: g_midiRouter.noteEntrante(c, a, b, true); break;
            case 0x90: g_midiRouter.noteEntrante(c, a, b, b == 0); break;
            case 0xA0: g_midiRouter.polytouchEntrant(c, a, b); break;
            case 0xB0: g_midiRouter.ccEntrant(c, a, b); break;
            case 0xD0: g_midiRouter.touchEntrant(c, a); break;
            case 0xE0: g_midiRouter.bendEntrant(c, (int16_t)((b << 7 | a) - 8192)); break;
            }
            return;
        }
        if (message.startsWith("NOTE_ON:")) {
            const String corps = message.substring(8);
            const int v = corps.indexOf(',');
            const int note = (v > 0 ? corps.substring(0, v) : corps).toInt();
            const int velo = (v > 0 ? corps.substring(v + 1).toInt() : 100);
            const int c = v >= 0 ? corps.indexOf(',', v + 1) : -1;
            const int canal = c >= 0 ? corps.substring(c + 1).toInt() : 1;
            if (note >= 0 && note <= 127 && canal >= 1 && canal <= 16) {
                g_midiRouter.noteEntrante((uint8_t)canal, (uint8_t)note, (uint8_t)constrain(velo, 1, 127), false);
            }
            return;
        }
        if (message.startsWith("NOTE_OFF:")) {
            const int note = message.substring(9).toInt();
            const int c = message.indexOf(',', 9);
            const int canal = c >= 0 ? message.substring(c + 1).toInt() : 1;
            if (note >= 0 && note <= 127 && canal >= 1 && canal <= 16)
                g_midiRouter.noteEntrante((uint8_t)canal, (uint8_t)note, 0, true);
            return;
        }

        /* CC:<controleur>,<valeur> — meme chemin que le CC d'un controleur
         * branche en USB : table CcMap, apprentissage compris. Sans ce
         * message, la seule facon d'apprendre un CC etait d'avoir du materiel
         * sous la main, et le point d'entree unique n'en etait pas un pour
         * l'app. Meme parti pris que les notes : aucun accuse de reception. */
        if (message.startsWith("CC:")) {
            const String corps = message.substring(3);
            const int v = corps.indexOf(',');
            const int cc  = (v > 0 ? corps.substring(0, v) : corps).toInt();
            const int val = (v > 0 ? corps.substring(v + 1).toInt() : 0);
            if (cc >= 0 && cc <= 127)
                g_midiRouter.ccEntrant(1, (uint8_t)cc, (uint8_t)constrain(val, 0, 127));
            return;
        }

        /* Le suivi des broches (la telemetrie du monitoring SVG), PAR ONGLET
         * (MESURES §200) : il tourne tant qu'un onglet le demande, et sa
         * telemetrie ne va qu'aux onglets qui l'ont demande. La reponse dit
         * l'etat de CET onglet. */
        /* THE LOAD OF THE TWO CORES (§210): this tab wants it in its menu bar. The card
         * sends NIDMI_CPU:<core 0>,<core 1> once a second to the tabs that asked. */
        if (message.startsWith("CPU_LOAD:")) {
            if (client) nidmi_ws_abonner(client->id(), NIDMI_ABO_CHARGE, message.substring(9) == "1");
            /* ... and NIDMI_MEM, who holds the memory (§217): at once, not at its next change. */
            if (message.substring(9) == "1") nidmi_announce_memory_now();
            return;
        }
        /* THE HEALTH LOG (§362): this tab shows Régler → Santé. NIDMI_HEALTH once a second. */
        if (message.startsWith("HEALTH:")) {
            if (client) nidmi_ws_abonner(client->id(), NIDMI_ABO_HEALTH, message.substring(7) == "1");
            return;
        }
        if (message.startsWith("PIN_MONITORING:")) {
            const bool oui = (message.substring(15) == "1");
            if (client) {
                nidmi_ws_abonner(client->id(), NIDMI_ABO_BROCHES, oui);
                client->text(String("PIN_MONITORING_STATE:") + (oui ? "1" : "0"));
            }
            return;
        }


        // Commande globale de calibration touch (toutes les baselines)
        if (message == "TOUCH_CALIBRATE_ALL") {
            /* VERROUILLEE (§197) : recalibrer change ce que les capteurs disent —
             * de la structure, pas un geste de jeu. Ignoree, et le client est
             * prevenu que la carte est verrouillee. */
            if (Live::verrouille()) { if (client) client->text("NIDMI_LIVE:1"); return; }
            TouchProcessor::resetAllBaselines();
            client->text("TOUCH_CALIBRATE_DONE");
            return;
        }
        
        if (message.startsWith("PIN_CLICKED:")) {
            String pin = message.substring(12);
            
            // Vérifier NVS (compatible avec système existant)
            preferences.begin("nidmi", true);
            String key = "pin_" + pin;
            String config = preferences.getString(key.c_str(), "");
            
            // Pour les pins de bus, chercher aussi sous le label du bus
            if (config.length() == 0) {
                if (pin == "MOSI" || pin == "MISO" || pin == "SCK") {
                    config = preferences.getString("pin_SPI", "");
                    if (config.length() > 0) pin = "SPI";
                } else if (pin == "SDA" || pin == "SCL") {
                    config = preferences.getString("pin_I2C", "");
                    if (config.length() > 0) pin = "I2C";
                }
            }
            preferences.end();
            
            if (config.length() > 0) {
                // Config trouvée → Envoyer config NVS
                String msg = "PIN_CONFIG:" + pin + ":" + config;
                client->text(msg);
            } else {
                // Pas de config → Envoyer valeurs par défaut complètes
                String defaultConfig = getDefaultConfig(pin);
                String msg = "PIN_CONFIG:" + pin + ":" + defaultConfig;
                client->text(msg);
            }
        }
    }
}

/* Serves a file of the embedded app (its partition, WebApp.h), streamed in chunks. */
/* validerAuBout : poser la preuve de vie du garde-fou de boot QUAND LE DERNIER
   OCTET DU CORPS a été remis à la pile TCP — pas à l'arrivée de la requête.
   La distinction n'est pas théorique : mesuré le 2026-09-03, une carte avec
   un moteur lourd résident ACCEPTE la connexion et parse la requête, puis n'arrive
   jamais à écouler les 17 933 o (60 s, zéro octet reçu). Valider à l'entrée du
   gestionnaire déclarait donc saine une config qui ne sert rien — le garde-fou
   ne protégeait de rien. */
/* Politique de cache.
   « no-cache » n'a PAS suffi : il autorise le navigateur à garder la copie et à
   REVALIDER, et certains (Opera, constaté) servent quand même du périmé — au
   point qu'après un flash l'utilisateur continuait d'exécuter l'ancien
   JavaScript sans aucun moyen simple de s'en apercevoir. Sur une carte qu'on
   reflashe sans arrêt, c'est un piège permanent.
   Donc : « no-store » pour le CODE de l'app (html/js/css/json) — jamais gardé,
   toujours frais. Les POLICES, elles, ne changent jamais et pèsent 91 ko : on
   les laisse en cache long, sinon chaque rechargement les retélécharge pour
   rien. */
static const char* _politiqueCache(const String& chemin){
  if (chemin.endsWith(".woff2") || chemin.endsWith(".woff"))
    return "public, max-age=31536000, immutable";
  return "no-store";
}

/* The app's files now come from its partition, mapped (WebApp.h, MESURES §389): read through the
   flash cache as the PROGMEM was. The ETag names the content's hash, not the place and size. */
static void _sertArchiveApp(AsyncWebServerRequest *request, const String& chemin,
                            bool validerAuBout = false){
    WebApp::File f;
    uint32_t idx = 0;
    if (!WebApp::find(chemin.c_str(), f, idx)) {
        request->send(404, "text/plain; charset=utf-8", "Not found: " + chemin);
        return;
    }
    String etag = "\"" + String(WebApp::hashTag()) + "-" + String(idx) + "\"";
    // Le 304 n'est offert QUE pour ce qui est réellement cacheable (les
    // polices). Pour le code de l'app on répond toujours 200 avec le contenu :
    // un navigateur qui aurait gardé une copie malgré no-store ne doit pas
    // pouvoir se la faire confirmer. C'est la deuxième moitié du correctif —
    // sans elle, un If-None-Match suffisait à ressusciter l'ancien code.
    const bool cacheable = (String(_politiqueCache(chemin)) != "no-store");
    if (cacheable && request->header("If-None-Match") == etag) {
        AsyncWebServerResponse *rep = request->beginResponse(304);
        rep->addHeader("ETag", etag);
        rep->addHeader("Cache-Control", _politiqueCache(chemin));
        request->send(rep);
        // Un 304 est une réponse servie : le navigateur a l'app en cache et la
        // carte a tenu son bout. Ça compte comme preuve de vie.
        if (validerAuBout) AudioEngine::validerConfigBoot();
        return;
    }
    const uint8_t* donnees = f.data;
    const size_t taille = f.size;
    AsyncWebServerResponse *rep = request->beginResponse(f.type, taille,
        [donnees, taille, validerAuBout](uint8_t *buffer, size_t maxLen, size_t index) -> size_t {
            size_t aEcrire = (taille - index < maxLen) ? (taille - index) : maxLen;
            if (aEcrire > 0) memcpy(buffer, donnees + index, aEcrire);
            // Dernier morceau du corps : la réponse est entièrement écoulée.
            // validerConfigBoot() n'écrit que la mémoire RTC (§157) :
            // appelable d'async_tcp.
            if (validerAuBout && aEcrire > 0 && index + aEcrire >= taille) {
                AudioEngine::validerConfigBoot();
                HeapTrough::mark("page served");
            }
            return aEcrire;
        });
    if (f.gz) rep->addHeader("Content-Encoding", "gzip");
    rep->addHeader("Cache-Control", _politiqueCache(chemin));
    rep->addHeader("ETag", etag);
    request->send(rep);
}

/* LA PAGE DE SECOURS, extraite en fonction : elle est servie par « /secours »
 * ET par « / » quand la memoire ne permet plus l'interface complete.
 *
 * ── ELLE COMPTE COMME PREUVE DE VIE ────────────────────────────────────────
 * Elle ne comptait pas, et la carte s'en est rendue MUETTE.
 *
 * La boucle, mesuree de bout en bout :
 *     demarrage avec audio      10 228 o de bloc contigu
 *     un chargement d'app    ->  7 668 o   (les ~70 fichiers du navigateur)
 *     « / » sert alors          cette page-ci, pas l'app
 *     et cette page             n'appelait JAMAIS validerConfigBoot()
 *  -> le compteur de boot       ne pouvait plus jamais retomber a zero
 *  -> au 3e demarrage           le garde-fou coupait l'audio
 *
 * Constate sur la carte : reset_reason PANIQUE, boot_attempts 3,
 * boot_disabled true, started false. L'issue de secours ne comptait pas
 * comme une sortie.
 *
 * Or ce que le garde-fou cherche a garantir, il le dit lui-meme : « la carte
 * demarre nue, JOIGNABLE, FLASHABLE ». Si cette page part, la carte est
 * joignable et flashable — le garde-fou n'a plus rien a proteger, et se taire
 * lui faisait couper le son. Il coupait l'AUDIO pour une famine causee par le
 * SERVEUR WEB, l'inverse exact de l'ordre du projet.
 *
 * Depuis le §157, le garde-fou ne compte plus les demarrages sans page, mais
 * les PLANTAGES consecutifs (memoire RTC) : une famine qui ne plante pas ne le
 * declenche plus du tout. Cette page reste une preuve de vie — elle remet le
 * compteur a zero.
 *
 * ── ET LA PREUVE EST SUR LE DERNIER MORCEAU DU CORPS ───────────────────────
 * Pas a l'entree du gestionnaire. Cette faute a DEJA ete commise ici (§20,
 * piege 2) : une carte affamee accepte la connexion et parse la requete, mais
 * n'ecoule jamais le corps — « le gestionnaire s'est execute » ne prouve pas
 * « la page est sortie ». La page passe donc par un flux a rappel, comme
 * l'archive, pour qu'on sache QUAND elle est partie. */
/* Builds NCM : WiFi allume et son charge, la carte manque de memoire pour
 * l'interface complete (7 668 o contre 8 192, MESURES §147) — c'est le cable
 * qui la sert, la bascule « cable prioritaire » coupant alors le WiFi. La
 * page de secours le dit a qui arrive par le WiFi. */
#if defined(NIDMI_USB_NET) && NIDMI_USB_NET
#define SECOURS_CABLE \
    "<p><b>Par le cable USB</b>, l'interface complete se sert a l'adresse du cable :\n" \
    "<code>http://10.x.y.1</code>, ou l'ordinateur a recu <code>10.x.y.2</code>.\n" \
    "Le cable vivant coupe le WiFi (reglage <i>cable prioritaire</i>), et c'est ce qui\n" \
    "rend a la carte la memoire qu'il lui faut.</p>\n"
#else
#define SECOURS_CABLE ""
#endif

static const char SECOURS_HTML[] =
    "<!doctype html><meta charset=utf-8><title>NiDMI - secours</title>\n"
    "<meta name=viewport content=\"width=device-width,initial-scale=1\">\n"
    "<style>body{background:#1a1a1a;color:#ddd;font:14px/1.5 system-ui,sans-serif;margin:0;padding:20px;max-width:34em}\n"
    "h1{font-size:17px;margin:0 0 4px}p{margin:10px 0}code{color:#8cf}\n"
    "b{color:#fb4}button{font:inherit;padding:10px 14px;margin:6px 6px 0 0;border:1px solid #555;\n"
    "background:#333;color:#eee;border-radius:6px;cursor:pointer}button:hover{background:#444}\n"
    "#e{margin:14px 0;padding:10px;background:#222;border-left:3px solid #666;white-space:pre-wrap}</style>\n"
    "<h1>NiDMI &mdash; page de secours</h1>\n"
    "<p>Cette page tient en un kilo-octet. Elle se sert <b>meme quand l'interface\n"
    "complete ne se sert plus</b> &mdash; c'est tout son objet.</p>\n"
    "<div id=e>lecture de l'etat...</div>\n"
    "<p id=w></p><p><input type=file id=f accept=.webapp> <button onclick=env()>Envoyer l'app</button></p>\n"
    "<p><button onclick=dech()>Redemarrer a vide</button>\n"
    "<button onclick=reb()>Redemarrer</button>\n"
    "<button onclick=lev()>Deverrouiller</button></p>\n"
    "<p>Verrouillee (en jeu), la carte refuse de redemarrer : deverrouiller d'abord.</p>\n"
    "<p>A vide : la carte redemarre sans le son, ce qui lui rend la memoire d'un seul\n"
    "tenant dont le serveur web a besoin. <b>Pour ce seul demarrage</b> : le son\n"
    "revient au suivant. La composition n'est pas touchee : elle vit en flash.</p>\n"
    SECOURS_CABLE
    "<script>\n"
    "const E=document.getElementById('e');\n"
    "async function etat(){try{const d=await(await fetch('/api/audio/status',{cache:'no-store'})).json();\n"
    "E.textContent='moteur '+d.engine\n"
    "+'\\nplus gros bloc libre : '+d.heap_largest_block+' o'\n"
    "+(d.heap_largest_block<8192?'\\n\\nEN DESSOUS DE 8192 : l interface complete ne se sert pas.':'\\n\\nAssez pour servir l interface complete.')\n"
    "+(d.verrouillee?'\\n\\nVERROUILLEE (en jeu) : elle refuse de redemarrer.':'')\n"
    "+(d.redemarrage_demande_par?'\\n\\nDernier redemarrage demande par : '+d.redemarrage_demande_par:'');}\n"
    "catch(e){E.textContent='carte muette';}}\n"
    "async function attendre(){E.textContent='redemarrage...';\n"
    "for(let i=0;i<20;i++){await new Promise(r=>setTimeout(r,500));\n"
    "const c=new AbortController();const t=setTimeout(()=>c.abort(),1200);\n"
    "try{await fetch('/api/status',{cache:'no-store',signal:c.signal});}catch(e){clearTimeout(t);break;}clearTimeout(t);}\n"
    "for(let i=0;i<60;i++){await new Promise(r=>setTimeout(r,500));\n"
    "const c=new AbortController();const t=setTimeout(()=>c.abort(),1200);\n"
    "try{const r=await fetch('/api/status',{cache:'no-store',signal:c.signal});clearTimeout(t);\n"
    "if(r.ok){await new Promise(r=>setTimeout(r,3000));return etat();}}catch(e){clearTimeout(t);}}\n"
    "E.textContent='la carte n est pas revenue. Verifier son alimentation.';}\n"
    "function red(c){return fetch('/api/system/reboot',{method:'POST',\n"
    "headers:{'Content-Type':'application/x-www-form-urlencoded'},body:c}).catch(function(){});}\n"
    "async function dech(){const r=await red('par=secours&vide=1');if(r&&r.status==423){etat();return;}attendre();}\n"
    "async function reb(){const r=await red('par=secours');if(r&&r.status==423){etat();return;}attendre();}\n"
    "async function lev(){await fetch('/api/live',{method:'POST',\n"
    "headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'etat=off&par=secours'}).catch(function(){});etat();}\n"
    "const W=document.getElementById('w');\n"
    "const WS={absent:'Pas de partition pour l app : cette carte attend sa nouvelle table, par l USB.',\n"
    "empty:'L app n est pas sur la carte (jamais ecrite, ou une ecriture interrompue) : envoyer un fichier .webapp.',\n"
    "corrupt:'L app de la carte est abimee : envoyer un fichier .webapp.',checking:'Verification de l app...',\n"
    "ok:'L app est en place : <a href=/>l ouvrir</a>.','other-firmware':'L app est en place : <a href=/>l ouvrir</a>.'};\n"
    "async function app(){try{const d=await(await fetch('/api/status',{cache:'no-store'})).json();\n"
    "W.innerHTML='App : '+(WS[d.webapp]||d.webapp)+(d.app_version&&d.app_version!='absent'?' ('+d.app_version+')':'');\n"
    "if(d.webapp==='checking')setTimeout(app,500);}catch(e){}}\n"
    "async function env(){const f=document.getElementById('f').files[0];if(!f)return;W.textContent='envoi...';\n"
    "try{const r=await fetch('/api/webapp',{method:'POST',headers:{'Content-Type':'application/octet-stream'},body:f});\n"
    "const j=await r.json();W.textContent=j.status==='ok'?'app '+j.app_version+' en place':'refuse : '+(j.error||r.status);\n"
    "if(j.status==='ok')setTimeout(app,500);}catch(e){W.textContent='envoi echoue';}}\n"
    "etat();app();\n"
    "</script>";

static void _sertSecours(AsyncWebServerRequest *request){
    const size_t taille = sizeof(SECOURS_HTML) - 1;
    AsyncWebServerResponse *rep = request->beginResponse("text/html; charset=utf-8", taille,
        [taille](uint8_t *buffer, size_t maxLen, size_t index) -> size_t {
            const size_t aEcrire = (taille - index < maxLen) ? (taille - index) : maxLen;
            if (aEcrire > 0) memcpy(buffer, SECOURS_HTML + index, aEcrire);
            /* Dernier morceau : le corps est entierement ecoule. N'ecrit que
               la memoire RTC (§157) : appelable d'async_tcp. */
            if (aEcrire > 0 && index + aEcrire >= taille)
                AudioEngine::validerConfigBoot();
            return aEcrire;
        });
    rep->addHeader("Cache-Control", "no-store");
    request->send(rep);
}

void setupWebAPI(AsyncWebServer& server, AsyncWebSocket& ws) {
    /* LA GARDE DU JEU, AVANT TOUTE ROUTE (MESURES §197). Le premier handler
     * qui reconnait une requete la prend : posee la premiere, elle refuse tout
     * ce qui ecrit — hors les gestes de jeu — tant que la carte est verrouillee,
     * avant que le corps ou le televersement n'atteigne un gestionnaire. */
    Live::installerGarde(server);

    /* The app's partition, mapped once; its hash checked by the storage task (core 0). */
    WebApp::begin();

    /* ── L'application NiDMI (nidmi.html + css/ + js/), embarquée ────────────
       GÉNÉRÉE par scripts/cartes/embarquer-app.py (dépôt nidmi) : fichiers
       gzippés dans la partition `webapp` (§389), servis tels quels (Content-Encoding: gzip). C'est
       l'étape 1c de CONVERGENCE_NIDMI.md §10 — une seule origine sert l'app
       ET l'API, donc plus de question CORS. Le streaming par chunks évite
       toute copie heap : le plus gros fichier ne coûte que son tampon. */
    server.on("/", HTTP_GET, [](AsyncWebServerRequest *request){
        /* Preuve de vie du garde-fou de boot : servir l'interface est
           exactement ce que le chargement d'un process peut empêcher (il prend
           le dernier gros bloc contigu et AsyncTCP n'a plus de tampons). Y
           arriver déclare donc la config du boot saine. Ne fait que poser un
           drapeau — l'écriture NVS a lieu dans nidmi_loop(). */
        /* L'APP EMBARQUEE EST UN SEUL DOCUMENT. nidmi.html, css/ et js/ sont
         * fusionnes a la generation de l'archive (embarquer-app.py) : ils n'y
         * sont plus, et il n'y a donc rien a choisir ici. La branche « mono
         * s'il y est, sinon nidmi » a vecu le temps de la mesure (§115) ; la
         * garder decrirait un etat qui n'existe plus.
         * Si l'archive ne porte pas mono.html, _sertArchiveApp rend un 404 qui
         * NOMME le chemin manquant — diagnostic immediat, pas de repli muet. */
        /* ── SERVIR A MOITIE EST PIRE QUE NE PAS SERVIR ─────────────────────
         * Avec un moteur resident le plus gros bloc contigu tombe a ~7 700 o.
         * On commencait quand meme a emettre, et le flux CALAIT en route : le
         * navigateur affichait une page a moitie chargee, figee, sans rien dire.
         * Vecu par l'utilisateur — « je n'arrive pas sur la page de secours,
         * mais sur un chargement partiel qui bloque ».
         *
         * On tranche donc AVANT d'ouvrir le robinet. Reste a savoir OU.
         *
         * Premier jet : RESERVE_SERVICE, 12 000 o — le chiffre que le firmware
         * s'impose pour le service web. TROP PRUDENT, et constate au point
         * d'etape : avec l'echantillonneur resident (14 324 a froid) et un banc
         * passe dessus, le bloc descend a 11 252 et « / » rendait la page de
         * secours sur une carte parfaitement capable de servir l'app. Une garde
         * qui se declenche sur un etat sain est une panne qu'on fabrique.
         *
         * MESURE DIRECTE, en contournant la garde par /mono.html :
         *     8 692 o  ->  502 359 o servis en 1,0 s, TROIS FOIS de suite  ✅
         *     7 668 o  ->  3,74 s une fois, jamais l'autre                 ❌
         * Le seuil est donc pose a 8 192 : dans la bande mesuree, au-dessus du
         * dernier echec et sous la premiere reussite.
         *
         * Et on ne rend PAS une erreur : on rend la page de secours, celle qui
         * passe. Recharger « / » quand la carte est saturee amene donc la ou il
         * y a un bouton pour s'en sortir, sans avoir a connaitre son adresse. */
        if (heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) < 8192) {
            _sertSecours(request);
            return;
        }
        /* No app to serve — no partition (the old table), never written, interrupted, damaged, or its
           hash still being checked: the rescue page says which, and can receive one (§389). An app
           built against ANOTHER firmware is served, with its banner (Gaël, 02/12). */
        if (WebApp::state() != WebApp::State::Ok) {
            _sertSecours(request);
            return;
        }
        _sertArchiveApp(request, "/mono.html", /*validerAuBout=*/true);
    });

    /* ── LA PORTE DE SORTIE ────────────────────────────────────────────────
     * Charger un moteur lourd (l'ancien Plaits, §122) faisait tomber le plus gros bloc contigu a
     * ~7 700 o : sous ~16 000, AsyncTCP n'obtient plus de tampon et l'interface
     * complete ne part plus (MESURES §122, §123). L'API, elle, repond encore —
     * quelques centaines d'octets tiennent dans les miettes.
     *
     * Il n'y avait alors AUCUN retour possible depuis un navigateur : il fallait
     * une ligne de commande pour decharger le moteur. Vecu par l'utilisateur,
     * apres une proposition de redemarrage que j'avais ecrite sans issue de
     * secours. Une fonction qui peut enfermer doit porter sa sortie.
     *
     * Cette page tient dans ce qui reste. Pas d'archive, pas de police, pas de
     * feuille de style externe : une seule reponse, servie depuis la flash.
     * Elle est en dur ici et PAS dans l'archive, exprès — l'archive est
     * justement ce qui ne se sert plus. */
    server.on("/secours", HTTP_GET, [](AsyncWebServerRequest *request){
        _sertSecours(request);
    });


    /* Tout chemin de l'app qui n'a pas sa route explicite passe par le
       not-found : l'archive tranche. /css/theme.css, /js/…, et un 404 propre
       pour le reste. /api/* garde son 404 JSON. */
    server.onNotFound([](AsyncWebServerRequest *request){
        if (request->url().startsWith("/api/")) {
            request->send(404, "application/json", "{\"error\":\"route inconnue\"}");
            return;
        }
        _sertArchiveApp(request, request->url());
    });

    // L'UI historique de Patrice reste joignable — filet et comparaison.
    server.on("/patrice", HTTP_GET, [](AsyncWebServerRequest *request){
        size_t htmlLen = strlen_P(INDEX_HTML);
        AsyncWebServerResponse *response = request->beginResponse("text/html; charset=utf-8", htmlLen,
            [htmlLen](uint8_t *buffer, size_t maxLen, size_t index) -> size_t {
                size_t toWrite = (htmlLen - index < maxLen) ? (htmlLen - index) : maxLen;
                if (toWrite > 0) {
                    memcpy_P(buffer, INDEX_HTML + index, toWrite);
                }
                return toWrite;
            });
        response->addHeader("Connection", "close");
        request->send(response);
    });
    
    // Bundle JavaScript compressé en gzip (route /bundle)
    server.on("/bundle", HTTP_GET, [](AsyncWebServerRequest *request){
        const char *type = "text/javascript";
        AsyncWebServerResponse *response = request->beginResponse_P(200, type, BUNDLE, BUNDLE_LEN);
        response->addHeader("Content-Encoding", "gzip");
        request->send(response);
    });

    // WebSocket
    ws.onEvent(onWsEvent);
    server.addHandler(&ws);
#if NIDMI_WEB_DEBUG_CONSOLE
    nidmi_web_debug_init(&ws);
#endif
    
    // Initialiser le registre des composants
    ComponentRegistry::init();
    
    // Configurer les autres APIs
    setupNetworkAPI(server);
    setupRTPAPI(server);
    setupUsbMidiAPI(server);
    setupPinAPI(server);
    setupOSC_API(server);
    setupCacheAPI(server);
    setupComponentsAPI(server);
    setupSystemAPI(server);
    setupOtaAPI(server);
    setupAudioAPI(server);
    setupFichiersAPI(server);
    setupInterfaceAPI(server);
    setupLiveAPI(server);
    setupSyncAPI(server);
    setupTransportNotesAPI(server);
    setupLibraryAPI(server);
}
