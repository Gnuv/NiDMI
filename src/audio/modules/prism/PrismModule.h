/**
 * PrismModule.h — the prism of sound as an instrument of the card (PROPOSITION_PRISME §7, §12; MESURES §446, §448):
 * one voice of the DSP core (prism.c) playing the model its block was given.
 *
 * ONE external for every object. The model is a file of the SD card (/prism/<name>.prism, written by
 * scripts/prisme/compile.py), named by the cue (`instdata=<block>:<path>`), read whole into PSRAM by the card's
 * sd-card task (InstData.h) and shared by every voice that plays it. An external reads no file: it asks the card,
 * at each compute, for the data of the block it renders — the import nidmi_inst_data (Imports.cpp). Null while the
 * card reads it, or when the cue names none: silence. Another model (another cue, the file written again): the voice
 * starts over from silence — it never reads the old one again, which the card may then free.
 *
 * A note: velocity → layer, `place` (0-1, a CC) → place on the object; a variant drawn among the cell's, never the
 * same twice in a row; its first `modes` modes ring, transposed from the model's key center by `keytrack`.
 * `ring` (Résonance) multiplies every mode's decay (0.1 to 10, the ringing modes too: a dry knock made to ring as it
 * never did). Let go, the object rings on, unless `damp` (0-1) muffles it — a hand on it: 0 nothing, 0.5 gone in
 * ~0.3 s, 1 in 30 ms (MESURES §447). `hard` (Dureté, -1 to 1) is the mallet: brighter or duller than the hits
 * recorded, the modes tilted by their frequency and the attack residual filtered alike; `velhard` moves it with the
 * velocity (a soft note a softer mallet, a loud one a harder) — MESURES §454. Both last in the list: a cue line
 * written before them keeps its order.
 *
 * A MORPH is a model too (scripts/prisme/morph.py: two models and the pairing of their modes, one file): `morph`
 * (0-1, last in the list) turns the first object into the second — at the strike, and what rings follows the dial
 * (frequencies and decays; MESURES §456). A variant is drawn in each model, from the same cell. On a model of one
 * object the dial does nothing.
 *
 * MESURES §457, last in the list: `keymorph` (Morphing × clavier, -1 to 1) moves the morph with the note — a model
 * per register (PROPOSITION_PRISME §11.2): at 1, two octaves above C4 add 1 to the morph, two below take 1 away; each
 * voice keeps its own. `buzz` (Parasite, 0-1) is the rattle of a prepared object (§11.1): loud strikes buzz, soft
 * ones not; its threshold follows `level`, not the velocity.
 *
 * MESURES §458: a morph may be a CHAIN of up to four models (one per register; Morphing runs along it, each voice
 * plays the link it was struck in). `registers` (Registres, a switch): on a chain whose models are each at their own
 * key (morph.py --keys auto), the note picks its place — each model untransposed at its key, the morph between them;
 * the Morphing dial and Morphing × clavier then rest.
 *
 * MESURES §462, last: `bend` (-1..1) × `bendrange` (semitones) transposes what rings — the card sets `bend` voice by
 * voice from the pitch bend of its note's channel (MPE: of the note); `slide` (0..1, rest 0.5) — the CC 74 of its
 * channel, voice by voice too — moves the place of the strike and the morph of what rings, ± around its rest.
 *
 * MESURES §461: the loose part's own settings — `bz_level`, `bz_tone` (Hz), `bz_spread`, `bz_decay` (ms),
 * `bz_jitter`, `bz_sides` (prism_voice_buzz_shape); `buzz` still sets how easily it is reached and how hard.
 *
 * MESURES §459: `pressure` (Pression). The card sets it VOICE BY VOICE from the note's pressure (polyphonic
 * aftertouch; channel aftertouch: every voice of the channel) — the larger of it and the block's own value, which a
 * learnt CC moves for all. It sustains what was struck (prism_voice_pressure); a note-on and a note-off clear it.
 *
 * MESURES §468, last — the playable instrument (PROPOSITION_PRISME §10.4), every layer OFF at 0, not computed:
 * `modes` (Détail) from 0 (no modes; lowered while a voice rings, its last modes dropped at once); `attack` the
 * recorded attack's level; `table` the WAVETABLE read from the body (layers.py: a WTBL section; none, silence), read
 * at `tb_pos` (the moment of the sound's life), running at `tb_speed` (1 as recorded, 0 frozen — a strike held as a
 * drone —, below 0 backwards), turning back and forth in a window of `tb_loop` from tb_pos; a let-go note frees it
 * (forward, its natural decay). `noise` the NOISE drawn from the attack (a NOIS section), `nz_color` its tilt,
 * `nz_hold` how long it lasts while the note is held (1: the breath). `stretch` the modes' series stretched or
 * squeezed around the first, `bright` their tilt — both follow on what rings, good MPE gestures.
 */
#pragma once
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <new>
#include "../Module.h"

#include "prism.h"   // prism.c compiled on its own (module.json "sources"; the card's build compiles every .c)

/* On the card, Imports.cpp; in the browser, the shim of build-web.py — the worklet copies the model the app read
 * (the card's SD, the work folder) into the voice's memory (MESURES §453). */
extern "C" const void* nidmi_inst_data(uint32_t* bytes);

struct PrismModule {
  enum { P_PLACE, P_MODES, P_KEYTRACK, P_RING, P_DAMP, P_VELTRACK, P_LEVEL, P_HARD, P_VELHARD, P_MORPH, P_KEYMORPH, P_BUZZ, P_REGISTERS, P_PRESSURE,
                 P_BUZZ_LEVEL, P_BUZZ_TONE, P_BUZZ_SPREAD, P_BUZZ_DECAY, P_BUZZ_JITTER, P_BUZZ_SIDES,
                 P_BEND, P_BENDRANGE, P_SLIDE,
                 P_ATTACK, P_TABLE, P_TB_POS, P_TB_SPEED, P_TB_LOOP, P_NOISE, P_NZ_COLOR, P_NZ_HOLD, P_STRETCH, P_BRIGHT,
                 P_COUNT };

  struct State {
    prism_voice  v;
    prism_object m;                // one model, or a morph of two
    prism_picker pick, pick_b;
    const void*  data;             // the model m was opened from; null: none
    float p[P_COUNT];
    float sr, freq, vel;
    float key_morph;               // what the note adds to the morph (keymorph × its distance to C4)
    float reg_pos;                 // where the note falls along a chain of registers (-1: not one)
    uint8_t gate, strike, release, ok;
  };

  static constexpr uint32_t bytes() { return sizeof(State); }

  static void* create(void* mem, int sampleRate, const Modules::Module&) {
    State* x = new (mem) State();
    memset(x, 0, sizeof(State));
    prism_voice_init(&x->v);
    prism_picker_init(&x->pick, (uint32_t)(uintptr_t)mem ^ 0x5eed1234u);
    prism_picker_init(&x->pick_b, (uint32_t)(uintptr_t)mem ^ 0x0b0e5eedu);
    x->sr = float(sampleRate);
    x->reg_pos = -1.0f;
    x->freq = 261.6256f;
    const float def[P_COUNT] = {0.5f, 16, 1, 1, 0, 0.3f, 1, 0, 0, 0, 0, 0, 0, 0, 1, 2100, 1.6f, 60, 0.3f, 0, 0, 2, 0.5f,
                                1, 0, 0, 1, 0, 0, 0, 0, 0, 0};
    for (int i = 0; i < P_COUNT; i++) x->p[i] = def[i];
    return x;
  }

  static void clear(void* h) {
    State* x = static_cast<State*>(h);
    prism_voice_init(&x->v);
    x->gate = x->strike = x->release = 0;
  }

  static void set(void* h, uint8_t i, float v) {
    State* x = static_cast<State*>(h);
    if (i < P_COUNT) x->p[i] = v;
  }

  /* may come from another task than compute: it only leaves word for compute */
  static void note(void* h, float freq, float gate, float gain) {
    State* x = static_cast<State*>(h);
    const uint8_t g = gate > 0.0f;
    if (g && !x->gate) { x->freq = freq; x->vel = gain; x->strike = 1; }
    if (!g && x->gate) x->release = 1;
    x->gate = g;
  }

  static void compute(void* h, int frames, float**, float** out) {
    State* x = static_cast<State*>(h);
    memset(out[0], 0, sizeof(float) * frames);
    uint32_t n = 0;
    const void* d = nidmi_inst_data(&n);
    if (d != x->data) {                                  // another model, or none: from silence
      x->data = d;
      prism_voice_init(&x->v);
      x->ok = d && prism_object_open(&x->m, d, n, nullptr, 0) == 0;
    }
    if (!x->ok) { x->strike = x->release = 0; return; }
    prism_voice_decay(&x->v, x->p[P_RING]);              // a change only: one expf a ringing mode
    if (x->strike)                                       // the note's part of the morph: ±1 two octaves from C4
      x->key_morph = x->p[P_KEYMORPH] * 0.5f * log2f(x->freq / 261.6256f);
    const float slide = x->p[P_SLIDE] - 0.5f;           // the slide (CC 74, MPE): ± around its rest (§462)
    float pos = x->p[P_MORPH] + x->key_morph;            // along the whole chain (two models: the morph itself)
    if (x->p[P_REGISTERS] >= 0.5f) {                     // Registres: the note picks its place, each model at its key
      if (x->strike) x->reg_pos = prism_object_register(&x->m, 69.0f + 12.0f * log2f(x->freq / 440.0f));
      if (x->reg_pos >= 0.0f) pos = x->reg_pos;
    }
    pos += slide;                                        // … and moves the morph of what rings
    pos = pos < 0.0f ? 0.0f : pos > 1.0f ? 1.0f : pos;
    prism_voice_bend(&x->v, x->p[P_BEND] * x->p[P_BENDRANGE]);   // the pitch bend, its note's (MPE) or its channel's
    float mo = pos;
    if (x->m.n_chain > 2) {                              // where it falls in the link this voice plays
      mo = pos * float(x->m.n_chain - 1) - float(x->m.seg);
      mo = mo < 0.0f ? 0.0f : mo > 1.0f ? 1.0f : mo;
    }
    prism_voice_morph(&x->v, mo);                        // a change only, a morph only: what rings follows the dial
    prism_voice_buzz(&x->v, x->p[P_BUZZ], x->p[P_LEVEL]);
    prism_voice_buzz_shape(&x->v, x->p[P_BUZZ_TONE], x->p[P_BUZZ_SPREAD], x->p[P_BUZZ_DECAY] * 0.001f,
                           x->p[P_BUZZ_JITTER], x->p[P_BUZZ_SIDES] >= 0.5f, x->p[P_BUZZ_LEVEL]);
    prism_voice_pressure(&x->v, x->p[P_PRESSURE], x->p[P_LEVEL]);   // set voice by voice by the card (§459)
    // §468: the layers (0 = off, not computed), the table's reading, the noise's shape, the object's deformations
    prism_voice_layers(&x->v, x->p[P_ATTACK], x->p[P_TABLE], x->p[P_NOISE]);
    prism_voice_table_scan(&x->v, x->p[P_TB_POS], x->p[P_TB_SPEED], x->p[P_TB_LOOP]);
    prism_voice_noise_shape(&x->v, x->p[P_NZ_COLOR], x->p[P_NZ_HOLD]);
    prism_voice_stretch(&x->v, x->p[P_STRETCH]);
    prism_voice_bright(&x->v, x->p[P_BRIGHT]);
    prism_voice_profile(&x->v, int(x->p[P_MODES] + 0.5f));
    if (x->strike) {
      x->strike = 0;
      mo = prism_object_select(&x->m, pos);              // the link at the position: a and b are its two models
      float place = x->p[P_PLACE] + slide;               // the slide picks the place on the object too
      place = place < 0.0f ? 0.0f : place > 1.0f ? 1.0f : place;
      const int i = prism_pick(&x->m.a, &x->pick, x->vel, place);
      const int ib = x->m.morph ? prism_pick(&x->m.b, &x->pick_b, x->vel, place) : 0;
      const float semis = 12.0f * log2f(x->freq / (440.0f * exp2f((prism_object_key(&x->m, mo) - 69.0f) / 12.0f)));
      const float vt = x->p[P_VELTRACK];
      // the hardness, and how much the velocity moves it: soft → softer mallet, loud → harder (PROPOSITION §6)
      prism_voice_hardness(&x->v, x->p[P_HARD] + x->p[P_VELHARD] * (2.0f * x->vel - 1.0f));
      prism_voice_strike_object(&x->v, &x->m, i, ib, mo, int(x->p[P_MODES] + 0.5f),
                                x->p[P_LEVEL] * (1.0f - vt + vt * x->vel), semis * x->p[P_KEYTRACK], x->sr);
    }
    if (x->release) {
      x->release = 0;
      prism_voice_gate(&x->v, 0);                        // the table freed, the noise's hold dropped (§468)
      const float a = x->p[P_DAMP];
      if (a > 0.0f) prism_voice_release(&x->v, 3.0f * powf(0.01f, a), x->sr);   // 3 s at the least, 30 ms at 1
    }
    prism_voice_render(&x->v, out[0], frames);
    /* a voice never past full scale (MESURES §470): untouched under 0.8, then bent softly toward 1. The place, the
     * hardness and the layers together took one voice to four times full scale — a clipped, glitchy sound. */
    float* o = out[0];
    for (int i = 0; i < frames; i++) {
      const float a = fabsf(o[i]);
      if (a > 0.8f) o[i] = copysignf(0.8f + 0.2f * tanhf((a - 0.8f) * 5.0f), o[i]);
    }
  }
};
