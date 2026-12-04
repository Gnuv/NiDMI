#pragma once
/* CARD TEXT — what the card can say of itself (talk, MESURES §410): its IP address, its MAC, its chip id,
 * the open composition's number. Composed by the LOOP every two seconds (refresh), read by the audio task
 * through Modules::cardText (Module.h): two copies, the loop writes the one nobody reads, then switches —
 * a text read is never half written. */
namespace CardText {
void begin();        // Modules::cardText points here
void refresh();      // the loop: every 2 s, the texts composed anew
const char* text(int what);
}
