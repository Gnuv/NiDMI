#include "../config/SdCard.h"
#include "../hardware/Board.h"
#include "../config/Instrument.h"
#include "../network/FixedIp.h"
#include "APICommon.h"
#include "../Globals.h"
#include "../server/ServerCore.h"
#include "../server/WebDebugConsole.h"
#include "../server/ServerCallbacks.h"
#include "../network/UsbNetBootstrap.h"
String nidmi_essaiWifiJson();          // NiDMI.cpp
String nidmi_cablePrioritaireJson();   // NiDMI.cpp
String nidmi_lienMortJson();           // NiDMI.cpp : le lien du cable mort, photographie (§163)
#include <Preferences.h>
#include <WiFi.h>

// Version firmware : en-tête généré au build (sync_files) et gravé dans l'image.
// Valeurs par défaut si l'en-tête est absent (ex. build IDE sans le script).
#if defined(__has_include)
#  if __has_include("../nidmi_fw_version.h")
#    include "../nidmi_fw_version.h"
#  endif
#endif
#ifndef NIDMI_FW_VERSION
#define NIDMI_FW_VERSION "dev"
#endif
#ifndef NIDMI_FW_VARIANT
#define NIDMI_FW_VARIANT "?"
#endif
/* The embedded app has its own version (its repository's commit, MESURES §192), read in its
 * partition's header (WebApp.h, §389), with the firmware it was built against. */
#include "../ui/WebApp.h"

void setupNetworkAPI(AsyncWebServer& server) {
    // API - Statut général
    server.on("/api/status", HTTP_GET, [](AsyncWebServerRequest *request){
        // Récupérer mDNS
        Preferences preferences;
        preferences.begin("nidmi", true);
        String mdnsName = preferences.getString("mdns_name", "nidmi");
        
        // Récupérer OSC
        String oscTarget = preferences.getString("osc_target", "sta");
        int oscPort = preferences.getInt("osc_port", 8000);
        String oscIp = preferences.getString("osc_ip", "");
        bool oscBroadcast = preferences.getBool("osc_broadcast", false);
        preferences.end();
        
        String json = "{";
        {
            /* Lire le WiFi SOUS LE VERROU RADIO : une transition de la bascule
             * detruit les interfaces avant d'en effacer les pointeurs. Sans
             * verrou, ce gestionnaire a lu une interface detruite et fait
             * paniquer la carte (MESURES §149). Radio coupee : champs vides. */
            ServerCore::LectureRadio radio(pdMS_TO_TICKS(300));
            const bool r = radio.allumee();
            json += "\"ap_ssid\":\"" + (r ? WiFi.softAPSSID() : String("")) + "\",";
            json += "\"ap_ip\":\"" + (r ? WiFi.softAPIP().toString() : String("")) + "\",";
            json += "\"sta_ssid\":\"" + (r ? WiFi.SSID() : String("")) + "\",";
            json += "\"sta_ip\":\"" + (r ? WiFi.localIP().toString() : String("")) + "\",";
            json += "\"sta_connected\":" + String(r && WiFi.status() == WL_CONNECTED ? "true" : "false") + ",";
        }
        json += "\"mdns_name\":\"" + mdnsName + "\",";
        json += "\"mdns_address\":\"" + mdnsName + ".local\",";
        json += "\"osc_target\":\"" + oscTarget + "\",";
        json += "\"osc_port\":" + String(oscPort);
        if(oscIp.length() > 0) {
            json += ",\"osc_ip\":\"" + oscIp + "\"";
        }
        json += ",\"osc_broadcast\":" + String(oscBroadcast ? "true" : "false");
        json += ",\"web_debug_console\":" + String(nidmi_web_debug_is_supported() ? "true" : "false");
        json += ",\"fw_version\":\"" NIDMI_FW_VERSION "\"";
        json += ",\"fw_variant\":\"" NIDMI_FW_VARIANT "\"";
        json += ",\"fw_board\":\"" + String(Board::NAME) + "\"";   // hardware/Board.h
        json += ",\"number\":" + String(Instrument::number());       // the device number (§482)
        json += ",\"fixed_ip\":\"" + FixedIp::stored() + "\"";       // the address it gives (§483)
        json += ",\"num_ip\":\"" + String(FixedIp::state()) + "\"";
        json += ",\"app_version\":\"" + String(WebApp::appVersion()) + "\"";
        json += ",\"webapp\":\"" + String(WebApp::stateName()) + "\"";
        json += ",\"webapp_fw\":\"" + String(WebApp::builtFor()) + "\"";
        json += ",\"sd\":\"" + String(SdCard::state()) + "\"";
        /* The card's identity for the park app (nidmi-salle): the base MAC burnt in
         * eFuse, the same through the cable and the WiFi, across reflashes and
         * renames. Read from eFuse, not from the radio: valid with the WiFi off. */
        {
            const uint64_t mac = ESP.getEfuseMac();
            char id[13];
            snprintf(id, sizeof id, "%02x%02x%02x%02x%02x%02x",
                     (unsigned)(mac & 0xff), (unsigned)((mac >> 8) & 0xff),
                     (unsigned)((mac >> 16) & 0xff), (unsigned)((mac >> 24) & 0xff),
                     (unsigned)((mac >> 32) & 0xff), (unsigned)((mac >> 40) & 0xff));
            json += ",\"chip_id\":\"";
            json += id;
            json += "\"";
        }
        json += "}";
        request->send(200, "application/json", json);
    });
    
    // API - Configuration Wi-Fi STA
    //
    // NOTE:
    // On ne redémarre plus automatiquement l'ESP après sauvegarde STA.
    // Le reboot auto pouvait donner l'impression que "le serveur plante"
    // (perte temporaire de l'AP, reconnexion WiFi côté client, etc.).
    // Le nom de réseau et la connexion STA seront pris en compte
    // au prochain redémarrage manuel (ou reset bouton).
    /* ── LE CABLE OU LE WIFI ────────────────────────────────────────────────
     * « On n'a pas besoin de deux acces en simultane : soit l'un, soit l'autre. »
     *
     * Qui decide de la radio : NiDMI.cpp, « LE WIFI : TROIS REGLES, UN SEUL
     * CHEF » (MESURES §155) — le forcage (/api/reseau/wifi etat=on|off),
     * l'instrument autonome (/api/reseau/autonome), puis la bascule « cable
     * prioritaire » (/api/reseau/cable-prioritaire), qui coupe la radio quand
     * le cable vit, sur une preuve de vie qui ne ment pas — des trames recues —
     * et la rallume des qu'il se tait. Les deux options sont en NVS. La coupure
     * LIBRE reste retiree : son repli croyait linkUp(), vu vrai sur un lien
     * mort (§143). L'ESSAI ne compte que sur son minuteur : il coupe la radio N
     * secondes, mesure le tas, la rallume — sur TOUS les builds ; refuse quand
     * une regle tient deja la radio coupee. */
    server.on("/api/reseau/liens", HTTP_GET, [](AsyncWebServerRequest *request){
        String j = "{\"wifi\":";
        j += serverCore.radioWifiAllumee() ? "true" : "false";
        j += ",\"usb\":" + nidmi_usbnet::etatJson();
        j += ",\"essai_wifi\":" + nidmi_essaiWifiJson();
        j += ",\"cable\":" + nidmi_cablePrioritaireJson();
        j += ",\"lien_mort\":" + nidmi_lienMortJson() + "}";
        request->send(200, "application/json", j);
    });

    server.on("/api/reseau/cable-prioritaire", HTTP_POST, [](AsyncWebServerRequest *request){
        const String etat = request->hasParam("etat", true)
                          ? request->getParam("etat", true)->value() : String("");
        if (etat != "on" && etat != "off") {
            request->send(400, "application/json",
                "{\"status\":\"error\",\"message\":\"etat=on ou etat=off\"}");
            return;
        }
        nidmi_demanderCablePrioritaire(etat == "on");
        request->send(200, "application/json",
            String("{\"status\":\"ok\",\"prioritaire\":") + (etat == "on" ? "true" : "false") +
            ",\"message\":\"applique dans la seconde ; memorise au premier silence (3 s au moins), "
            "ou tout de suite avant un redemarrage demande\"}");
    });

    /* INSTRUMENT AUTONOME (MESURES §155) : le WiFi coupe, cable branche ou
     * non — on ne branche l'instrument a l'ordinateur que pour le configurer.
     * Refuse sans lien reseau USB : la carte n'aurait plus aucun chemin de
     * configuration. Memorise par les ecritures differees (MESURES §184) ;
     * s("sys.standalone") fait de meme. */
    server.on("/api/reseau/autonome", HTTP_POST, [](AsyncWebServerRequest *request){
        const String etat = request->hasParam("etat", true)
                          ? request->getParam("etat", true)->value() : String("");
        if (etat != "on" && etat != "off") {
            request->send(400, "application/json",
                "{\"status\":\"error\",\"message\":\"etat=on ou etat=off\"}");
            return;
        }
        if (etat == "on" && !nidmi_usbnet::enabled()) {
            request->send(409, "application/json",
                "{\"status\":\"error\",\"message\":\"pas de lien reseau USB dans ce firmware : "
                "sans WiFi, la carte ne serait plus configurable\"}");
            return;
        }
        nidmi_demanderAutonome(etat == "on");
        request->send(200, "application/json",
            String("{\"status\":\"ok\",\"autonome\":") + (etat == "on" ? "true" : "false") +
            ",\"message\":\"applique dans la seconde ; memorise au premier silence (3 s au moins), "
            "ou tout de suite avant un redemarrage demande\"}");
    });

    /* RELANCER LE CABLE (MESURES §154) : refaire l'enumeration USB, quand
     * l'hote laisse le cable « inactive » sans jamais le reactiver (§153).
     * Coupe AUSSI le MIDI USB une a deux secondes — ici, geste manuel (panneau
     * Carte → Reseau) ; la carte ne la fait d'elle-meme qu'au demarrage, si
     * aucun geste tenu n'est passe par le MIDI USB (relanceAuDemarrage, §183).
     * Executee par nidmi_loop dans la seconde ; ici on ne fait que la demander. */
    server.on("/api/reseau/cable/relancer", HTTP_POST, [](AsyncWebServerRequest *request){
        if (!nidmi_usbnet::enabled()) {
            request->send(409, "application/json",
                "{\"status\":\"error\",\"message\":\"pas de lien reseau USB dans ce firmware\"}");
            return;
        }
        nidmi_demanderRelanceCable();
        request->send(200, "application/json",
            "{\"status\":\"ok\",\"message\":\"relance dans la seconde : le cable repart, puis revient\"}");
    });

    server.on("/api/reseau/wifi", HTTP_POST, [](AsyncWebServerRequest *request){
        const String etat = request->hasParam("etat", true)
                          ? request->getParam("etat", true)->value() : String("");
        /* on / off : le FORCAGE (MESURES §155) — la radio allumee quelle que
         * soit la regle, jusqu'a etat=off ou au redemarrage ; off rend la main
         * a la regle (autonomie, cable prioritaire), il ne coupe pas a
         * l'aveugle. Le meme que s("sys.wifi") dans un script. */
        if (etat == "on" || etat == "off") {
            nidmi_demanderWifiForce(etat == "on");
            request->send(200, "application/json", etat == "on"
                ? "{\"status\":\"ok\",\"wifi\":\"force allume dans la seconde, jusqu'a etat=off ou redemarrage\"}"
                : "{\"status\":\"ok\",\"wifi\":\"la regle reprend la main dans la seconde\"}");
            return;
        }
        if (etat == "essai" && nidmi_regleTientLeWifiCoupe()) {
            request->send(409, "application/json",
                "{\"status\":\"error\",\"message\":\"Une regle tient le WiFi coupe (cable prioritaire "
                "ou instrument autonome) : l'essai n'a rien a couper.\"}");
            return;
        }
        if (etat == "essai") {
            long d = request->hasParam("duree", true)
                   ? request->getParam("duree", true)->value().toInt() : 10;
            if (d < 5)  d = 5;     // la mesure « WiFi coupe » est prise a 3 s
            if (d > 60) d = 60;    // borne le pire cas : d secondes sans reseau
            request->send(200, "application/json",
                "{\"status\":\"ok\",\"essai\":\"WiFi coupe dans 300 ms, pour " + String(d) +
                " s\",\"message\":\"La carte ne repondra plus pendant ce temps. Le WiFi revient "
                "sur minuteur, quoi qu'il arrive. Resultat dans /api/reseau/liens.\"}");
            nidmi_requestEssaiWifi((unsigned long)d * 1000UL);
            return;
        }
        request->send(400, "application/json",
            "{\"status\":\"error\",\"message\":\"etat=on (forcer), etat=off (rendre la main), etat=essai\"}");
    });

    /* LES IDENTIFIANTS DU RESEAU (MESURES §158). Par le WiFi, l'app ne relit
     * pas le mot de passe (§159) : son champ y est vide. Or la route exigeait
     * `pass` et l'ecrivait meme vide — « Connecter » sans retaper effacait donc
     * le mot de passe enregistre, et la carte ne rejoignait plus le reseau
     * (vecu le 24/09 : has_pass faux).
     *   pass absent, vide, ou identique -> on GARDE le mot de passe enregistre ;
     *   open=1              -> reseau OUVERT, declare, jamais par defaut ;
     *   nouveau reseau sans mot de passe ni open=1 -> refuse ;
     *   rien a changer      -> aucune ecriture, aucun redemarrage.
     * Ecrit dans le gestionnaire : geste du panneau Carte, qui redemarre la carte
     * (exception dite au §157). */
    server.on("/api/sta", HTTP_POST, [](AsyncWebServerRequest *request){
        auto par = [&](const char* n) -> String {
            return request->hasParam(n, true) ? request->getParam(n, true)->value() : String("");
        };
        const String ssid = par("ssid");
        if (!ssid.length()) {
            request->send(400, "application/json",
                "{\"status\":\"error\",\"message\":\"ssid requis\"}");
            return;
        }
        const String pass = par("pass");
        const bool ouvert = par("open") == "1";
        const String ip = par("ip"), gateway = par("gw"), subnet = par("sn");
        const bool ipFixe = ip.length() && gateway.length() && subnet.length();

        Preferences preferences;
        preferences.begin("nidmi", false);
        const String ssidAvant = preferences.getString("sta_ssid", "");
        const String passAvant = preferences.getString("sta_pass", "");
        const bool avaitPass = passAvant.length() > 0;
        if (ssid != ssidAvant && !pass.length() && !ouvert) {
            preferences.end();
            request->send(400, "application/json",
                "{\"status\":\"error\",\"message\":\"nouveau reseau : mot de passe requis "
                "(ou open=1 pour un reseau ouvert)\"}");
            return;
        }
        // Le champ montre le mot de passe enregistre (par le cable, §159) :
        // « Connecter » le renvoie tel quel, ce n'est pas un changement.
        const bool changePass = (pass.length() && pass != passAvant) || (ouvert && avaitPass);
        if (ssid == ssidAvant && !changePass && !ipFixe) {
            preferences.end();
            request->send(200, "application/json",
                "{\"status\":\"ok\",\"reboot\":false,\"message\":\"rien a changer : "
                "le mot de passe enregistre est garde\"}");
            return;
        }
        if (ssid != ssidAvant) preferences.putString("sta_ssid", ssid);
        if (changePass) preferences.putString("sta_pass", ouvert ? String("") : pass);
        if (ipFixe) {
            preferences.putString("sta_ip", ip);
            preferences.putString("sta_gw", gateway);
            preferences.putString("sta_sn", subnet);
        }
        preferences.end();

        // Reboot différé (~2 s, géré dans nidmi_loop) pour appliquer la config STA :
        // g_staSsid/g_staPass ne sont lus qu'au boot. L'AP reste actif (APSTA),
        // donc l'accès web n'est pas perdu. La réponse part avant le redémarrage.
        nidmi_requestReboot((String("wifi · ") + request->client()->remoteIP().toString()).c_str());
        request->send(200, "application/json",
            String("{\"status\":\"ok\",\"reboot\":true,\"mot_de_passe\":\"")
            + (changePass ? (ouvert ? "ouvert" : "remplace") : "garde") + "\"}");
    });

    /* LES IDENTIFIANTS STA ENREGISTRES. Le mot de passe (`pass`) n'est rendu
     * qu'a une connexion arrivee PAR LE CABLE (MESURES §159) : le point d'acces
     * de la carte a un mot de passe public, et quiconque a portee lirait sinon
     * celui du reseau qu'elle rejoint. Par le WiFi : `has_pass` seulement, et
     * pas de cle `pass` — son absence dit a l'app pourquoi le champ est vide. */
    server.on("/api/sta/status", HTTP_GET, [](AsyncWebServerRequest *request){
        try {
            Preferences preferences;
            preferences.begin("nidmi", true);
            String ssid = preferences.getString("sta_ssid", "");
            String pass = preferences.getString("sta_pass", "");
            String ip   = preferences.getString("sta_ip",  "");
            String gw   = preferences.getString("sta_gw",  "");
            String sn   = preferences.getString("sta_sn",  "");
            preferences.end();
            
            const bool cable = nidmi_usbnet::parLeCable(request->client()->localIP(),
                                                        request->client()->remoteIP());
            String json = "{";
            json += "\"ssid\":\"" + nidmi_json_chaine(ssid) + "\",";
            json += "\"has_pass\":" + String(pass.length()>0 ? "true" : "false") + ",";
            if (cable) json += "\"pass\":\"" + nidmi_json_chaine(pass) + "\",";
            json += "\"ip\":\"" + ip + "\",";
            json += "\"gw\":\"" + gw + "\",";
            json += "\"sn\":\"" + sn + "\"";
            json += "}";
            request->send(200, "application/json", json);
        } catch (...) {
            request->send(500, "application/json", "{\"error\":\"NVS read failed\"}");
        }
    });
    
    // API - Configuration mDNS
    server.on("/api/mdns", HTTP_POST, [](AsyncWebServerRequest *request){
        if(request->hasParam("name", true)){
            String name = request->getParam("name", true)->value();
            
            Preferences preferences;
            preferences.begin("nidmi", false);
            preferences.putString("mdns_name", name);
            preferences.end();
            
            request->send(200, "application/json", "{\"status\":\"ok\"}");
        } else {
            request->send(400, "application/json", "{\"error\":\"name required\"}");
        }
    });
    
    // API - Statut mDNS
    server.on("/api/mdns/status", HTTP_GET, [](AsyncWebServerRequest *request){
        Preferences preferences;
        preferences.begin("nidmi", false);
        String name = preferences.getString("mdns_name", "nidmi");
        preferences.end();
        String json = "{";
        json += "\"name\":\"" + name + "\"";
        json += "}";
        request->send(200, "application/json", json);
    });
}
