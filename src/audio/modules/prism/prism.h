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
 *                  at; 0 = 60), 3 B reserved, u32 offset of the SECTIONS (0: none), 4 B reserved
 *   modes    modes × { f32 f, f32 t60, f32 spread_cents, f32 importance }      (most important first)
 *   variants variants × { u8 layer, u8 place, u16 reserved, f32 peak, f32 residual scale, f32 reserved,
 *                         modes × { f32 f, f32 t60, f32 amplitude, f32 phase }   (at t = 0; amplitude 0 = absent)
 *                         i16 residual[head frames] }                            (× scale / 32767)
 *   sections (optional, MESURES §468; written by scripts/prisme/layers.py) one after the other to the end of the file,
 *            each { u32 tag, u32 bytes, payload[bytes] }, payload 4-byte aligned; an unknown tag is skipped:
 *     "WTBL" the WAVETABLE read from the object's body (PROPOSITION_PRISME §10.4): u16 frames K, u16 levels L,
 *            u16 length of level 0 (a power of two), u16 harmonics at level 0, f32 f0 (Hz, at the key center),
 *            f32 times[K] (s after the strike), f32 gains[K] (each frame's peak), then the levels, each K frames of
 *            (length >> level) i16 (× gain / 32767): level l holds the harmonics up to (harmonics >> l), so a
 *            transposed table never folds past Nyquist; one cycle a frame, every frame with the same phases.
 *     "NOIS" the NOISE of the object (what its modes do not hold, from the attack residuals): u16 bands B, u16 0,
 *            B × { f32 centre (Hz), f32 gain (what a white noise of variance 1/3 through the core's band filter
 *            is multiplied by to sound as measured), f32 t60 (s) }.
 *
 * A MORPH (MESURES §456), <name>.prism too, made by scripts/prisme/morph.py from two models: both kept whole, and
 * the pairing of their modes — a SLOT is a mode of A and a mode of B that turn into each other (or one alone, faded
 * in or out). Little-endian, 4-byte aligned:
 *   header   32 B  "PRSX", u16 version (1), u16 header bytes (32), u32 offset of A, u32 bytes of A,
 *                  u32 offset of B, u32 bytes of B, u16 slots, 6 B reserved
 *   slots    slots × { u8 mode of A, u8 mode of B }   (0xFF: absent; most important first)
 *   A, B     two .prism models as above, each at its 4-byte aligned offset
 *
 * A CHAIN (version 2, MESURES §458): two to four models, one per register — the dial (and the keyboard) runs along
 * them, each link a morph of two neighbours. One slot table for the whole chain: a slot is a mode in each model that
 * turns into the next one's (0xFF where a model has none). Little-endian, 4-byte aligned:
 *   header   16 + 8 × K B  "PRSX", u16 version (2), u16 header bytes (16 + 8 K), u16 K (2..4), u16 slots,
 *                  4 B reserved, then K × { u32 offset, u32 bytes }
 *   slots    slots × K × u8   (slot j: its mode in model 0, 1, … K−1; most important first)
 *   models   K .prism models, each at its 4-byte aligned offset
 * A voice plays ONE link, chosen at its strike (prism_object_select); a dial moved while it rings moves it along that
 * link only (a ringing mode never jumps to the next link's).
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

#define PRISM_TB_LEVELS 6
#define PRISM_NZ_BANDS  8
typedef struct {
    uint16_t frames, levels, len0, harmonics;
    float f0;
    const float *times, *gains;
    const int16_t *level[PRISM_TB_LEVELS];      /* level l: frames × (len0 >> l) */
} prism_table;

typedef struct {
    uint16_t bands;
    const float *band;                          /* bands × { centre, gain, t60 } */
} prism_noise;

typedef struct {
    uint32_t rate;
    uint16_t n_modes, n_variants, head_frames;
    uint8_t  n_layers, n_places, key_center;
    const prism_mode *modes;
    const uint8_t *variants;            /* variant i at variants + i * variant_bytes */
    uint32_t variant_bytes;
    prism_table table;                  /* frames 0: none */
    prism_noise noise;                  /* bands 0: none */
} prism_model;

/* What a voice plays: one model, or the morph of two (a slot list either way; one model: slot j = mode j). A chain of
 * K models keeps them all; a, b, sa, sb are then the link prism_object_select chose (the slots that sound in it). */
#define PRISM_NO_MODE   0xFF
#define PRISM_MAX_CHAIN 4
typedef struct {
    prism_model a, b;
    uint8_t  morph;                     /* 1: a and b, paired by the slots; 0: a alone */
    uint16_t n_slots;
    uint8_t  sa[PRISM_MAX_MODES], sb[PRISM_MAX_MODES];
    uint8_t  n_chain, seg;              /* models in the chain (1: one model); the link a and b are */
    uint16_t chain_slots;
    prism_model chain[PRISM_MAX_CHAIN];
    uint8_t  cs[PRISM_MAX_CHAIN][PRISM_MAX_MODES];
} prism_object;

/* A .prism of either kind (PRSM, PRSX): 0, or -1 and why. */
int prism_object_open(prism_object *o, const void *blob, size_t bytes, char *err, size_t errlen);

/* The link of a chain at `position` (0 to 1 along the whole chain): makes a, b, sa, sb that link's, and returns where
 * the position falls in it (0 at its first model, 1 at its second) — what prism_voice_strike_object and
 * prism_voice_morph take. One model: 0; a morph of two: the position itself. */
float prism_object_select(prism_object *o, float position);

/* Where a note falls along a chain whose models are each at their own key (their key centers rising): 0 to 1, the
 * models' keys at k / (K − 1), linear in semitones between them, held at the ends. −1 when the keys do not rise
 * (morph.py --keys auto writes them; a model compiled alone stays at 60). MESURES §458. */
float prism_object_register(const prism_object *o, float note);

/* The key center the take sounds at, along the morph (semitones interpolated). */
float prism_object_key(const prism_object *o, float morph);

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
    float fa[PRISM_MAX_MODES], fb[PRISM_MAX_MODES];   /* a morph: each slot's frequency and decay in A and in B, */
    float ta[PRISM_MAX_MODES], tb[PRISM_MAX_MODES];   /*   transposed, for the glide of what rings (prism_voice_morph) */
    float morph, ratio;                               /* where the strike was along the morph; its transposition */
    float bend_r;                                     /* the bend (prism_voice_bend), a frequency ratio: 1 none */
    uint8_t glides;                                   /* 1: the slots above are set */
    float decay, rate;                                /* the resonance (× every T60), the rate rendered at */
    int   n;                                          /* modes rung, a multiple of 4 */
    const int16_t *res;                               /* the attack residual */
    float res_scale, pos, step;
    uint16_t res_frames;
    const int16_t *res2;                              /* a morph: B's residual, crossfaded with A's */
    float res2_scale, pos2, step2, res2_lp;
    uint16_t res2_frames;
    float hard;                                       /* the hardness, -1 to 1 (prism_voice_hardness) */
    float res_a, res_lp, res_wx, res_wl;              /* the residual's tilt: y = wx x + wl lp(x) */
    float buzz_amt, buzz_level, buzz_ex, buzz_g, buzz_ref; /* the rattle (prism_voice_buzz): its gap, gain, the loud motion */
    float buzz_s[3], buzz_q[3], buzz_c[3], buzz_k[3];  /* … the loose part's three resonances, struck by the contact */
    float buzz_prev;                                  /* … the body's last sample: its speed when it reaches the part */
    float buzz_tone, buzz_spread, buzz_decay, buzz_jit, buzz_gain; /* … its shape (prism_voice_buzz_shape) */
    float buzz_drift[3];                              /* … each resonance's drift, drawn at the strike */
    uint8_t buzz_sides;                               /* … 1: struck on both sides of the object's swing */
    uint32_t buzz_rng;
    float amp[PRISM_MAX_MODES];                       /* each mode's strike amplitude, velocity aside (the pressure's shape) */
    float rub[PRISM_MAX_MODES];                       /* … what the pressure feeds it a sample: amp × sqrt(1 − r²) */
    float press, press_now, press_gain;               /* the pressure (prism_voice_pressure): asked, smoothed, its scale */
    uint32_t press_rng;
    float env, rel_mul;
    uint8_t sounding;
    /* MESURES §468 — the layers of the playable instrument (PROPOSITION_PRISME §10.4) */
    float attack;                                     /* the attack residual's level (prism_voice_layers): 0 off */
    float f_ref;                                      /* the first slot's frequency as struck: stretch and brightness pivot */
    float stretch_e;                                  /* the stretch, an exponent on f / f_ref (1: as recorded) */
    float bright, btilt[PRISM_MAX_MODES];             /* the brightness, and the tilt each mode has now */
    const prism_table *wt;                            /* the wavetable layer: null off */
    float tb_level, tb_gain, tb_ratio, tb_phase, tb_T;
    float tb_pos, tb_speed, tb_loop, tb_dir;
    int8_t tb_lvl;                 /* what the last sub-block ended on: its level (-1: none yet), */
    int16_t tb_ka, tb_kb;          /* … its pair of frames, their weights, its table */
    float tb_ca, tb_cb;
    const prism_table *tb_t0;
    float nz_lv;                   /* the noise's level the last sub-block ended on */
    uint8_t nz_was;
    uint8_t tb_held, tb_live;
    const prism_noise *nz;                            /* the noise layer: null off */
    float nz_level, nz_gain, nz_color, nz_hold;
    float nz_env[PRISM_NZ_BANDS], nz_lp[PRISM_NZ_BANDS], nz_bp[PRISM_NZ_BANDS];
    float nz_f[PRISM_NZ_BANDS], nz_g[PRISM_NZ_BANDS];
    uint32_t nz_rng;
    uint8_t nz_live, gate;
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

/* The RATTLE — the « objet parasite » of a prepared object (PROPOSITION_PRISME §11.1; MESURES §457): something loose
 * on the object, struck by it when its motion passes a threshold. 0 (as recorded) to 1. The motion is the first four
 * slots (the strongest modes). Each time it reaches the threshold — a GAP, on one side only — it STRIKES the loose
 * part, as hard as it was moving (its speed at the contact, a little uneven); each strike rings the part's own three
 * short resonances, one strike per swing of the object (about 2.1, 3.4 and 5.3 kHz, 30 to 60 ms, a few per cent apart from one voice
 * to the next): a snare's wires, a rivet on a cymbal, a paper on a string. Loud strikes buzz, soft ones do not, and a
 * loud one stops buzzing as it decays. MESURES §460: it used to multiply what passed by a white noise drawn each
 * sample — a digital crackle. The threshold is the OBJECT's: (1 − 0.95 × amount) ×
 * the motion of a loud hit (the sum of the first four amplitudes, averaged over the variants of the loudest layer,
 * found at the strike) × `level`, the gain the caller gives every strike before the velocity — so the level is a volume, the
 * velocity a force. A few operations a frame while it buzzes, nothing at 0. */
void prism_voice_buzz(prism_voice *v, float amount, float level);
/* The loose part itself (MESURES §461): its first resonance's frequency (Hz), the ratio from one resonance to the next
 * (the three at tone, tone × spread, tone × spread²), the first's decay (s; the others ¾ and ½ of it), the
 * irregularity of its strikes (0-1: their force ± jitter, and each resonance drifting jitter / 6 from strike to strike),
 * the sides it is struck on (0 one, 1 both), and its gain (× the rattle's own). A change re-tunes what rings; the
 * drifts are drawn again at each strike. Before any call: 2100 Hz, 1.6, 60 ms, 0.3, one side, 1. */
void prism_voice_buzz_shape(prism_voice *v, float tone, float spread, float decay, float jitter, int sides, float gain);
/* The PRESSURE of the voice's note, 0 to 1 (MESURES §459): it SUSTAINS what was struck, as a hand rubbing the
 * object — a noise fed to every mode in proportion to its strike amplitude, scaled by sqrt(1 − r²) so that each
 * mode settles at about its amplitude × pressure × level, however long it rings (a long mode swells slowly, as a
 * bowed one). Smoothed over ~7 ms. A voice that had fallen silent while its note is held sounds again. */
void prism_voice_pressure(prism_voice *v, float pressure, float level);

/* Strike variant i: its first `profile` modes (of the model's list), gain, transposed by `semitones` (modes and
 * residual alike; the decays unchanged), rendered at `rate`. What still rings is halved first (a mallet on a
 * ringing object), mode by mode: strikes in a row stay bounded, and never cost more than the profile. */
void prism_voice_strike(prism_voice *v, const prism_model *m, int i, int profile, float gain, float semitones,
                        float rate);

/* Strike an OBJECT — one model, or the morph of two: variant ia of A and ib of B (prism_pick on each; ib ignored
 * for one model), `morph` from 0 (A) to 1 (B). Each slot's frequency and decay interpolated geometrically, its
 * amplitude linearly, its phase the nearer model's; a mode alone in its slot fades in or out with the morph; the two
 * attack residuals crossfaded. At 0 the strike of A exactly, at 1 that of B. One model: prism_voice_strike. */
void prism_voice_strike_object(prism_voice *v, const prism_object *o, int ia, int ib, float morph, int profile,
                               float gain, float semitones, float rate);

/* The morph moved while the voice rings: the frequency and decay of what rings follow (a cosf, sinf, expf and two
 * powf a slot, on a change only — like the Résonance); amplitudes stay as struck. A voice of one model: nothing. */
void prism_voice_morph(prism_voice *v, float morph);

/* Let go: the voice falls in `seconds` (60 dB); 0 or less, the object rings on. */
/* The BEND of the voice, in semitones (MESURES §462): what rings is transposed at once, its decays kept — the pitch
 * bend of its note (MPE) or of its channel. A change only: a cosf and a sinf a ringing mode. */
void prism_voice_bend(prism_voice *v, float semitones);
void prism_voice_release(prism_voice *v, float seconds, float rate);

/* ── MESURES §468, the playable instrument (PROPOSITION_PRISME §10.4): layers, each off at 0 — nothing computed ── */

/* The levels of the layers, 0 to 2: the attack residual (1 = as recorded; for the strikes to come), the wavetable and
 * the noise (0: off — not rendered at all; from the next strike when they were off, at once when they ring). A model
 * without a WTBL or NOIS section has no such layer. */
void prism_voice_layers(prism_voice *v, float attack, float table, float noise);

/* How the wavetable is read: `pos` 0..1 the moment of the sound's life (its frames, from the strike to its last),
 * `speed` the time it runs at (1 as recorded, 0 frozen at pos — a strike held as a drone, scrubbed by pos —, below 0
 * backwards), `loop` 0..1 the window from pos it turns in, back and forth (0: none). A let-go note frees it: from
 * where it is, forward at 1, its natural decay (prism_voice_gate). The Résonance slows its time as it slows the modes. */
void prism_voice_table_scan(prism_voice *v, float pos, float speed, float loop);

/* The noise's colour (-1..1: −6 dB to +6 dB an octave around 1 kHz) and its HOLD (0..1: 0 it falls as measured, 1 it
 * lasts while the note is held — the breath). */
void prism_voice_noise_shape(prism_voice *v, float color, float hold);

/* The note held (1) or let go (0): the table freed, the noise's hold dropped. */
void prism_voice_gate(prism_voice *v, int held);

/* The STRETCH of the object, -1..1: the modes' frequencies f_ref × (f / f_ref)^(2^(stretch/2)) — from a string's
 * series towards a bell's (1) or squeezed (-1). What rings follows (a change only: a cosf, sinf, powf a mode). */
void prism_voice_stretch(prism_voice *v, float stretch);

/* The BRIGHTNESS, -1..1: the modes above the first × (f / f_ref)^b (±6 dB an octave, −24 dB to +12 dB at most) — what
 * rings follows at once (a change only), unlike the hardness, which is the next strike's mallet. */
void prism_voice_bright(prism_voice *v, float bright);

/* The DETAIL lowered while the voice rings: its last modes dropped (they cost nothing from then); raising it takes
 * the next strike. */
void prism_voice_profile(prism_voice *v, int profile);

/* ADDS frames to out. Returns 1 while the voice sounds, 0 once it is silent (the caller frees it). */
int prism_voice_render(prism_voice *v, float *out, int frames);

#ifdef __cplusplus
}
#endif
#endif
