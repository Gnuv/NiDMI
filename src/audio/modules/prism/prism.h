/*
 * prism.h — the DSP core of the prism of sound (PROPOSITION_PRISME §4, §7, §12 step 3; MESURES §445).
 *
 * Portable C99, like sfz16: tested on the computer (hardware/bench/prism_test.sh, app repository), then built
 * for the card, the Pi and the browser alike — one algorithm, only the profile changes. Allocation-free: the
 * model is the caller's blob (a .prism file, loaded whole), the voices are the caller's memory.
 *
 * A model is a take of hits on one object, compiled (scripts/prisme/compile.py): a bank of modes sorted by
 * importance, and VARIANTS — each hit of the take, with its own frequency, decay, amplitude and phase on every
 * mode (the object's real hit-to-hit variation, not a random one) and its attack residual: the first frames of
 * the real hit minus what its modes render. A voice plays the modes of one variant from t = 0 plus that residual:
 * the real hit over the residual's length, then its modes alone. The profile keeps the first modes of the list.
 *
 * <name>.prism, little-endian, every section 4-byte aligned:
 *   header   32 B  "PRSM", u16 version (1), u16 header bytes (32), u32 rate, u16 modes, u16 variants,
 *                  u16 head frames (even), u8 layers, u8 places, u8 key center (the MIDI note the take sounds
 *                  at; 0 = 60), 11 B reserved
 *   modes    modes × { f32 f, f32 t60, f32 spread_cents, f32 importance }      (most important first)
 *   variants variants × { u8 layer, u8 place, u16 reserved, f32 peak, f32 residual scale, f32 reserved,
 *                         modes × { f32 f, f32 t60, f32 amplitude, f32 phase }   (at t = 0; amplitude 0 = absent)
 *                         i16 residual[head frames] }                            (× scale / 32767)
 */
#ifndef PRISM_H
#define PRISM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PRISM_VERSION   1
#define PRISM_MAX_MODES 64

typedef struct {
    float f, t60, spread_cents, importance;
} prism_mode;

typedef struct {
    float f, t60, amp, phase;
} prism_vmode;

typedef struct {
    uint32_t rate;
    uint16_t n_modes, n_variants, head_frames;
    uint8_t  n_layers, n_places, key_center;
    const prism_mode *modes;
    const uint8_t *variants;            /* variant i at variants + i * variant_bytes */
    uint32_t variant_bytes;
} prism_model;

/* The variant's parts, read from the blob. */
uint8_t prism_variant_layer(const prism_model *m, int i);
uint8_t prism_variant_place(const prism_model *m, int i);
float   prism_variant_peak(const prism_model *m, int i);

/* 0 and the model, or -1 and why (err, errlen): a format newer than this core is refused, never played wrong. */
int prism_open(prism_model *m, const void *blob, size_t bytes, char *err, size_t errlen);

/* The choice of a variant: the nearest cell (velocity → layer, place 0-1 → place), then at random among its
 * hits, never the same one twice in a row when the cell has another (no machine gun). One picker a model. */
typedef struct {
    uint32_t rng;
    int last;
} prism_picker;

void prism_picker_init(prism_picker *p, uint32_t seed);
int  prism_pick(const prism_model *m, prism_picker *p, float velocity, float place);

typedef struct {
    float s[PRISM_MAX_MODES], q[PRISM_MAX_MODES];     /* the modes' phasors (real part = output) */
    float c[PRISM_MAX_MODES], k[PRISM_MAX_MODES];     /* r cos w, r sin w */
    float cw[PRISM_MAX_MODES], sw[PRISM_MAX_MODES];   /* cos w, sin w: a new resonance changes r only */
    float t60[PRISM_MAX_MODES];                       /* each mode's decay as measured (0: silent slot) */
    float decay, rate;                                /* the resonance (× every T60), the rate rendered at */
    int   n;                                          /* modes rung, a multiple of 4 */
    const int16_t *res;                               /* the attack residual */
    float res_scale, pos, step;
    uint16_t res_frames;
    float hard;                                       /* the hardness, -1 to 1 (prism_voice_hardness) */
    float res_a, res_lp, res_wx, res_wl;              /* the residual's tilt: y = wx x + wl lp(x) */
    float env, rel_mul;
    uint8_t sounding;
} prism_voice;

void prism_voice_init(prism_voice *v);

/* The RESONANCE: every mode's decay time × factor (1 = the object as recorded; 4, a dry knock rings like a bell;
 * 0.25, a bell is muffled) — the strikes to come, and the modes that ring now (one expf a mode). The attack's
 * residual is the real hit's and is not stretched. */
void prism_voice_decay(prism_voice *v, float factor);

/* The HARDNESS of the mallet, -1 to 1 (0 = as recorded), for the strikes to come (PROPOSITION_PRISME §11: a filter
 * on the excitation). Harder, brighter: the modes above the first (the strongest) tilted by their frequency —
 * (f / f of the first)^h, +6 dB an octave at 1 (+12 at most), -6 at -1 (-24 at most); those under it untouched: a soft
 * mallet takes highs away, it does not add lows (MESURES §454) — and the attack residual tilted alike, a one-pole shelf: above 0 its
 * highs raised (+9.5 dB at 1, from ~2 kHz), below 0 lowpassed (12 kHz × 2^(5h): 375 Hz at -1). Costs nothing at
 * render but the residual's 100 ms; the modes are tilted once, at the strike. */
void prism_voice_hardness(prism_voice *v, float h);

/* Strike variant i: its first `profile` modes (of the model's list), gain, transposed by `semitones` (modes and
 * residual alike; the decays unchanged), rendered at `rate`. What still rings is halved first (a mallet on a
 * ringing object), mode by mode: strikes in a row stay bounded, and never cost more than the profile. */
void prism_voice_strike(prism_voice *v, const prism_model *m, int i, int profile, float gain, float semitones,
                        float rate);

/* Let go: the voice falls in `seconds` (60 dB); 0 or less, the object rings on. */
void prism_voice_release(prism_voice *v, float seconds, float rate);

/* ADDS frames to out. Returns 1 while the voice sounds, 0 once it is silent (the caller frees it). */
int prism_voice_render(prism_voice *v, float *out, int frames);

#ifdef __cplusplus
}
#endif
#endif
