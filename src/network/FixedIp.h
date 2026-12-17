#pragma once
// src/network/FixedIp.h — THE NUMBER GIVES THE IP (PROPOSITION_DISPOSITIF §4.2, MESURES §483).
//
// A card numbered 4 can take the address <the room's network>.4 on the box's WiFi, the way a Pi
// son is known by the end of its fixed IP. The fixed IP itself already existed (`sta_ip`, `sta_gw`,
// `sta_sn` in NVS, applied by WiFi.config() at boot, BEFORE WiFi.begin()): nothing is reconfigured
// while the radio runs — that made the card crash before (§161, §374). This module:
//   - SETS it from the number: the network, gateway and mask the card has from the box at the
//     moment of the gesture, then a reboot;
//   - CHECKS it at boot: the gateway must answer (ARP) within 10 s of the association. In another
//     room (another box), it does not: the card notes it in RTC memory and reboots in DHCP, says
//     so (`[wifi] IP fixe … : reseau sans reponse, DHCP pris`, state "fallback"), and tries the
//     fixed IP again at the boot after. Never while a cue plays: it waits for the stop.
#include <Arduino.h>

namespace FixedIp {

/* At boot, once: whether the stored fixed IP is used this time (not after a failed check). */
bool useAtBoot();
/* Whether a fixed IP is applied this boot (read by the reconnection too). */
bool applies();
/* Whether the boot's verdict is known: no fixed IP, its gateway answered, or the fallback. The cue
 * played at boot waits for it (§483): a playing cue holds the fallback's reboot, and the card
 * would stay unreachable on a silent network. `wontAssociate()`: the WiFi will not join the box
 * at this boot (no network, the cable first) — nothing to wait for. */
bool settled();
void wontAssociate();
/* The loop, every turn: the gateway check while it is due. */
void loop(bool staConnected);
/* "dhcp" (none stored), "checking", "fixed" (its gateway answered), "fallback" (DHCP after a
 * failed check), "unchecked" (stored, not yet associated). */
const char* state();
/* The stored fixed IP ("" : none). */
String stored();

/* From the number: `n` > 0 and `fixed` writes <network>.n (the reboot is asked by the caller when
 * `reboot`); `fixed` false removes the fixed IP. Called under no lock: reads the radio under its
 * own (ServerCore::LectureRadio). */
bool setFromNumber(uint8_t n, bool fixed, String& why, bool& reboot);

}  // namespace FixedIp
