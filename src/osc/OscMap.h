#pragma once
/* OSC LEARN (MESURES §413): an OSC address learnt on a target, like a CC (CcMap). The card has NO native OSC
 * address (Gaël, 04/12: a tablet's button and the app's mute would fight over a track): what an OSC message
 * does is what was LEARNT for its address, nothing else — and scripts' osc.in, as before.
 *
 * TWO TABLES, by what the target is:
 *   - the COMPOSITION's — a parameter of the engine (an effect's lp_cutoff, an instrument's, a block's
 *     gain@<id>, the synth voice's, a script's): its `osc.txt`, beside `cc.txt`, reloaded with it;
 *   - the INTERFACE's — a gesture of the card, `sys.*` (transport, compositions, the test lane, talk): NVS
 *     « nidmi » key « oscmap », so it travels with the .interface, whatever composition is open.
 * One line an address: `<address>:<target>:<min>:<max>:<group>` — the address is all before the last four
 * fields. The value: an OSC message's first argument, 0..1 (clamped), spread in [min, max] as a CC's
 * (by octaves where the target moves so). A `sys.*` gesture gets [min, max] at a value > 0, and 0 at 0:
 * a button that sends 1 then 0 makes one gesture; min = max = 3 on sys.cue is « cue 3 ».
 * The values are not kept (a CC's are not): what moves comes back with the cue.
 *
 * Learning: the app arms a target (POST /api/osc-learn), the next OSC message's address is learnt —
 * announced NIDMI_OSC_LEARNT:<address>|<target>. A preparation: refused in live mode (not a GESTE);
 * applying, never refused. Tasks: the loop applies and learns (the OSC is read there); the web server
 * reads, replaces, arms — the tables under a short lock, as CcMap's. */
#include <Arduino.h>

namespace OscMap {

constexpr int MAX = 16;          // per table
constexpr int ADDRESS = 48;      // an OSC address, its terminating zero included

/* At start-up, after Repertoire::demarrer() — both tables. */
void mount();
/* The open composition changed: its table replaces the old one; learning in progress is dropped. */
void reload();

/* The loop: an OSC message `address`, its first argument. Learns if armed, applies what is learnt; the
 * number of targets moved. */
int received(const char* address, float value);

// ── Learning (the web server) ────────────────────────────────────────────────
void arm(const char* target, float min, float max, uint8_t group);
void disarm();
String armed();

// ── The tables (the web server) ──────────────────────────────────────────────
/* `interface`: the sys.* table, else the composition's. Lines separated by ';' (the API) or newlines. */
String text(bool interface);
/* Replaced, and kept (the composition's file at the silence, the NVS key at the silence). A line whose target
 * does not belong to that table is left out, and counted in `refused`. */
int setText(bool interface, const String& t, int& refused);

bool isInterfaceTarget(const char* target);   // sys.*

}  // namespace OscMap
