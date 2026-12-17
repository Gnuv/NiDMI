#include "FixedIp.h"
#include "../config/EcrituresDifferees.h"
#include "../mapping/CueStore.h"
#include "../server/ServerCore.h"
#include "../server/WebDebugConsole.h"
#include "../server/ServerCallbacks.h"

#include <Preferences.h>
#include <WiFi.h>
#include <esp_attr.h>
#include <esp_netif.h>
#include <esp_netif_net_stack.h>
#include "lwip/tcpip.h"
#include "lwip/priv/tcpip_priv.h"   // tcpip_api_call, as AsyncUDP
#include "lwip/etharp.h"
#include "lwip/netif.h"

namespace FixedIp {
namespace {

constexpr const char* NVS_SPACE = "nidmi";
constexpr uint32_t CHECK_MS = 10000, PROBE_EVERY_MS = 1000;
constexpr uint32_t FALLBACK_MAGIC = 0x46495850UL;   // "FIXP"

// Survives a software reboot (not a power cut): the next boot takes DHCP, the one after retries.
RTC_NOINIT_ATTR uint32_t s_fallbackMagic;
RTC_NOINIT_ATTR char     s_fallbackIp[16];

enum class State : uint8_t { Dhcp, Unchecked, Checking, Fixed, Fallback };
volatile State s_state = State::Dhcp;
bool s_applies = false;
String s_stored;
uint32_t s_checkStart = 0, s_lastProbe = 0;
bool s_waitSaid = false;

struct Probe {
  struct tcpip_api_call_data call;
  bool answered;
};

/* In lwIP's thread: is the gateway in the ARP table? If not, ask for it again. */
err_t probeInLwip(struct tcpip_api_call_data* c) {
  Probe* p = reinterpret_cast<Probe*>(c);
  p->answered = false;
  esp_netif_t* h = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
  struct netif* n = h ? static_cast<struct netif*>(esp_netif_get_netif_impl(h)) : nullptr;
  if (!n || !netif_is_up(n)) return ERR_OK;
  const ip4_addr_t* gw = netif_ip4_gw(n);
  if (!gw || ip4_addr_isany_val(*gw)) return ERR_OK;
  struct eth_addr* mac = nullptr;
  const ip4_addr_t* found = nullptr;
  if (etharp_find_addr(n, gw, &mac, &found) >= 0) p->answered = true;
  else etharp_request(n, gw);
  return ERR_OK;
}

}  // namespace

bool useAtBoot() {
  Preferences p;
  String ip, gw, sn;
  if (p.begin(NVS_SPACE, true)) {
    ip = p.getString("sta_ip", ""); gw = p.getString("sta_gw", ""); sn = p.getString("sta_sn", "");
    p.end();
  }
  s_stored = (ip.length() && gw.length() && sn.length()) ? ip : String();
  const bool fellBack = s_fallbackMagic == FALLBACK_MAGIC;
  s_fallbackMagic = 0;
  if (!s_stored.length()) { s_state = State::Dhcp; s_applies = false; return false; }
  if (fellBack) {
    s_state = State::Fallback; s_applies = false;
    s_fallbackIp[sizeof(s_fallbackIp) - 1] = 0;
    NIDMI_WEB_LOG("[wifi] IP fixe %s : reseau sans reponse au demarrage precedent, DHCP pris (reessaye au suivant)",
                  s_fallbackIp);
    return false;
  }
  s_state = State::Unchecked; s_applies = true;
  return true;
}

bool applies() { return s_applies; }
// Not waited for: the box joined later (cable first, then silent) still takes the fixed IP.
bool s_noWait = false;
bool settled() { return s_noWait || !s_applies || s_state == State::Fixed; }
void wontAssociate() { s_noWait = true; }
String stored() { return s_stored; }

const char* state() {
  switch (s_state) {
    case State::Unchecked: return "unchecked";
    case State::Checking:  return "checking";
    case State::Fixed:     return "fixed";
    case State::Fallback:  return "fallback";
    default:               return "dhcp";
  }
}

void loop(bool staConnected) {
  if (!s_applies || s_state == State::Fixed) return;
  const uint32_t now = millis();
  if (!staConnected) {                       // the check starts again at the next association
    if (s_state == State::Checking) s_state = State::Unchecked;
    return;
  }
  if (s_state == State::Unchecked) { s_state = State::Checking; s_checkStart = now; s_lastProbe = 0; }
  if (s_lastProbe && now - s_lastProbe < PROBE_EVERY_MS) return;
  s_lastProbe = now;
  {
    // Under the radio's lock: a switch-over destroys the interfaces (§149).
    ServerCore::LectureRadio radio(0);
    if (!radio.allumee()) return;
    Probe p{};
    tcpip_api_call(probeInLwip, &p.call);
    if (p.answered) {
      s_state = State::Fixed;
      NIDMI_WEB_LOG("[wifi] IP fixe %s : la passerelle repond", s_stored.c_str());
      return;
    }
  }
  if (now - s_checkStart < CHECK_MS) return;
  if (Cues::enLecture()) {                    // never a reboot under a playing cue
    if (!s_waitSaid) NIDMI_WEB_LOG("[wifi] IP fixe %s : passerelle muette, DHCP apres l'arret de la cue", s_stored.c_str());
    s_waitSaid = true;
    return;
  }
  strlcpy(s_fallbackIp, s_stored.c_str(), sizeof(s_fallbackIp));
  s_fallbackMagic = FALLBACK_MAGIC;
  NIDMI_WEB_LOG("[wifi] IP fixe %s : reseau sans reponse, redemarrage en DHCP", s_stored.c_str());
  s_applies = false;                          // asked once
  nidmi_requestReboot("ip fixe sans reponse");
}

bool setFromNumber(uint8_t n, bool fixed, String& why, bool& reboot) {
  reboot = false;
  if (!fixed) {
    if (!s_stored.length()) return true;
    Differe::nvsRetirer(NVS_SPACE, "sta_ip");
    Differe::nvsRetirer(NVS_SPACE, "sta_gw");
    Differe::nvsRetirer(NVS_SPACE, "sta_sn");
    s_stored = String();
    reboot = true;
    return true;
  }
  if (!n) { why = "une IP fixe demande un numero"; return false; }
  IPAddress local, gw, mask;
  {
    ServerCore::LectureRadio radio(pdMS_TO_TICKS(300));
    if (!radio.allumee() || WiFi.status() != WL_CONNECTED) {
      why = "la carte n'est pas sur le WiFi de la salle : son reseau est inconnu";
      return false;
    }
    local = WiFi.localIP(); gw = WiFi.gatewayIP(); mask = WiFi.subnetMask();
  }
  if (mask[3] != 0 || mask[2] != 255) { why = "reseau plus petit qu'un /24 : le numero ne donne pas l'adresse"; return false; }
  const IPAddress ip(local[0] & mask[0], local[1] & mask[1], local[2] & mask[2], n);
  if (ip == gw) { why = "ce numero est l'adresse de la box"; return false; }
  const String ipS = ip.toString();
  if (ipS == s_stored) return true;
  Differe::nvsChaine(NVS_SPACE, "sta_ip", ipS);
  Differe::nvsChaine(NVS_SPACE, "sta_gw", gw.toString());
  Differe::nvsChaine(NVS_SPACE, "sta_sn", mask.toString());
  s_stored = ipS;
  reboot = true;
  return true;
}

}  // namespace FixedIp
