#include "../hardware/Onboard.h"
#include "../hardware/Board.h"
#include "../config/Occupations.h"   // qui occupe quelle broche, d'apres les declarations
#include "../audio/AudioEngine.h"   // PIN_BCLK/LRCK/DIN : le bus audio est une occupation de broche
#include "APICommon.h"
#include "../components/basic/ButtonDef.h"
#include "../utils/ComponentInitializer.h"
#include "../server/WebDebugConsole.h"   // ButtonConfig, pour retablir le pull
#include "../utils/PinMapper.h"
#include "../utils/JSONParser.h"
#include "../managers/ComponentManager.h"
#include "../server/ServerCallbacks.h" /* Pour nidmi_requestReloadPins */
#include "../hardware/MuxConstants.h"
#include "../Globals.h"
#include "../config/ConfigCache.h"
#include "../components/ComponentRegistry.h"
#include "../components/ValidationRegistry.h"
#include "../managers/complex/ComplexHandlerRegistry.h"
#include "../network/UsbMidiManager.h"
#include "../server/ServerCore.h"      // nidmi_ws_pousser : l'annonce d'une broche (§201)
#include <esp_rom_crc.h>

/* Forward declarations */
String getDefaultConfig(String pin);

/* Limite NVS : une valeur ne doit pas dépasser ~1984 octets (ESP-IDF). Garder marge pour éviter corruption. */
static const size_t NVS_MAX_PIN_CONFIG_SIZE = 1900U;

/* Sentinelle pour indiquer au request handler que le body était trop gros (413) */
static const void* PINAPI_PAYLOAD_TOO_LARGE = (const void*)1;

/* ── LA REVISION D'UNE BROCHE (MESURES §201) ─────────────────────────────────
 *
 * La garde de la composition (§198) ne couvrait pas l'interface. Un panneau I/O
 * reste ouvert dans un onglet ; un autre client change la broche ; le premier
 * touche un reglage — l'editeur enregistre a chaque changement — et renvoie
 * TOUTE la configuration qu'il avait lue, par-dessus la nouvelle.
 *
 * Meme mecanisme que la composition : la revision est le CRC-32 de ce que la NVS
 * garde pour cette broche (`pin_<label>`), jamais un compteur — elle ne depend
 * que du contenu, survit a un redemarrage, et 0 dit « aucune configuration ».
 * /api/pins/list les rend (`revs`). Une ecriture ou une suppression qui dit
 * `base=` est refusee (409, `obsolete`) si la broche a change depuis, et ne
 * touche a rien ; sans `base` (les outils, la page d'origine), elle passe.
 * Chaque changement s'annonce : NIDMI_BROCHE:<label>:<revision>. Tout cela
 * tourne dans async_tcp, seule tache a ecrire ces cles : comparer puis ecrire
 * n'a pas besoin de verrou. */
static uint32_t revisionDe(const char* d, size_t n) {
    if (!d || !n) return 0;
    const uint32_t r = esp_rom_crc32_le(0, (const uint8_t*)d, (uint32_t)n);
    return r ? r : 1;                    // jamais 0 pour un contenu
}
static uint32_t revisionDe(const String& s) { return revisionDe(s.c_str(), s.length()); }
static uint32_t revisionBroche(const String& pinLabel) {
    Preferences p;
    if (!p.begin("nidmi", true)) return 0;
    const String s = p.getString(("pin_" + pinLabel).c_str(), "");
    p.end();
    return revisionDe(s);
}
static String hex8(uint32_t v) { char h[9]; snprintf(h, sizeof h, "%08x", (unsigned)v); return String(h); }
/* `base=` (formulaire ou adresse) ; false si l'ecriture n'en dit pas. */
static bool baseDemandee(AsyncWebServerRequest* request, uint32_t& base) {
    String b;
    if (request->hasParam("base", true)) b = request->getParam("base", true)->value();
    else if (request->hasParam("base"))  b = request->getParam("base")->value();
    if (!b.length()) return false;
    base = (uint32_t)strtoul(b.c_str(), nullptr, 16);
    return true;
}
/* Refusee si `base` ne dit plus ce que la carte garde : 409, et la revision de
 * la carte, pour que l'onglet sache ou il en est. */
static bool refuseeCarPerimee(AsyncWebServerRequest* request, const String& pinLabel) {
    uint32_t base = 0;
    if (!baseDemandee(request, base)) return false;
    const uint32_t rev = revisionBroche(pinLabel);
    if (base == rev) return false;
    request->send(409, "application/json",
        "{\"status\":\"error\",\"obsolete\":true,\"message\":\"La broche " + pinLabel
        + " a change depuis que cet onglet l'a lue : rien n'a ete ecrit.\",\"revision\":\""
        + hex8(rev) + "\",\"broche\":\"" + pinLabel + "\"}");
    return true;
}
static void annoncerBroche(const String& pinLabel, uint32_t rev) {
    char trame[48];
    snprintf(trame, sizeof trame, "NIDMI_BROCHE:%s:%08x", pinLabel.c_str(), (unsigned)rev);
    nidmi_ws_pousser(trame);
}
static String okRevision(uint32_t rev) { return "{\"status\":\"ok\",\"revision\":\"" + hex8(rev) + "\"}"; }

/** Extrait la valeur d'une clé JSON "\"key\":\"value\"" depuis un buffer (évite String complète = moins de pile) */
static bool extractJsonQuoted(const char* json, size_t jsonLen, const char* key, char* out, size_t outLen) {
    if (!json || !key || !out || outLen == 0) return false;
    size_t keyLen = strlen(key);
    /* Chercher "\"key\":\"" */
    char pattern[32];
    snprintf(pattern, sizeof(pattern), "\"%s\":\"", key);
    size_t patternLen = strlen(pattern);
    const char* p = strstr(json, pattern);
    if (!p || (size_t)(p - json) + patternLen > jsonLen) return false;
    p += patternLen;
    const char* end = (const char*)memchr(p, '"', jsonLen - (size_t)(p - json));
    if (!end) return false;
    size_t valLen = (size_t)(end - p);
    if (valLen >= outLen) valLen = outLen - 1;
    memcpy(out, p, valLen);
    out[valLen] = '\0';
    return true;
}

/* ── Fusion d'une configuration de broche ────────────────────────────────────
 *
 * REGLE : une ecriture PARTIELLE ne doit jamais detruire le reste.
 *
 * /api/pins/set remplacait la configuration entiere par ce que portait la
 * requete. Or l'interface envoie souvent quelques champs : choisir le role
 * d'une broche expedie « {gpio, label, role} » et rien d'autre — le script de
 * mapping, le nom du composant et le mode MIDI etaient donc EFFACES sur la
 * carte, en silence, par un simple choix dans une liste. C'est ce qui rendait
 * un bouton muet des qu'on retouchait a sa configuration.
 *
 * On conserve donc les champs que la requete ne mentionne pas. Ce que
 * l'utilisateur change, change ; le reste continue — la regle du headless,
 * appliquee a la configuration.
 *
 * Pour EFFACER une broche il y a /api/pins/delete : c'est explicite, et ca
 * doit le rester.                                                            */
static String fusionnerConfigBroche(const String& neuf, const String& ancien) {
    if (ancien.length() < 2 || neuf.length() < 2) return neuf;

    String sortie = neuf;
    int i = ancien.indexOf('{');
    if (i < 0) return neuf;
    i++;

    while (i < (int)ancien.length()) {
        while (i < (int)ancien.length() && (ancien[i] == ' ' || ancien[i] == ',')) i++;
        if (i >= (int)ancien.length() || ancien[i] == '}') break;
        if (ancien[i] != '"') break;                       // pas un objet plat : on renonce

        const int debutCle = ++i;
        while (i < (int)ancien.length() && ancien[i] != '"') { if (ancien[i] == '\\') i++; i++; }
        const String cle = ancien.substring(debutCle, i);
        i++;                                                // guillemet fermant
        while (i < (int)ancien.length() && (ancien[i] == ' ' || ancien[i] == ':')) i++;

        const int debutVal = i;
        if (ancien[i] == '"') {                             // chaine
            i++;
            while (i < (int)ancien.length() && ancien[i] != '"') { if (ancien[i] == '\\') i++; i++; }
            i++;
        } else if (ancien[i] == '{' || ancien[i] == '[') {   // objet ou tableau
            int prof = 0; bool chaine = false;
            for (; i < (int)ancien.length(); i++) {
                const char c = ancien[i];
                if (chaine) { if (c == '\\') i++; else if (c == '"') chaine = false; continue; }
                if (c == '"') { chaine = true; continue; }
                if (c == '{' || c == '[') prof++;
                else if (c == '}' || c == ']') { if (--prof == 0) { i++; break; } }
            }
        } else {                                            // nombre, true, false, null
            while (i < (int)ancien.length() && ancien[i] != ',' && ancien[i] != '}') i++;
        }
        String valeur = ancien.substring(debutVal, i);
        valeur.trim();

        if (!cle.length() || !valeur.length()) continue;
        // Deja porte par la requete ? Alors c'est elle qui fait foi.
        if (sortie.indexOf(String("\"") + cle + "\":") >= 0) continue;

        const int accolade = sortie.lastIndexOf('}');
        if (accolade < 0) break;
        sortie = sortie.substring(0, accolade) + ",\"" + cle + "\":" + valeur + "}";
    }
    return sortie;
}

/* LE CORPS JSON BRUT (LIS3DH, MPR121), recu en entier par le body handler. Il
 * s'ecrivait des la fin du corps, DANS le body handler : trop tot pour refuser
 * une ecriture perimee (§201). Il s'ecrit maintenant ici, dans le gestionnaire de
 * fin de requete — meme tache, meme effet —, une fois sa revision verifiee.
 * Depuis le tampon : pas de String(json) complete, la pile reste petite. */
static void ecrireCorpsJson(AsyncWebServerRequest* request, const char* buf) {
    const size_t total = strlen(buf);
    char pinLabelBuf[16];
    char roleBuf[32];
    if (!extractJsonQuoted(buf, total, "pinLabel", pinLabelBuf, sizeof(pinLabelBuf)) ||
        !extractJsonQuoted(buf, total, "role", roleBuf, sizeof(roleBuf)) ||
        pinLabelBuf[0] == '\0' || roleBuf[0] == '\0') {
        Serial.printf("[PinAPI] JSON body invalide (pinLabel ou role manquant, len=%u)\n", (unsigned)total);
        request->send(400, "application/json", "{\"status\":\"error\",\"message\":\"pinLabel and role required\"}");
        return;
    }
    const String pinLabel(pinLabelBuf);
    if (refuseeCarPerimee(request, pinLabel)) return;      // rien n'est ecrit
    Preferences preferences;
    preferences.begin("nidmi", false);
    preferences.putString(("pin_" + pinLabel).c_str(), buf);
    preferences.end();
    g_configCache.setConfigClean(pinLabel, buf, total);
    nidmi_requestReloadPins();
    Serial.printf("[PinAPI] JSON body %s role=%s len=%u\n", pinLabelBuf, roleBuf, (unsigned)total);
    const uint32_t rev = revisionDe(buf, total);
    annoncerBroche(pinLabel, rev);
    request->send(200, "application/json", okRevision(rev));
}

void setupPinAPI(AsyncWebServer& server) {
    /* API - Capacités des pins (dynamique selon MCU) */
    server.on("/api/pins/caps", HTTP_GET, [](AsyncWebServerRequest *request){
        /* Détecter le MCU */
        PinMapper::detectMcu();
        
        /* Construire JSON dynamique */
        String json = "{";
        String mcuName = PinMapper::getMcuName();
        mcuName.toLowerCase();
        json += "\"board\":\"" + mcuName + "\",";
        /* THE BOARD MODEL, beside the MCU: « esp32-s3 » said nothing of which board it is,
         * and the inventory titled two different boards alike (hardware/Board.h). */
        json += "\"model\":\"" + String(Board::NAME) + "\",";
        /* La LIMITE RÉELLE d'un script de broche EN LIGNE, dite par celui qui
         * la fait respecter. L'app l'affichait en dur — « la carte n'en retient
         * que 127 » — un chiffre hérité du temps ou le script vivait dans un
         * char[128]. Il est faux depuis que le tampon est dimensionné au
         * contenu et que la route REFUSE au-delà : l'usager se croyait borné a
         * 127 caractères quand la carte en accepte plus de dix fois autant.
         * Un chiffre en dur dans l'app est un chiffre qui ment tot ou tard. */
        json += "\"scriptMaxInline\":" + String((unsigned)(NVS_MAX_PIN_CONFIG_SIZE - 400U)) + ",";
        json += "\"pins\":[";
        
        const PinMapping* mappings = PinMapper::getAllMappings();
        size_t count = PinMapper::getMappingCount();

        /* Pin(s) "sensible(s)" : occupée(s) par un périphérique interne au firmware, à ne pas
         * réutiliser pour un composant. Cas actuel : sur S3 avec USB-MIDI actif au compile-time,
         * l'USB natif est dédié au MIDI (TinyUSB) donc Serial retombe sur l'UART0 matériel
         * (GPIO43/44 = D6/D7) -> ces pins sont occupées en continu par la console debug. */
        bool serialOnUart = nidmi_usb_midi_enabled_at_compile_time();
        uint8_t uartTxGpio = serialOnUart ? PinMapper::labelToGpio("TX") : 255;
        uint8_t uartRxGpio = serialOnUart ? PinMapper::labelToGpio("RX") : 255;

        for (size_t i = 0; i < count; i++) {
            if (i > 0) json += ",";
            bool isSensitive = serialOnUart &&
                (mappings[i].gpio == uartTxGpio || mappings[i].gpio == uartRxGpio);
            json += "{";
            json += "\"gpio\":" + String(mappings[i].gpio) + ",";
            json += "\"label\":\"" + String(mappings[i].label) + "\",";
            json += "\"caps\":{";
            json += "\"in\":true,";
            json += "\"out\":true,";
            json += "\"adc\":" + String(mappings[i].has_adc ? "true" : "false") + ",";
            json += "\"pwm\":" + String(mappings[i].has_pwm ? "true" : "false") + ",";
            json += "\"touch\":" + String(mappings[i].has_touch ? "true" : "false");
            json += "},";
            json += "\"sensitive\":" + String(isSensitive ? "true" : "false");
            /* WIRED BY THE BOARD (MESURES §353): the AMYboard's audio, SD, I2C and MIDI pins — used,
             * never settable. Its back jack (BACK_*) is the user's. The XIAO wires nothing. */
            if (Board::IS_AMYBOARD && strncmp(mappings[i].label, "BACK_", 5) != 0) json += ",\"wired\":true";
            if (isSensitive) {
                json += ",\"sensitiveReason\":\"Console série (Serial) - USB natif dédié au MIDI\"";
            }
            json += "}";
        }
        
        json += "],";
        /* Les bus ne sont plus annonces d'apres le brochage THEORIQUE de la
         * carte, mais d'apres ce qui est DECLARE.
         *
         * Mesure sur carte reelle : dix broches annoncees occupees, ZERO
         * reellement utilisee — aucun bus declare, aucun process audio
         * memorise, donc l'I2S jamais ouvert. L'app interdisait cinq broches
         * libres, et en laissait trois ouvertes qui bloquaient la carte des que
         * l'audio tournait (MESURES.md §45). Voir src/config/Occupations.h. */
        Occupations::rafraichir();
        json += "\"bus\":" + Occupations::json();
        /* THE S3's OTHER GPIOs (MESURES §353): those of the chip that the board's table does not name —
         * wired to nothing a user can reach, or to something unknown. Not settable; the app shows them
         * on demand, greyed. Left out: 19/20 (USB), 22-25 (absent on the S3), 26-37 (the module's flash
         * and octal PSRAM). */
        json += ",\"unused\":[";
        {
            bool first = true;
            for (uint8_t g = 0; g <= 48; g++) {
                if (g == 19 || g == 20 || (g >= 22 && g <= 37)) continue;
                bool named = false;
                for (size_t i = 0; i < count; i++) if (mappings[i].gpio == g) { named = true; break; }
                if (named) continue;
                if (!first) json += ",";
                json += String(g);
                first = false;
            }
        }
        json += "]";
        /* Those of them NOT to use, and why (§354), as the XIAO's console pins say `sensitive`. */
        json += ",\"unused_sensitive\":{";
        {
            bool first = true;
            for (uint8_t g = 0; g <= 48; g++) {
                const char* why = g == 0  ? "Bouton BOOT, broche de d\u00e9marrage (strap)"
                                : g == 43 ? "Console s\u00e9rie TX (UART0, prise de d\u00e9bogage)"
                                : g == 44 ? "Console s\u00e9rie RX (UART0, prise de d\u00e9bogage)"
                                : g == 45 ? "Tension de la flash au d\u00e9marrage (strap)"
                                : g == 46 ? "Mode de d\u00e9marrage (strap)" : nullptr;
                if (!why) continue;
                bool named = false;
                for (size_t i = 0; i < count; i++) if (mappings[i].gpio == g) { named = true; break; }
                if (named) continue;
                if (!first) json += ",";
                json += "\"" + String(g) + "\":\"" + why + "\"";
                first = false;
            }
        }
        json += "}";
        /* What the board carries beside its pins: chips, jacks, its I2C bus (Onboard.h). */
        json += ",\"onboard\":" + Onboard::json();
        json += "}";
        
        request->send(200, "application/json", json);
    });

    /* API - Liste des pins configurées (format pour saveAll avec pinLabel) */
    /* Inclut aussi les composants complexes depuis MuxManager */
    /* API - Lecture ADC brute d'une pin.
     * Outil de diagnostic câblage : permet de voir la valeur réellement lue par l'ADC
     * sans dépendre de la télémétrie (qui n'est émise que lors d'un événement MIDI).
     * Usage : /api/pins/read?gpio=1  ou  /api/pins/read?gpio=D0
     * Retourne un échantillonnage court (min/max/moyenne) pour rendre le bruit visible. */
    /* ── CE QUE LA CARTE EXECUTE ──────────────────────────────────────────
     * /api/pins/list dit ce qu'il y a en memoire morte. Celle-ci dit ce que la
     * carte a CHARGE et execute a cet instant. Les deux doivent coincider ;
     * quand elles divergent, une ecriture n'a pas pris effet.
     * C'est la regle — « la page montre l'etat exact de ce qui tourne » —
     * rendue verifiable en une requete. Elle reste, la ou l'echafaudage de
     * debogage a ete retire.                                                 */
    server.on("/api/pins/actif", HTTP_GET, [](AsyncWebServerRequest *request){
        auto ech = [](const String& v){ String o; for (unsigned i=0;i<v.length();i++){ char c=v[i];
            if (c=='"') o+="\\\""; else if (c=='\\') o+="\\\\";
            else if (c=='\n') o+="\\n"; else if ((unsigned char)c<0x20) o+=' '; else o+=c; } return o; };
        /* `rechargement_en_cours` : vrai si un rechargement a commence et n'est
         * pas revenu. Avec une liste VIDE, il distingue les deux pannes qui se
         * ressemblent — « le rechargement s'est bloque apres avoir vide » et
         * « il a fini mais n'a rien trouve ». Deux entiers, pas un
         * echafaudage : c'est la meme question que la route pose deja. */
        String j = String("{\"rechargement_en_cours\":")
                 + (g_componentManager.isNvsWriteInProgress() ? "true" : "false")
                 + ",\"phase\":\"" + g_componentManager.phaseRechargement() + "\""
                 + ",\"phase_i\":" + String(g_componentManager.phaseIndice())
                 + ",\"phase_precedente\":\"" + ComponentManager::phaseAvantRedemarrage() + "\""
                 + ",\"phase_precedente_i\":" + String(ComponentManager::phaseAvantIndice())
                 + ",\"composants\":[";
        for (uint8_t i = 0; i < g_componentManager.getComponentCount(); i++) {
            const ComponentConfig* c = g_componentManager.getConfig(i);
            if (!c) continue;
            if (j[j.length()-1] != '[') j += ",";
            j += String("{\"gpio\":") + c->gpio
               + ",\"nom\":\"" + ech(String(c->name)) + "\""
               + ",\"mode\":\"" + (c->midiMode == MidiMode::SCRIPT ? "script" : "midi") + "\""
               + ",\"scriptNom\":\"" + String(c->scriptNom) + "\""
               + ",\"script\":\"" + ech(String(c->mappingScript)) + "\""
               /* JUGE EN L'AIR : le composant est alors ENTIEREMENT saute par la
                * boucle temps reel — son script compris. Rien ne le disait, et
                * une broche muette ressemblait a un script qui ne marche pas.
                * Le test lui-meme a un passe de FAUX POSITIFS : les axes des
                * joysticks en ont ete exclus pour cette raison
                * (ComponentInitializer.cpp). Qu'il se voie. */
               + ",\"jugee_en_l_air\":" + String(c->pin_disconnected ? "true" : "false") + "}";
        }
        j += "]}";
        request->send(200, "application/json", j);
    });

    server.on("/api/pins/read", HTTP_GET, [](AsyncWebServerRequest *request){
        if (!request->hasParam("gpio")) {
            request->send(400, "application/json",
                          "{\"error\":\"parametre 'gpio' manquant (ex: ?gpio=1 ou ?gpio=D0)\"}");
            return;
        }

        String param = request->getParam("gpio")->value();
        PinMapper::detectMcu();

        /* Accepter soit un numéro de GPIO, soit un label de pad (D0, D1, ...) */
        uint8_t gpio;
        if (param.length() > 0 && isDigit(param.charAt(0))) {
            gpio = (uint8_t)param.toInt();
        } else {
            gpio = PinMapper::labelToGpio(param);
        }

        if (gpio == 255 || gpio > 48) {
            request->send(404, "application/json", "{\"error\":\"pin inconnue\"}");
            return;
        }

        if (!PinMapper::hasAdc(gpio)) {
            String err = "{\"error\":\"GPIO" + String(gpio) + " (" + PinMapper::gpioToLabel(gpio) +
                         ") n'a pas d'ADC\"}";
            request->send(400, "application/json", err);
            return;
        }

        /* 16 échantillons rapprochés : assez pour révéler le bruit, assez court pour ne pas
         * retarder la tâche réseau. */
        const uint8_t SAMPLES = 16;
        uint32_t sum = 0;
        uint16_t vmin = 4095;
        uint16_t vmax = 0;
        uint16_t last = 0;
        for (uint8_t i = 0; i < SAMPLES; i++) {
            last = (uint16_t)analogRead(gpio);
            sum += last;
            if (last < vmin) vmin = last;
            if (last > vmax) vmax = last;
        }
        uint16_t avg = (uint16_t)(sum / SAMPLES);

        /* RETABLIR LE MODE DE LA BROCHE.
         *
         * analogRead() reconfigure le pad en entree ADC et SUPPRIME le pull
         * interne. Sur une broche portant un composant configure — un bouton en
         * INPUT_PULLUP, typiquement — lire son etat depuis le moniteur la
         * laissait FLOTTANTE jusqu'au redemarrage : le bouton cessait de
         * fonctionner, et la lecture suivante montrait un bruit qu'on prenait
         * pour un defaut de cablage. Piege vecu deux fois, la seconde apres un
         * premier correctif qui ne marchait pas.
         *
         * On appelle donc la primitive OFFICIELLE, celle du demarrage, plutot
         * que de reconstituer sa logique a cote : elle connait les modes de
         * pull, le cas tactile (ou il ne faut PAS appeler pinMode), et tout ce
         * qu'on aurait oublie. Reconstituer, c'est se condamner a diverger. */
        {
            bool retabli = false;
            for (uint8_t i = 0; i < g_componentManager.getComponentCount(); i++) {
                ComponentConfig* cfg = g_componentManager.getConfigMutable(i);
                if (!cfg || cfg->gpio != gpio) continue;
                ComponentInitializer::setupGpio(gpio, cfg->type, cfg);
                retabli = true;
                break;
            }
            NIDMI_WEB_LOG("[pins/read] GPIO%d lu ; mode %s", (int)gpio,
                          retabli ? "retabli (composant configure)" : "laisse en ADC (aucun composant)");
        }

        String json = "{";
        json += "\"gpio\":" + String(gpio) + ",";
        json += "\"label\":\"" + PinMapper::gpioToLabel(gpio) + "\",";
        json += "\"raw\":" + String(last) + ",";
        json += "\"avg\":" + String(avg) + ",";
        json += "\"min\":" + String(vmin) + ",";
        json += "\"max\":" + String(vmax) + ",";
        /* Tension indicative : ADC 12 bits, atténuation par défaut (~3.3 V pleine échelle) */
        json += "\"volts\":" + String(avg * 3.3f / 4095.0f, 2);
        json += "}";
        request->send(200, "application/json", json);
    });

    server.on("/api/pins/list", HTTP_GET, [](AsyncWebServerRequest *request){
        String json = "{";
        json += "\"pins\":[";
        /* La revision de chaque broche rendue (§201) : ce que l'onglet dira en
         * `base` quand il l'ecrira. A cote des configurations, jamais dedans :
         * elles partent telles que la NVS les garde. */
        String revs;
        auto noterRev = [&revs](const String& label, const String& stocke) {
            if (revs.length()) revs += ",";
            revs += "\"" + label + "\":\"" + hex8(revisionDe(stocke)) + "\"";
        };
        
        Preferences preferences;
        preferences.begin("nidmi", true);
        
        bool first = true;
        
        /* Obtenir toutes les pins disponibles pour ce MCU */
        PinMapper::detectMcu();
        const PinMapping* mappings = PinMapper::getAllMappings();
        size_t mapping_count = PinMapper::getMappingCount();
        
        /* Charger les pins simples depuis NVS */
        for (size_t i = 0; i < mapping_count; i++) {
            String pinLabel = String(mappings[i].label);
            String key = "pin_" + pinLabel;
            String configStr = preferences.getString(key.c_str(), "");
            if (!configStr.isEmpty()) {
                /* Ignorer les MUX qui ont additionalPins (seront ajoutés depuis MuxManager) */
                /* Les autres composants avec additionalPins (joystick, etc.) sont inclus normalement */
                if(configStr.indexOf("\"additionalPins\"") >= 0) {
                    /* Vérifier si c'est un MUX (rôle commence par "hc4" pour hc4067/hc4051) */
                    bool isMux = (configStr.indexOf("\"role\":\"hc4") >= 0);
                    if(isMux) {
                        continue;
                    }
                }
                if (!first) json += ",";
                json += configStr;  // Le config est déjà un JSON complet avec pinLabel
                noterRev(pinLabel, configStr);
                first = false;
            }
        }
        
        /* Charger les pins de bus (I2C, SPI, UART) depuis NVS */
        const char* busLabels[] = {"I2C", "SPI", "TX", "RX"};
        for (int i = 0; i < 4; i++) {
            const char* busLabel = busLabels[i];
            String key = "pin_" + String(busLabel);
            String configStr = preferences.getString(key.c_str(), "");
            if (!configStr.isEmpty()) {
                if (!first) json += ",";
                json += configStr;  // Le config est déjà un JSON complet avec pinLabel
                noterRev(String(busLabel), configStr);
                first = false;
            }
        }
        
        /* Ajouter les composants complexes depuis MuxManager */
        for (uint8_t i = 0; i < MAX_MUXES; i++) {
            const MuxConfig* cfg = g_componentManager.getMuxConfig(i);
            if (cfg && cfg->enabled) {
                /* Chercher d'abord le pinLabel depuis NVS (pinLabel original sauvegardé) */
                String sigPinLabel = "";
                /* Essayer d'abord la clé générique, puis la clé spécifique MUX pour compatibilité */
                String keyNVS = "pinLabel_complex_" + String(i);
                String savedPinLabel = preferences.getString(keyNVS.c_str(), "");
                if(savedPinLabel.isEmpty()) {
                    /* Fallback pour compatibilité avec l'ancien format */
                    keyNVS = "pinLabel_mux_" + String(i);
                    savedPinLabel = preferences.getString(keyNVS.c_str(), "");
                }
                if(!savedPinLabel.isEmpty()) {
                    sigPinLabel = savedPinLabel;
                } else {
                    /* Si pas trouvé dans NVS, trouver le pinLabel correspondant au GPIO SIG */
                    /* Préférer les labels analogiques (commencent par "A") si disponibles */
                    String analogPinLabel = "";
                    for (size_t j = 0; j < mapping_count; j++) {
                        if(mappings[j].gpio == cfg->sig_pin) {
                            String label = String(mappings[j].label);
                            if(label.startsWith("A")) {
                                analogPinLabel = label;
                                break;
                            } else if(sigPinLabel.isEmpty()) {
                                sigPinLabel = label;
                            }
                        }
                    }
                    if(!analogPinLabel.isEmpty()) {
                        sigPinLabel = analogPinLabel;
                    }
                }
                
                if(!sigPinLabel.isEmpty()) {
                    /* Essayer d'abord de lire depuis NVS (contient tous les paramètres sauvegardés) */
                    String key = "pin_" + sigPinLabel;
                    String configStr = preferences.getString(key.c_str(), "");
                    
                    if(!configStr.isEmpty()) {
                        /* Si la config existe dans NVS, l'utiliser directement (contient tous les paramètres MIDI, formFields, etc.) */
                        if (!first) json += ",";
                        json += configStr;  /* Le config est déjà un JSON complet avec pinLabel */
                        noterRev(sigPinLabel, configStr);
                        first = false;
                    } else {
                        noterRev(sigPinLabel, String());   // rien en NVS : revision 0
                        /* Fallback : construire depuis MuxConfig si pas trouvé dans NVS (compatibilité) */
                        if (!first) json += ",";
                        
                        /* Obtenir le rôle depuis NVS (stocké lors de la sauvegarde) */
                        String roleKey = "role_complex_" + String(i);
                        String role = preferences.getString(roleKey.c_str(), "");
                        if(role.isEmpty()) {
                            /* Fallback pour compatibilité avec l'ancien format */
                            roleKey = "role_mux_" + String(i);
                            role = preferences.getString(roleKey.c_str(), "");
                        }
                        /* Fallback : si pas trouvé, utiliser "hc4067" par défaut pour compatibilité */
                        if(role.isEmpty()) {
                            role = "hc4067";
                        }
                        
                        /* Construire le JSON unifié avec additionalPins en utilisant le handler générique */
                        ComplexHandler* handler = ComplexHandlerRegistry::getHandler(role.c_str());
                        if(handler) {
                            /* Utiliser le handler générique pour obtenir les infos */
                            json += "{";
                            json += "\"pinLabel\":\"" + sigPinLabel + "\",";
                            json += "\"role\":\"" + role + "\",";
                            String infoJson = "";
                            if(handler->getComponentInfo(sigPinLabel.c_str(), cfg->sig_pin, infoJson)) {
                                json += infoJson;  /* Ajoute additionalPins, formFields, midiParams, etc. */
                            } else {
                                /* Fallback si getComponentInfo échoue */
                                json += "\"additionalPins\":{},";
                                json += "\"min\":0,\"max\":4095,";
                                json += "\"midiCc\":1,\"midiChannel\":1,\"rtpMidiEnabled\":true";
                            }
                            json += "}";
                        } else {
                            /* Fallback si handler non trouvé (ne devrait pas arriver) */
                            json += "{";
                            json += "\"pinLabel\":\"" + sigPinLabel + "\",";
                            json += "\"role\":\"" + role + "\",";
                            json += "\"additionalPins\":{},";
                            json += "\"min\":0,\"max\":4095,";
                            json += "\"rtpCc\":1,\"rtpChan\":1,\"rtpEnabled\":true";
                            json += "}";
                        }
                        first = false;
                    }
                }
            }
        }
        
        preferences.end();
        json += "],\"revs\":{" + revs + "}}";
        
        request->send(200, "application/json", json);
    });

    /* API - Configuration d'une pin (format paramètres URL ou JSON direct) */
    /* Body handler pour recevoir le JSON brut envoyé par le LIS3DH */
    server.on("/api/pins/set", HTTP_POST,
    /* Request handler (fin de requête) */
    [](AsyncWebServerRequest *request){
        /* Body trop gros (refusé par le body handler pour ne pas corrompre la NVS) */
        if (request->_tempObject == PINAPI_PAYLOAD_TOO_LARGE) {
            request->_tempObject = nullptr;
            request->send(413, "application/json", "{\"status\":\"error\",\"message\":\"Config trop grande pour NVS (max 1900 octets)\"}");
            return;
        }
        /* Un corps JSON brut, recu en entier : il s'ecrit ici (§201). */
        if (request->_tempObject) {
            char* buf = (char*)request->_tempObject;
            request->_tempObject = nullptr;
            ecrireCorpsJson(request, buf);
            free(buf);
            return;
        }
        
        if(!request->hasParam("pinLabel", true) || !request->hasParam("role", true)){
            request->send(400, "application/json", "{\"status\":\"error\",\"message\":\"pinLabel and role required\"}");
            return;
        }
        
        String pinLabel = request->getParam("pinLabel", true)->value();
        String role = request->getParam("role", true)->value();

        /* LA GARDE DE REVISION (§201), avant tout le reste : refusee, l'ecriture
         * ne touche a rien — ni a la NVS, ni aux occupations. */
        if (refuseeCarPerimee(request, pinLabel)) return;
        
        /* Obtenir la définition du composant pour lecture dynamique des paramètres */
        const ComponentDefinition* def = ComponentRegistry::findById(role.c_str());
        
        /* Trouver le GPIO correspondant au pinLabel */
        uint8_t sigGpio = 255;
        PinMapper::detectMcu();
        const PinMapping* mappings = PinMapper::getAllMappings();
        size_t mapping_count = PinMapper::getMappingCount();
        for (size_t i = 0; i < mapping_count; i++) {
            if(String(mappings[i].label) == pinLabel) {
                sigGpio = mappings[i].gpio;
                break;
            }
        }
        
        /* Broche occupee par un peripherique DECLARE : refuser l'ECRITURE,
         * pas seulement le chargement. Sinon la memoire contiendrait une broche
         * que la carte n'execute pas — l'ecart precis elimine au §44. Le message
         * part tel quel dans l'editeur, qui le rend copiable. */
        {
            Occupations::rafraichir();
            /* SA PROPRE BROCHE reste modifiable, ET CHANGER DE ROLE LIBERE
             * L'ANCIEN PERIPHERIQUE.
             *
             * Les controles ci-dessous portent sur le fait de PRENDRE une broche
             * a quelqu'un d'AUTRE. Rejouer la configuration de son propre
             * composant — script, nom, broche supplementaire — n'en est pas une :
             * sans cette exemption, declarer le DAC le rendait aussitot
             * immodifiable (« GPIO 1 est occupe par le bus audio »), alors que
             * c'est lui qui l'occupe.
             *
             * Et remplacer le composant d'une broche par un autre n'en est pas
             * une non plus : c'est SA broche, on en dispose. On relache donc
             * l'ancien — ses broches supplementaires redeviennent libres, et le
             * son s'arrete si c'etait le DAC — au lieu d'exiger une suppression
             * prealable, qui n'apprenait rien a personne et laissait
             * l'utilisateur devant un refus sans issue evidente. */
            bool memeComposant = false;
            {
                String ancienRole;
                {
                    Preferences lecture;
                    if (lecture.begin("nidmi", true)) {
                        const String cle = "pin_" + pinLabel;
                        const String ancien = lecture.getString(cle.c_str(), "");
                        lecture.end();
                        if (ancien.length())
                            ancienRole = JSONParser::extractStr(ancien, "role", "\n");
                    }
                }
                if (ancienRole.length()) {
                    if (ancienRole == role) memeComposant = true;
                    else Occupations::relacher(pinLabel.c_str(), sigGpio, ancienRole.c_str());
                }
            }
            const Occupations::Qui q = memeComposant ? Occupations::Qui{nullptr, nullptr}
                                                     : Occupations::qui(sigGpio);
            if (memeComposant) { /* rien a verifier : c'est sa broche */ }
            else if (!q.bus && Occupations::tenuCommeSupplementaire(sigGpio)) {
                request->send(409, "application/json",
                    String("{\"status\":\"error\",\"message\":\"GPIO ") + String(sigGpio) +
                    " est deja une broche d'un autre composant (axe, ligne d'adresse...). "
                    "La lui prendre le casserait.\"}");
                return;
            }
            if (q.bus) {
                /* What the BOARD wires (the AMYboard's I2C bus, TRS MIDI, audio input) cannot be
                 * removed: saying « remove this peripheral » sent the user looking for one. */
                const bool wired = Board::IS_AMYBOARD && (!strcmp(q.bus, "i2c") || !strcmp(q.bus, "midi")
                                   || (!strcmp(q.bus, "audio") && (!strcmp(q.role, "in") || !strcmp(q.role, "mclk"))));
                request->send(409, "application/json",
                    String("{\"status\":\"error\",\"message\":\"GPIO ") + String(sigGpio) +
                    " est occupe par le bus " + q.bus + " (" + q.role + ")" +
                    (wired ? String(", cable sur la carte : il ne sert a rien d'autre.\"}")
                           : String(". Retirer ce peripherique pour liberer la broche.\"}")));
                return;
            }
        }

        /* Construire le JSON à partir des paramètres */
        String json = "{";
        json += "\"pinLabel\":\"" + pinLabel + "\",";
        json += "\"role\":\"" + role + "\"";
        
        /* forcerChaine : le champ est du TEXTE, quoi qu'il ressemble. Sans ca,
         * un script commencant par un chiffre — « 60 : note.out(1) ; » est un
         * .nms parfaitement valide — passait par la branche « nombre » et
         * sortait sans guillemets, donc en JSON invalide. L'heuristique ne peut
         * pas deviner : c'est au champ de dire ce qu'il est. */
        auto addParamEx = [&](const char* name, bool forcerChaine) {
            String keyCheck = String("\"") + name + "\":";
            if(json.indexOf(keyCheck) >= 0) return;
            if(!request->hasParam(name, true)) return;
            String val = request->getParam(name, true)->value();
            const bool nombre = !forcerChaine && val.indexOf(',') < 0 &&
                ((val.length() > 0 && val[0] >= '0' && val[0] <= '9') ||
                 (val.length() > 1 && val[0] == '-' && val[1] >= '0' && val[1] <= '9'));
            if(!forcerChaine && (val == "true" || val == "false"))
                json += ",\"" + String(name) + "\":" + val;
            else if(nombre)
                json += ",\"" + String(name) + "\":" + val;
            else
                json += ",\"" + String(name) + "\":\"" + nidmi_json_chaine(val) + "\"";
        };
        auto addParam = [&](const char* name) { addParamEx(name, false); };
        
        /* Paramètres MIDI communs (toujours présents) */
        addParam("rtpMidiEnabled"); // Compatibilité: accepter aussi rtpEnabled
        addParam("rtpEnabled"); // Ancien format pour compatibilité
        addParam("midiMessageType"); // Nouveau format
        addParam("rtpType"); // Ancien format pour compatibilité
        /* Champs personnalisés de mapping script */
        /* SCRIPT TROP LONG : REFUSER, jamais tronquer.
         *
         * Le script d'une broche vit dans `char mappingScript[128]`
         * (ComponentTypes.h), et ConfigLoader y copiait au strncpy : au-dela,
         * la carte gardait la config ENTIERE en NVS et n'en executait que les
         * 127 premiers caracteres, coupes au milieu d'un jeton, sans le moindre
         * message. Le segment mutilé etait ensuite ignore par le moteur —
         * silence sur silence. Et /api/pins/set relisant la carte, l'export de
         * configuration emportait le script deja tronque : on sauvegardait
         * moins que ce qu'on avait ecrit.
         *
         * Mesure : 174 caracteres ecrits, acceptes, conserves ; 127 executes
         * (CONVERGENCE_NIDMI.md §9.3).
         *
         * La limite se lit sur la structure, pas en dur : si le champ grandit,
         * le message suit. Remede de fond au point 2 du §9.3 — le script
         * devient un fichier et la config n'en garde que le nom. */
        if (request->hasParam("mappingScript", true)
            && !(request->hasParam("scriptNom", true)
                 && request->getParam("scriptNom", true)->value().length())) {
            /* La borne ne vaut que pour un script EN LIGNE, qui voyage en NVS.
             * Un script de fichier n'en a aucune — c'est tout l'objet du §9.3. */
            const String sc = request->getParam("mappingScript", true)->value();
            /* La borne n'est plus la taille d'un champ fixe — le script est
             * desormais dimensionne au contenu (§9.3) — mais la place d'une
             * configuration de broche en NVS, dont le script n'est qu'une
             * partie. On garde une marge pour le reste du JSON. */
            const unsigned maxi = NVS_MAX_PIN_CONFIG_SIZE - 400U;
            if (sc.length() > maxi) {
                request->send(409, "application/json",
                    String("{\"status\":\"error\",\"message\":\"Script trop long : ")
                    + String(sc.length()) + " caracteres, la carte en retient "
                    + String(maxi) + " (" + String(sc.length() - maxi) +
                    " de trop). Raccourcir, ou repartir le traitement sur plusieurs broches.\"}");
                return;
            }
        }
        addParamEx("mappingScript", /*forcerChaine=*/true);
        addParam("scriptNom");   // le script vient d'un fichier de storage (§9.3)
        /* Mode MIDI: RTP vs Mapping Script */
        addParam("midiMode");
        /* Pour composants avec axes (joystick, IMU), sauvegarder les types MIDI par axe */
        addParam("midiMessageTypeX");
        addParam("midiMessageTypeY");
        addParam("midiMessageTypeZ");
        
        /* Lire dynamiquement les paramètres MIDI depuis def->midiMessages[].params[] */
        if(def && def->midiMessageCount > 0 && def->midiMessages) {
            for(uint8_t i = 0; i < def->midiMessageCount; i++) {
                const MidiMessageDef& msg = def->midiMessages[i];
                if(msg.params && msg.paramCount > 0) {
                    for(uint8_t j = 0; j < msg.paramCount && j < msg.paramsCapacity; j++) {
                        const MidiParamDef& param = msg.params[j];
                        if(param.id && strlen(param.id) > 0) {
                            /* Traiter les paramètres RANGE comme Min/Max */
                            if(param.type == FieldType::RANGE) {
                                String minId = String(param.id) + "Min";
                                String maxId = String(param.id) + "Max";
                                // Toujours sauvegarder les valeurs (même si par défaut)
                                if(request->hasParam(minId.c_str(), true)) {
                                    addParam(minId.c_str());
                                } else if(param.defaultMin) {
                                    // Sauvegarder la valeur par défaut si absente
                                    json += ",\"" + minId + "\":" + String(param.defaultMin);
                                }
                                if(request->hasParam(maxId.c_str(), true)) {
                                    addParam(maxId.c_str());
                                } else if(param.defaultMax) {
                                    // Sauvegarder la valeur par défaut si absente
                                    json += ",\"" + maxId + "\":" + String(param.defaultMax);
                                }
                            } else {
                                /* Pour autres types (NUMBER, INFO, etc.) */
                                addParam(param.id);
                            }
                            
                            /* Si le message a un axe, sauvegarder aussi les params préfixés (X_midiCc, Y_midiCc, etc.) */
                            if(msg.axis && strlen(msg.axis) > 0) {
                                char axisUpper = (msg.axis[0] >= 'a' && msg.axis[0] <= 'z') ? (msg.axis[0] - 32) : msg.axis[0];
                                if(param.type == FieldType::RANGE) {
                                    String prefixedMinId = String(axisUpper) + "_" + String(param.id) + "Min";
                                    String prefixedMaxId = String(axisUpper) + "_" + String(param.id) + "Max";
                                    addParam(prefixedMinId.c_str());
                                    addParam(prefixedMaxId.c_str());
                                } else {
                                    String prefixedId = String(axisUpper) + "_" + String(param.id);
                                    addParam(prefixedId.c_str());
                                }
                            }
                        }
                    }
                }
            }
        }
        
        
        /* Joystick : garantir X_midiCc et Y_midiCc dans le JSON (fallback sur midiCc si absents de la requête) */
        if(role == "joystick") {
            int xCc = 7, yCc = 7;
            if(request->hasParam("X_midiCc", true)) {
                xCc = request->getParam("X_midiCc", true)->value().toInt();
            } else if(request->hasParam("midiCc", true)) {
                xCc = request->getParam("midiCc", true)->value().toInt();
            }
            if(request->hasParam("Y_midiCc", true)) {
                yCc = request->getParam("Y_midiCc", true)->value().toInt();
            } else if(request->hasParam("midiCc", true)) {
                yCc = request->getParam("midiCc", true)->value().toInt();
            }
            if(!request->hasParam("X_midiCc", true)) {
                json += ",\"X_midiCc\":" + String(xCc);
            }
            if(!request->hasParam("Y_midiCc", true)) {
                json += ",\"Y_midiCc\":" + String(yCc);
            }
        }
        
        /* Lire dynamiquement les formFields depuis def->formFields[] */
        if(def && def->formFieldCount > 0 && def->formFields) {
            for(uint8_t i = 0; i < def->formFieldCount && i < def->formFieldsCapacity; i++) {
                const FormFieldDef& field = def->formFields[i];
                if(field.id && strlen(field.id) > 0 && field.id[0] != '_') {
                    if(field.type == FieldType::CHECKBOX) {
                        /* Pour checkbox, vérifier que la valeur est "true" */
                        if(request->hasParam(field.id, true)) {
                            String val = request->getParam(field.id, true)->value();
                            if(val == "true") {
                                addParam(field.id);
                            }
                        }
                    } else if(field.type == FieldType::RANGE) {
                        /* Pour RANGE, lire Min et Max */
                        String minId = String(field.id) + "Min";
                        String maxId = String(field.id) + "Max";
                        if(request->hasParam(minId.c_str(), true)) {
                            addParam(minId.c_str());
                        }
                        if(request->hasParam(maxId.c_str(), true)) {
                            addParam(maxId.c_str());
                        }
                    } else {
                        /* Pour autres types (TEXT, NUMBER, SELECT, INFO) */
                        if(strcmp(field.id, "csGpio") == 0) {
                            Serial.printf("[PinAPI] csGpio trouvé dans formFields, hasParam: %d\n", request->hasParam(field.id, true));
                            if(request->hasParam(field.id, true)) {
                                String val = request->getParam(field.id, true)->value();
                                Serial.printf("[PinAPI] csGpio valeur: %s\n", val.c_str());
                            }
                        }
                        addParam(field.id);
                    }
                }
            }
        }
        
        /* Paramètres communs (OSC, Debug) */
        addParam("oscEnabled");
        addParam("oscAddress");
        addParam("oscFormat");
        addParam("dbgEnabled");
        addParam("dbgHeader");
        
        /* Nom personnalisé du composant */
        addParam("name");
        
        /* BROCHES SUPPLEMENTAIRES : les ATTRIBUER, ou REFUSER.
         *
         * Avant : si la requete ne donnait pas les broches requises, le bloc
         * additionalPins etait simplement OMIS et la configuration rangee quand
         * meme. Au chargement le handler ne trouvait rien (JoystickHandler :
         * « yGpio == 255 ») et abandonnait — sans un mot. Choisir un joystick
         * dans l'interface produisait donc une broche configuree qui ne
         * fonctionnait pas, sans erreur nulle part.
         *
         * Desormais, pour chaque broche requise absente de la requete : on prend
         * la premiere broche LIBRE du bon type, en partant de la principale et
         * en suivant l'ordre de la serigraphie. Si aucune ne convient, on REFUSE
         * en nommant ce qui manque — jamais de configuration incomplete rangee
         * en silence. C'est le mecanisme general : le DAC, une carte SD ou un
         * multiplexeur passent par le meme chemin, sans cas particulier. */
        /* Les GPIO retenus, pour que le handler ci-dessous emploie EXACTEMENT
         * ceux qu'on vient de ranger en memoire — et pas une seconde lecture de
         * la requete, qui ne connait pas les attributions automatiques. */
        uint8_t apGpio[MAX_ADDITIONAL_PINS];
        for (uint8_t i = 0; i < MAX_ADDITIONAL_PINS; i++) apGpio[i] = 255;
        bool hasAdditionalPins = false;

        if (def && def->additionalPinCount > 0 && def->additionalPins) {
            hasAdditionalPins = true;
            String bloc;
            bool premier = true;
            for (uint8_t i = 0; i < def->additionalPinCount && i < def->additionalPinsCapacity; i++) {
                const AdditionalPinDef& ap = def->additionalPins[i];
                uint8_t g = 255;
                if (request->hasParam(ap.id, true)) {
                    g = (uint8_t)request->getParam(ap.id, true)->value().toInt();
                } else if (!ap.optional) {
                    /* Une definition qui NOMME sa broche par defaut decrit un
                     * peripherique cable en dur — le LRCK et le DIN d'un DAC I2S
                     * ne sont pas negociables. On respecte donc ce choix quand la
                     * broche est libre, et on ne cherche ailleurs que sinon. Regle
                     * generale : pas un cas particulier pour l'audio. */
                    if (ap.defaultValue != 255) {
                        /* La definition NOMME cette broche : c'est une contrainte
                         * materielle (le LRCK d'un DAC I2S n'est pas negociable),
                         * pas une preference. Si elle est prise, on REFUSE — en
                         * choisir une autre donnerait un peripherique muet. */
                        if (!Occupations::libre(ap.defaultValue)) {
                            request->send(409, "application/json",
                                String("{\"status\":\"error\",\"message\":\"") + def->displayName +
                                " exige le GPIO " + String(ap.defaultValue) + " pour « " + ap.displayName +
                                " », et cette broche est deja prise. La liberer d'abord.\"}");
                            return;
                        }
                        g = ap.defaultValue;
                    } else {
                        g = Occupations::premiereLibre(ap.pinType, sigGpio);
                    }
                    if (g == 255) {
                        request->send(409, "application/json",
                            String("{\"status\":\"error\",\"message\":\"") + def->displayName +
                            " demande une broche pour « " + ap.displayName +
                            " », et aucune broche libre du bon type n'est disponible. "
                            "Liberer une broche, puis recommencer.\"}");
                        return;
                    }
                    Serial.printf("[PinAPI] %s : « %s » attribue automatiquement au GPIO %u\n",
                                  def->id, ap.displayName, (unsigned)g);
                } else {
                    g = ap.defaultValue;
                }
                if (i < MAX_ADDITIONAL_PINS) apGpio[i] = g;
                if (!premier) bloc += ",";
                bloc += "\"" + String(ap.id) + "\":" + String(g);
                premier = false;
            }
            json += ",\"additionalPins\":{" + bloc + "}";
        }

        json += "}";
        
        /* FUSION : on conserve ce que la requete ne mentionne pas. */
        {
            Preferences lecture;
            if (lecture.begin("nidmi", true)) {
                const String cleF = "pin_" + pinLabel;
                const String ancien = lecture.getString(cleF.c_str(), "");
                lecture.end();
                if (ancien.length()) {
                    const String fusionne = fusionnerConfigBroche(json, ancien);
                    if (fusionne.length() != json.length())
                        Serial.printf("[PinAPI] %s : fusion %u -> %u octets\n",
                                      pinLabel.c_str(), (unsigned)json.length(),
                                      (unsigned)fusionne.length());
                    json = fusionne;
                }
            }
        }

        /* DEFAUTS D'UNE CONFIGURATION NEUVE.
         *
         * Creer un composant en n'envoyant que son role — ce que fait la liste
         * deroulante de l'interface — rangeait une config SANS midiMode et SANS
         * name. La carte retombait alors en mode MIDI classique, avec le CC par
         * defaut de la definition : un potentiometre annonce en CC7 par son
         * script emettait en CC1, et en tout ou rien. Symptome signale tel quel
         * (« il envoie le CC1 sans donnees continues »).
         *
         * Le mode RTP n'a plus d'interface pour etre choisi (§12) : une broche
         * neuve est donc en mode script, et porte un nom — sans nom, sa valeur
         * n'entre pas dans le registre et aucun r("...") ne peut la lire.
         * On ne pose QUE ce qui manque : la fusion ci-dessus a deja preserve
         * tout ce que la requete ne mentionnait pas. */
        if (json.indexOf("\"midiMode\"") < 0) {
            json = json.substring(0, json.length() - 1) + ",\"midiMode\":\"script\"}";
            Serial.printf("[PinAPI] %s : midiMode absent -> script (defaut)\n", pinLabel.c_str());
        }
        if (json.indexOf("\"name\"") < 0 && role.length()) {
            json = json.substring(0, json.length() - 1) + ",\"name\":\"" + role + "\"}";
            Serial.printf("[PinAPI] %s : name absent -> \"%s\"\n", pinLabel.c_str(), role.c_str());
        }

        if (json.length() > NVS_MAX_PIN_CONFIG_SIZE) {
            Serial.printf("[PinAPI] JSON trop gros pour NVS: %u > %u (pin=%s)\n",
                (unsigned)json.length(), (unsigned)NVS_MAX_PIN_CONFIG_SIZE, pinLabel.c_str());
            request->send(413, "application/json", "{\"status\":\"error\",\"message\":\"Config trop grande pour NVS (max 1900 octets)\"}");
            return;
        }
        
        /* VALIDER ET ENREGISTRER LE COMPOSANT AVANT D'ECRIRE EN MEMOIRE.
         *
         * Cet ensemble se trouvait APRES le putString : une configuration
         * refusee par le validateur etait deja rangee en NVS, et la carte se
         * retrouvait avec une broche qu'elle ne peut pas charger. Constate en
         * changeant le LRCK du DAC : reponse 400 « LRCK doit etre le GPIO 2 »,
         * et pourtant dacLrck valait 5 en memoire, DAC plus declare, son
         * coupe. C'est l'ecart qu'on elimine partout ailleurs : la memoire ne
         * doit JAMAIS contenir ce que la carte refuse d'executer. */
        if(hasAdditionalPins && def) {
            /* Obtenir le handler pour ce type de composant */
            ComplexHandler* handler = ComplexHandlerRegistry::getHandler(role.c_str());
            
            if(handler) {
                /* Construire ComplexComponentData depuis la requête HTTP */
                ComplexComponentData data;
                data.def = def;
                data.pinLabel = pinLabel.c_str();
                data.mainPinGpio = sigGpio;
                
                /* Allouer et remplir additionalPins */
                data.additionalPinCount = def->additionalPinCount;
                data.additionalPins = new ComplexComponentData::AdditionalPinValue[data.additionalPinCount];
                for(uint8_t i = 0; i < def->additionalPinCount && i < def->additionalPinsCapacity; i++) {
                    const AdditionalPinDef& pinDef = def->additionalPins[i];
                    data.additionalPins[i].id = pinDef.id;
                    
                    data.additionalPins[i].gpio =
                        (i < MAX_ADDITIONAL_PINS && apGpio[i] != 255) ? apGpio[i]
                                                                      : pinDef.defaultValue;
                }
                
                /* Allouer et remplir formFields */
                data.formFieldCount = def->formFieldCount;
                if(data.formFieldCount > 0) {
                    data.formFields = new ComplexComponentData::FormFieldValue[data.formFieldCount];
                    uint8_t fieldIndex = 0;
                    for(uint8_t i = 0; i < def->formFieldCount && i < def->formFieldsCapacity && fieldIndex < data.formFieldCount; i++) {
                        const FormFieldDef& field = def->formFields[i];
                        if(field.id && strlen(field.id) > 0 && field.id[0] != '_') {
                            data.formFields[fieldIndex].id = field.id;
                            if(request->hasParam(field.id, true)) {
                                data.formFields[fieldIndex].value = request->getParam(field.id, true)->value();
                            } else if(field.defaultValue && strlen(field.defaultValue) > 0) {
                                data.formFields[fieldIndex].value = String(field.defaultValue);
                            } else {
                                data.formFields[fieldIndex].value = "";
                            }
                            fieldIndex++;
                        }
                    }
                    data.formFieldCount = fieldIndex;  /* Ajuster le count réel */
                } else {
                    data.formFields = nullptr;
                }
                
                /* Allouer et remplir midiParams */
                data.midiParamCount = 0;
                data.midiParams = nullptr;
                if(def && def->midiMessageCount > 0 && def->midiMessages) {
                    /* Compter les paramètres MIDI */
                    for(uint8_t i = 0; i < def->midiMessageCount; i++) {
                        const MidiMessageDef& msg = def->midiMessages[i];
                        if(msg.params && msg.paramCount > 0) {
                            data.midiParamCount += msg.paramCount;
                        }
                    }
                    
                    if(data.midiParamCount > 0) {
                        data.midiParams = new ComplexComponentData::MidiParamValue[data.midiParamCount];
                        uint8_t paramIndex = 0;
                        for(uint8_t i = 0; i < def->midiMessageCount; i++) {
                            const MidiMessageDef& msg = def->midiMessages[i];
                            if(msg.params && msg.paramCount > 0) {
                                for(uint8_t j = 0; j < msg.paramCount && j < msg.paramsCapacity && paramIndex < data.midiParamCount; j++) {
                                    const MidiParamDef& param = msg.params[j];
                                    if(param.id && strlen(param.id) > 0) {
                                        data.midiParams[paramIndex].id = param.id;
                                        if(request->hasParam(param.id, true)) {
                                            data.midiParams[paramIndex].value = request->getParam(param.id, true)->value();
                                        } else if(param.defaultValue && strlen(param.defaultValue) > 0) {
                                            data.midiParams[paramIndex].value = String(param.defaultValue);
                                        } else {
                                            data.midiParams[paramIndex].value = "";
                                        }
                                        paramIndex++;
                                    }
                                }
                            }
                        }
                        data.midiParamCount = paramIndex;  /* Ajuster le count réel */
                    }
                }
                
                /* Lire paramètres OSC/Debug */
                data.oscEnabled = request->hasParam("oscEnabled", true) && request->getParam("oscEnabled", true)->value() == "true";
                data.oscAddress = request->hasParam("oscAddress", true) ? request->getParam("oscAddress", true)->value() : "";
                data.oscFormat = request->hasParam("oscFormat", true) ? request->getParam("oscFormat", true)->value() : "float";
                data.dbgEnabled = request->hasParam("dbgEnabled", true) && request->getParam("dbgEnabled", true)->value() == "true";
                data.dbgHeader = request->hasParam("dbgHeader", true) ? request->getParam("dbgHeader", true)->value() : "";
                
                /* VALIDATION AVANT d'appeler addComponent() */
                auto validation = ValidationRegistry::validateComplex(role.c_str(), data);
                if(!validation.valid) {
                    /* Libérer la mémoire allouée */
                    if(data.additionalPins) delete[] data.additionalPins;
                    if(data.formFields) delete[] data.formFields;
                    if(data.midiParams) delete[] data.midiParams;
                    
                    request->send(400, "application/json", 
                        "{\"status\":\"error\",\"message\":\"" + validation.error_message + "\"}");
                    return;
                }
                
                /* Appeler le handler générique */
                if(handler->addComponent(data)) {
                    /* Composant complexe ajouté avec succès */
                } else {
                    /* Libérer la mémoire allouée */
                    delete[] data.additionalPins;
                    if(data.formFields) delete[] data.formFields;
                    if(data.midiParams) delete[] data.midiParams;
                    request->send(500, "application/json", "{\"status\":\"error\",\"error\":\"Failed to add complex component\"}");
                    return;
                }
                
                /* Libérer la mémoire allouée */
                delete[] data.additionalPins;
                if(data.formFields) delete[] data.formFields;
                if(data.midiParams) delete[] data.midiParams;
            }
        }

        Preferences preferences;
        preferences.begin("nidmi", false);
        String key = "pin_" + pinLabel;
        size_t written = preferences.putString(key.c_str(), json);
        preferences.end();

        if (written == 0) {
            Serial.printf("[PinAPI] ERREUR NVS pour %s\n", pinLabel.c_str());
        }

        /* Pas de nidmi_requestReloadPins() ICI : il y en a deja un a la fin de
         * ce meme gestionnaire, present depuis l'origine (juste avant le
         * request->send). J'en avais ajoute un second en croyant qu'il
         * manquait — ma recherche s'etait arretee 200 lignes trop tot, avant
         * le bloc des composants a broches multiples. Une recherche BORNEE ne
         * prouve pas une absence : deuxieme fois dans cette session. */
        
        /* Si additionalPins présent, utiliser le handler générique pour ce type de composant */
        
        /* Mettre à jour ConfigCache */
        g_configCache.setConfigClean(pinLabel, json);
        nidmi_requestReloadPins();

        /* Ce que la NVS garde desormais, et que les autres onglets apprennent (§201). */
        const uint32_t rev = written ? revisionDe(json) : revisionBroche(pinLabel);
        annoncerBroche(pinLabel, rev);
        request->send(200, "application/json", okRevision(rev));
    },
    /* Upload handler (non utilisé) */
    NULL,
    /* Body handler : reçoit le JSON brut (LIS3DH, MPR121). Réduire la pile : pas de String(json) complète. */
    [](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total){
        if (total == 0 || total > 4096) return; /* Taille invalide ou trop grosse pour NVS */
        if (index == 0) {
            request->_tempObject = malloc(total + 1);
            if (!request->_tempObject) return;
        }
        if (!request->_tempObject || request->_tempObject == PINAPI_PAYLOAD_TOO_LARGE) return;
        memcpy((uint8_t*)request->_tempObject + index, data, len);
        if (index + len != total) return;
        ((char*)request->_tempObject)[total] = '\0';
        if (total > NVS_MAX_PIN_CONFIG_SIZE) {
            Serial.printf("[PinAPI] JSON body trop gros pour NVS: %u > %u\n",
                (unsigned)total, (unsigned)NVS_MAX_PIN_CONFIG_SIZE);
            free(request->_tempObject);
            request->_tempObject = (void*)PINAPI_PAYLOAD_TOO_LARGE;
            return;
        }
        /* Rien d'ecrit ici : le gestionnaire de fin de requete verifie la
         * revision, puis ecrit (ecrireCorpsJson, §201). */
    });

    /* API - Suppression d'une pin (unifié pour simples et complexes) */
    server.on("/api/pins/delete", HTTP_POST, [](AsyncWebServerRequest *request){
        if(request->hasParam("pin", true)){
            String pinLabel = request->getParam("pin", true)->value();
            /* La garde de revision (§201) : on ne supprime pas une broche qu'un
             * autre client vient de configurer. */
            if (refuseeCarPerimee(request, pinLabel)) return;
            
            /* Chercher le complexId depuis MuxManager en premier (plus fiable) */
            PinMapper::detectMcu();
            const PinMapping* mappings = PinMapper::getAllMappings();
            size_t mapping_count = PinMapper::getMappingCount();
            
            /* Trouver le GPIO SIG correspondant au pinLabel */
            uint8_t sigGpio = 255;
            for (size_t i = 0; i < mapping_count; i++) {
                if(String(mappings[i].label) == pinLabel) {
                    sigGpio = mappings[i].gpio;
                    break;
                }
            }
            
            /* Chercher si c'est un composant avec additionalPins en lisant la config NVS */
            Preferences preferences;
            preferences.begin("nidmi", true);
            String key = "pin_" + pinLabel;
            String configStr = preferences.getString(key.c_str(), "");
            preferences.end();
            
            /* Extraire le role depuis la config NVS si disponible */
            String role = "";
            if(configStr.length() > 0) {
                int roleStart = configStr.indexOf("\"role\":\"");
                if(roleStart >= 0) {
                    roleStart += 8;  /* Longueur de "\"role\":\"" */
                    int roleEnd = configStr.indexOf("\"", roleStart);
                    if(roleEnd > roleStart) {
                        role = configStr.substring(roleStart, roleEnd);
                    }
                }
            }
            
            /* MEME POINT DE RELACHE que le changement de role.
             *
             * Ce passage appelait le handler directement ; le changement de role
             * en aurait eu une seconde copie, et l'un des deux aurait fini par
             * oublier quelque chose — l'arret du son quand on retire le DAC, par
             * exemple. Un seul chemin : Occupations::relacher(). */
            if(role.length() > 0) {
                if (sigGpio != 255) Occupations::relacher(pinLabel.c_str(), sigGpio, role.c_str());
            } else {
                /* Pour les composants simples, supprimer via ComponentManager */
                if(sigGpio != 255) {
                    g_componentManager.removeComponent(sigGpio);
                }
            }
            
            /* Supprimer dans NVS et ConfigCache (pour tous les types) */
            g_configCache.removeConfig(pinLabel);

            annoncerBroche(pinLabel, 0);       // revision 0 : plus de configuration (§201)
            request->send(200, "application/json", okRevision(0));
        } else {
            request->send(400, "application/json", "{\"error\":\"pin required\"}");
        }
    });
}
