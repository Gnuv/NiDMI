#pragma once
#include <Arduino.h>

/* THE CARD'S BEACON (MESURES §477) — what the park shows of this card, said by the card itself.
 *
 * A server that keeps a park (the Salle) CALLS on UDP 8011: a 16-byte « NWHO » every few seconds,
 * broadcast on its networks and sent to the addresses it knows. The call names the port to answer
 * to, the period it wants and how long the call holds (its lease). The card answers to THAT address
 * only — unicast, never broadcast: twenty cards on one WiFi do not hear each other —, at that
 * period, and at once when what the park shows changes (the transport, the lock, the open
 * composition, the pages): « NCRD », a version byte, then one JSON object.
 *
 * Nobody calls: nothing is sent. A server that stops calling is forgotten when its lease ends
 * (15 s at most). Four servers at most, the oldest replaced. What it costs the card: one packet
 * RECEIVED per call (what costs on the WiFi, §82), one sent per period.
 *
 * Received in lwIP's thread by the raw API (as SharedClock); the loop builds the JSON (it reads
 * the transport, the heap, the names) into a PSRAM buffer and hands the sending back to lwIP's
 * thread — no task, no stack, no queue. Losing a beacon costs nothing: the next one says it all.
 * Packet layouts: CardBeacon.cpp. */
namespace CardBeacon {

constexpr uint16_t PORT = 8011;

/* Opens UDP 8011 (from the loop). False while the card has no network interface: ask again. */
bool begin();
/* In the loop, at the upkeep's pace (10 ms). */
void service();

/* GET /api/beacon — who listens, what was sent. */
String statusJson();

}  // namespace CardBeacon
