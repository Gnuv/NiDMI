#pragma once
#include <Arduino.h>
struct pbuf;
struct udp_pcb;

/* THE GROUPED GO (MESURES §528): one datagram gives its dated gesture to each of a hundred cards, and
 * each acknowledges it — where a GO by HTTP is a connection per card, a dozen packets each, all at the
 * same instant. The same exchange, with no gesture, is the room's test: the card says how long the
 * packet travelled, which clock it follows and how well. Packets: GroupGoCore.h.
 *
 * Heard on the beacon's port (CardBeacon opens it and hands « NGOD » over), in lwIP's thread: the
 * arrival is dated there. Done by the loop: the gestures are the transport's, by the same doors as
 * the HTTP routes; a locked card obeys them, as it does those. */
namespace GroupGo {
/* lwIP's thread. True when the packet was one of ours. Does not free it. */
bool receive(udp_pcb* pcb, pbuf* p, uint32_t fromIp4, uint16_t port, int64_t arrivalUs);
/* The loop, every turn: a click is due to the millisecond. */
void service();
/* In /api/sync. */
String statusJson();
}
