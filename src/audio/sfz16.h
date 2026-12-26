/**
 * sfz16.h — SFZ sampler core for the board: int16 samples, fixed-point playhead.
 *
 * Pure C99, zero dependencies, no allocation anywhere, no file I/O: the host
 * (the card loader, or the host test) decodes WAV files to int16 buffers and
 * hands them over. This file lives in the FIRMWARE (src/audio/, the
 * ClusterMapCore.h model: one home, host-tested from outside); the test that
 * proves it is hardware/bench/sfz16_test.{cpp,sh} in the app repo. The same
 * decisions that MESURES §206 measured on the S3:
 *
 *   - samples stay int16 (half the PSRAM of float32, no copy);
 *   - the playhead is fixed point: an integer frame index plus a 32-bit
 *     phase accumulator (unit 2^-32 frame) — 32-bit arithmetic only in the
 *     per-sample loop, rate resolution 2^-32 (no drift), interpolation weight
 *     15 bits (≤ 1 LSB at 16 bits);
 *   - the amplitude envelope, gains and mixing stay float (the S3 has a
 *     single-precision FPU): renders match the reference core to ≤ 2 LSB.
 *
 * Differences with engines/core/play-sfz/source/sfz.h (the WASM core, kept as
 * the browser prototype and as the parity reference):
 *   - voices live in sfz16_engine (a few KB, internal RAM on the card), not
 *     inside the instrument: an instrument is PSRAM and swappable per cue
 *     (loaded on the cue that names it, unloaded when no cue does — decision
 *     of 6 October), while the engine and its voices persist;
 *   - regions are lean (~180 o against 772): the locc/hicc arrays are gone,
 *     replaced by at most SFZ16_MAX_CC_CONDS sparse entries (and the CC
 *     crossfades by SFZ16_MAX_XF_CC);
 *   - limits REFUSE with a message (sfz16_parse/add_sample/link fill `err`),
 *     they never truncate in silence;
 *   - <global> inherits into <region> even with no <group> in between (the
 *     WASM core loses it — sfz_parse.c starts regions from group_defaults,
 *     which only receive the global at a <group> header).
 *
 * The single place sample data is touched is sfz16_read_x(): when heads +
 * streaming come (next step), that is the seam.
 */

#ifndef SFZ16_H
#define SFZ16_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ── Compile-time limits — refusing, not truncating. The tables take the room a
 *    kit needs (sfz16_count, SFZ16_SIZE), never these. ───────────────────── */
#ifndef SFZ16_MAX_REGIONS
#define SFZ16_MAX_REGIONS   1024
#endif
#ifndef SFZ16_MAX_SAMPLES
#define SFZ16_MAX_SAMPLES   512
#endif
#ifndef SFZ16_MAX_VOICES
#define SFZ16_MAX_VOICES    32
#endif
#ifndef SFZ16_MAX_CC_CONDS
#define SFZ16_MAX_CC_CONDS  4      /* distinct locc/hicc controllers per region */
#endif
#ifndef SFZ16_MAX_XF_CC
#define SFZ16_MAX_XF_CC     2      /* distinct xfin/xfout controllers per region */
#endif
#ifndef SFZ16_PATH_LEN
#define SFZ16_PATH_LEN      160
#endif

typedef enum {
    SFZ16_LOOP_NONE = 0,
    SFZ16_LOOP_ONESHOT,
    SFZ16_LOOP_CONTINUOUS,
    SFZ16_LOOP_SUSTAIN,
    SFZ16_LOOP_UNSAID              /* as the WAV says (sfz16_file_loop); without a loop there: none */
} sfz16_loop_mode;

/* Crossfade curves (xf_velcurve, xf_keycurve, xf_cccurve). */
typedef enum { SFZ16_XF_POWER = 0, SFZ16_XF_GAIN } sfz16_xf_curve;

/* How a voice choked by another group's note goes (off_mode). */
typedef enum { SFZ16_OFF_FAST = 0, SFZ16_OFF_NORMAL, SFZ16_OFF_TIME } sfz16_off_mode;

/* When a region sounds (trigger, MESURES §437). The kernel has no sustain pedal: release and release_key
 * are the same (both at the note-off). */
typedef enum {
    SFZ16_TRIG_ATTACK = 0,   /* at the note-on (default)                          */
    SFZ16_TRIG_RELEASE,      /* at the note-off, with the note-on's velocity      */
    SFZ16_TRIG_RELEASE_KEY,  /* the same, whatever a pedal says                   */
    SFZ16_TRIG_FIRST,        /* at the note-on, when no other key is down         */
    SFZ16_TRIG_LEGATO        /* at the note-on, when another key is down          */
} sfz16_trigger;

/* A region's filter (fil_type, MESURES §437) — the SFZ 1 types; a region filters only with a cutoff. */
typedef enum {
    SFZ16_FIL_LPF_2P = 0,    /* the SFZ default                                   */
    SFZ16_FIL_LPF_1P, SFZ16_FIL_HPF_1P, SFZ16_FIL_HPF_2P, SFZ16_FIL_BPF_2P, SFZ16_FIL_BRF_2P,
    SFZ16_FIL_UNSUPPORTED    /* named in the report, the region plays unfiltered  */
} sfz16_fil_type;

/* ── A sample buffer, host-owned (PSRAM on the card) ─────────────────────── */
/* How it is kept. The packed forms are made by the host from its PCM (sfz16_pack_*), read as the
 * voice plays: they never exist in a file. */
typedef enum {
    SFZ16_PCM = 0,                 /* int16                                   */
    SFZ16_ULAW,                    /* 8 bits, G.711 mu-law: half the memory, the CPU of PCM, some hiss  */
    SFZ16_IMA                      /* 4 bits, IMA steps in blocks: a quarter; mono; each voice decodes its own */
} sfz16_codec;
#define SFZ16_IMA_FRAMES 256u      /* frames of an IMA block                  */
#define SFZ16_IMA_BYTES  132u      /* its state before the first (4 bytes), then two frames a byte */

typedef struct {
    const int16_t *data;           /* interleaved frames; packed: the bytes sfz16_pack_* wrote */
    uint8_t        codec;          /* sfz16_codec                             */
    uint32_t       frames;
    uint32_t       held;           /* frames `data` really has when it is only the START of the sound, the
                                      rest coming through the engine's fetch (MESURES 497); 0 = all of them */
    uint8_t        channels;       /* 1 or 2                                  */
    float          sample_rate;    /* of the file (44100…)                    */
    float          scale;          /* kept frames per frame of the file: 0 or 1 as it is, else resampled
                                      by the host as it filled it (sfz16_resample)              */
    uint8_t        smooth;         /* the host lowered its rate: read through 8 points instead of 2, or
                                      the highs it kept would come back mirrored above (MESURES 498) */
    void          *source;         /* the host's own, for its fetch: where the rest of the sound is */
    char           path[SFZ16_PATH_LEN];
} sfz16_sample;

/* WHAT IS MADE OF A KIT that does not fit (MESURES 495-498), as far as its composition accepts: every sound in mono,
 * or each sound as its .sfz says. The opcodes, ours (other players ignore them), on a region, a group or the kit:
 *   nidmi_rate=<Hz>  the rate the sound is kept at (the file's or more: untouched)
 *   nidmi_bits=16|8|4
 *   nidmi_mono=0|1
 * They cost nothing while the kit fits. */
typedef enum { SFZ16_AS_ASKED = 0, SFZ16_MONO, SFZ16_KIT, SFZ16_LEVELS } sfz16_level;

/* ── A region: one playable zone (~180 o) ─────────────────────────────────── */
typedef struct {
    uint8_t  lokey, hikey;
    uint8_t  lovel, hivel;
    uint8_t  pitch_keycenter;
    float    pitch_keytrack;       /* percent — float, as the reference core   */
    int16_t  tune;                 /* cents                                   */
    int8_t   transpose;            /* semitones                               */
    float    pan;                  /* -100..+100 — float, as the reference    */
    float    volume_db;
    float    amp_veltrack;         /* percent                                 */

    /* DAHDSR (seconds, sustain is a 0..1 level) — same float math as the
     * reference core, so renders stay comparable. */
    float    ampeg_delay, ampeg_attack, ampeg_hold, ampeg_decay,
             ampeg_sustain, ampeg_release;

    int32_t  loop_start, loop_end; /* frames, both played; -1 = the WAV's, or the whole sample */
    int32_t  offset, end;
    uint8_t  loop_mode;

    int16_t  group, off_by;
    uint8_t  seq_length, seq_position;
    float    rand_lo, rand_hi;     /* 0..1, span only if rand_hi > rand_lo    */

    /* Sparse CC gate (the 128-entry arrays of the reference core are the
     * whole reason a region weighed 772 o). lo=0, hi=127 = no constraint. */
    uint8_t  cc_count;
    uint8_t  cc[SFZ16_MAX_CC_CONDS];
    uint8_t  cc_lo[SFZ16_MAX_CC_CONDS];
    uint8_t  cc_hi[SFZ16_MAX_CC_CONDS];

    /* Crossfades (MESURES §433) — what turns a sequence of recorded hits into
     * layers that blend instead of switching. Velocity and key crossfades are
     * fixed at the note; CC crossfades follow the controller while the voice
     * sounds. xfin_lo = xfin_hi = 0 and xfout_lo = xfout_hi = 127: none. */
    uint8_t  xfin_lovel, xfin_hivel, xfout_lovel, xfout_hivel;
    uint8_t  xfin_lokey, xfin_hikey, xfout_lokey, xfout_hikey;
    uint8_t  xf_velcurve, xf_keycurve, xf_cccurve;      /* sfz16_xf_curve     */
    uint8_t  xf_cc_count;
    uint8_t  xf_cc[SFZ16_MAX_XF_CC];
    uint8_t  xfin_locc[SFZ16_MAX_XF_CC],  xfin_hicc[SFZ16_MAX_XF_CC];
    uint8_t  xfout_locc[SFZ16_MAX_XF_CC], xfout_hicc[SFZ16_MAX_XF_CC];

    /* Variation per hit: the end of the machine-gun effect. */
    float    amp_random;           /* dB, 0..value added at each note         */
    float    pitch_random;         /* cents, ±value at each note              */
    int32_t  offset_random;        /* frames, 0..value added to offset        */

    uint8_t  note_polyphony;       /* voices of one note in one group, 0 = no limit */
    uint8_t  off_mode;             /* sfz16_off_mode, when off_by chokes it   */
    float    off_time;             /* seconds, off_mode=time                  */

    /* Keyswitches: the region sounds only while the last key pressed in the
     * instrument's switch range is sw_last (-1 = any). */
    int8_t   sw_last;
    int8_t   sw_lokey, sw_hikey, sw_default;            /* -1 = unset         */

    /* MESURES §437 — standard SFZ opcodes the mold of sound needs (PROPOSITION_MOLD §9):
     * a layer with its own release matter, a layer shifted in time, a layer in its band. */
    uint8_t  trigger;              /* sfz16_trigger                           */
    float    rt_decay;             /* dB per second held, taken off a release-triggered region */
    float    delay, delay_random;  /* seconds before the region starts: nothing plays or advances */
    uint8_t  fil_type;             /* sfz16_fil_type                          */
    uint8_t  fil_keycenter;
    float    cutoff;               /* Hz, 0 = no filter                       */
    int16_t  cutoff_cc74;          /* cents of per-channel slide              */
    float    gain_cc74;            /* dB of per-channel slide                 */
    float    resonance;            /* dB (2-pole types)                       */
    int16_t  fil_keytrack;         /* cents per key from fil_keycenter        */
    int16_t  fil_veltrack;         /* cents at velocity 127                   */

    uint8_t  mono;                 /* width=0: a stereo sample is folded      */
    uint8_t  keep_bits : 5;        /* nidmi_bits, 0 = unsaid                  */
    uint8_t  keep_mono : 2;        /* nidmi_mono + 1, 0 = unsaid              */
    uint16_t keep_rate;            /* nidmi_rate, 0 = unsaid                  */
    int16_t  sample_index;         /* filled by sfz16_link, -1 until then     */
} sfz16_region;

/* ── The instrument: regions + sample table (PSRAM on the card) ────────────
 * One block of SFZ16_SIZE bytes, its tables behind it: sfz16_place lays it out,
 * freeing the block frees everything. */
typedef struct {
    sfz16_region *regions;
    int          region_count, region_cap;

    sfz16_sample *samples;
    int          sample_count, sample_cap;

    /* Which regions a key can reach: per key, a bit per region, in their order.
     * A note reads these instead of every region (777 of them in a studio kit). */
    uint32_t     *key_regions;

    uint8_t      seq_counter[128];  /* round-robin, per note                  */

    /* Keyswitch range and state, gathered from the regions at parse time. */
    int8_t       sw_lokey, sw_hikey;  /* -1 = no keyswitch in this instrument */
    int8_t       sw_current;          /* last switch key pressed, -1 = none   */

    float        host_sample_rate;  /* engine rate, set from the loader       */
} sfz16_instrument;

#define SFZ16_KEY_WORDS(regions) (((size_t)(regions) + 31) / 32)
#define SFZ16_SIZE(regions, samples_) (sizeof(sfz16_instrument) + (size_t)(samples_) * sizeof(sfz16_sample) \
    + (size_t)(regions) * sizeof(sfz16_region) + 128 * SFZ16_KEY_WORDS(regions) * sizeof(uint32_t))

/* What the parser wants to say beyond ok / refused. */
typedef struct {
    int  regions;
    int  unknown_opcodes;          /* ignored tokens (a filter the core has
                                      no idea about, for instance)           */
    char first_unknown[24];
} sfz16_report;

/* ── The engine: voices + CC state, a few KB, INTERNAL RAM on the card ───── */

/* One sounding region instance. The playhead is the pair ipos/fpos: the
 * integer frame index and a 32-bit phase accumulator (unit 2^-32 frame);
 * inc_int/inc_frac advance them with 32-bit arithmetic only. */
typedef struct {
    uint8_t  active, note, velocity, releasing, held;
    uint8_t  stolen;              /* fading out over the engine's polyphony   */
    uint8_t  channel, channel_pressure, poly_pressure, slide;
    uint32_t age;                 /* note-on order: the oldest is stolen      */

    const sfz16_region *region;
    const sfz16_sample *sample;

    uint32_t ipos;
    uint32_t fpos;
    uint32_t inc_int;
    uint32_t inc_frac;

    uint32_t loop_start, loop_end, play_end;   /* loop_end: the first frame PAST the loop; play_end: the last one */
    uint32_t laps;                /* how many times it went back to its loop's start */

    float    amp;                 /* velocity × volume × vel/key crossfades */
    float    xfcc;                /* CC crossfade gain, ramped per block    */
    float    gain_l, gain_r;      /* after pan                            */
    float    env, env_inc;
    uint8_t  env_stage;           /* 0 delay 1 attack 2 hold 3 decay 4 sustain 5 release */
    uint32_t stage_samples;
    float    sustain_level;

    uint32_t wait;                /* frames of the region's delay still to wait (§437) */
    uint8_t  release_after_attack;/* note-off came during the delay: release at the attack's top */
    uint8_t  fil;                 /* sfz16_fil_type + 1, 0 = no filter       */
    float    fa1, fa2, fa3, fk;   /* the filter's coefficients, set at the note */
    float    fs[4];               /* its state: two per channel              */
    float    cutoff_slide;         /* smoothed CC74 value for the filter     */
    float    slide_gain;
    float    note_gain, note_goal;/* its note's gain (sfz16_strike), and where it glides */
    uint32_t note_tag;            /* its note's number there, 0 = none       */
    uint8_t  gain_slide;
    float    xfcc_inc;            /* this block's CC-crossfade ramp step     */
    uint32_t ima_next;            /* an IMA sample: the frame to decode next, */
    int16_t  ima_a, ima_b;        /* the two frames before it,               */
    uint8_t  ima_step;            /* and the step the decoder is at          */
    uint32_t ahead;               /* a smooth sample: the frame to read next, */
    int16_t  past[2][8];          /* and the eight before it                 */
} sfz16_voice_state;

/* Held MIDI notes are sparse even when the instrument listens to all 16 channels. */
typedef struct {
    float roll;
    uint16_t onset;
    uint8_t channel, note, velocity, pressure;  /* velocity zero marks a free entry */
    uint32_t tag;                               /* the note's number and gain (sfz16_strike), for its release sounds */
    float    gain;
} sfz16_key;

/* A SOUND READ AS IT PLAYS (MESURES 497). For a sample whose `held` is short of its `frames`, the engine asks the
 * host, at each block and each time a window ends, where the frames from `frame` on are. `data` begins with
 * frame `first` and has `count` of them, in the sample's own codec (0: none there; an IMA window begins with a
 * block). It holds `frame` AND the next one, unless the sound ends there: a ring repeats its beginning after its
 * end. In a loop, the frame past its end is the loop's first again. `ready`: the first frame
 * that has NOT come yet, wherever the ones before it are kept. Called from the audio: it never waits. A voice about to
 * run dry leaves in 5 ms, on the frames it has. */
typedef struct { const void *data; uint32_t first, count, ready; } sfz16_window;
typedef void (*sfz16_fetch)(void *host, int voice, const sfz16_sample *s, uint32_t frame, sfz16_window *w);

typedef struct {
    sfz16_instrument *inst;         /* current instrument, NULL = silent       */
    sfz16_voice_state voices[SFZ16_MAX_VOICES];
    uint8_t           max_voices;   /* polyphony, 0 = every voice: beyond it the
                                       oldest sounding voice fades in 5 ms     */
    uint32_t          clock;        /* note-on counter, for the voices' age   */
    uint8_t           cc[128];      /* CC state survives instrument swaps     */
    float             host_sample_rate;

    sfz16_key         keys[128];
    uint8_t           channel_pressure[16], slide[16];
    sfz16_fetch       fetch;         /* NULL: a sound stops where its `held` ends */
    void             *fetch_host;
    uint32_t          starved;       /* voices that left for want of data */
    uint32_t          frames;        /* key onset uses this clock / 256 */
    uint32_t          strike_tag;    /* what the next note-on takes (sfz16_strike); 0: nothing, a gain of 1 */
    float             strike_gain;
} sfz16_engine;

/* ── Public API ──────────────────────────────────────────────────────────── */

/* How many regions and samples a text can make at most: what to give SFZ16_SIZE. Over the limits, the limits:
 * sfz16_parse refuses. */
void sfz16_count(const char *text, size_t len, int *regions, int *samples);

/* The farthest frame of the file a region starts `sample` from (offset, offset_random): what a START of it must cover. */
uint32_t sfz16_farthest(const sfz16_instrument *inst, int sample);

/* Lays an empty instrument out in `mem` (SFZ16_SIZE(regions, samples) bytes, aligned for a pointer). */
sfz16_instrument *sfz16_place(void *mem, int regions, int samples, float host_sample_rate);

/* A voice leaves now, in 5 ms: its host cannot bring the rest of its sound. */
void sfz16_fade(sfz16_voice_state *v, float host_sample_rate);

/* Reset an instrument to empty, its tables where they are. */
void sfz16_init(sfz16_instrument *inst, float host_sample_rate);

/* Parse SFZ text into regions AND the sample table: every distinct sample
 * path becomes one sfz16_sample entry with data=NULL, which the host fills
 * (decode the WAV to int16 into PSRAM, set data/frames/channels/sample_rate)
 * before sfz16_link. Returns 0, or -1 with a refusal in `err` (too many
 * regions, too many distinct samples, path too long, more CC conditions
 * than the sparse table holds). Never truncates in silence. `rep` may be
 * NULL. */
int sfz16_parse(sfz16_instrument *inst, const char *text, size_t len,
                sfz16_report *rep, char *err, size_t err_len);

/* MONO (the SFZ opcode width=0). The host folds the sample when it fills it: half the memory, half the
 * reading. sfz16_wants_mono: every region that names this sample says so — a sample one of them wants in
 * stereo stays stereo for all. sfz16_fold: (left + right) / 2, the level a centred sound had (the two
 * layouts go through the same pan gains); `mono` may be `stereo` itself. */
int  sfz16_wants_mono(const sfz16_instrument *inst, int sample);
void sfz16_fold(int16_t *mono, const int16_t *stereo, uint32_t frames);

/* PACKED (MESURES 495) — a last resort of the host, when the kit does not fit even in mono. Frames in,
 * given in as many calls as the host likes (IMA: every call but the last a multiple of SFZ16_IMA_FRAMES).
 * mu-law may pack in place, and takes stereo as twice the frames. */
typedef struct { int32_t pred; int32_t step; uint8_t begun; } sfz16_ima_state;   /* zero before the first call */
void     sfz16_pack_ulaw(uint8_t *out, const int16_t *mono, uint32_t frames);
uint32_t sfz16_pack_ima(uint8_t *out, const int16_t *mono, uint32_t frames, sfz16_ima_state *st);   /* bytes written */
uint32_t sfz16_bytes(sfz16_codec codec, uint32_t frames, uint8_t channels);      /* what `frames` take */

/* WHAT ONE SOUND BECOMES. `want`: what is asked of it when its kit is at `level` — between the regions that name it,
 * the most careful wins; those that say nothing are not heard. `keep`: what the host then makes of the file, on a
 * board of rate `board` (0: never bring it to the board's). A LOOPED sound never changes its rate, its loop would
 * change pitch. 4 bits are mono. */
typedef struct { uint32_t rate; uint8_t bits, mono; } sfz16_want;    /* 0, 16, 0: as it is */
typedef struct {
    uint8_t  codec, channels;
    uint8_t  smooth;               /* its rate was lowered: for sfz16_sample.smooth, and the lower cut */
    uint32_t up, down;             /* resample by up / down; equal: not at all */
} sfz16_keep;
sfz16_want sfz16_want_of(const sfz16_instrument *inst, int sample, int level);
int        sfz16_looped(const sfz16_instrument *inst, int sample);
/* The loop of a sound of `frames` frames: 0 none, 1 the same for every region that loops it (`start`, `end`: the frame
 * read after `end` - 1 is `start`), 2 the same, and one of them leaves it at the release (loop_sustain), -1 they differ. */
int        sfz16_loop_of(const sfz16_instrument *inst, int sample, uint32_t frames, uint32_t *start, uint32_t *end);
/* The loop a WAV carries (`end`: its last frame, as in the .sfz): 0 without one. `read`: `n` bytes of the file from `at`
 * on, false when it cannot. Asked only when a region of `sample` leaves something to the file; given to them BEFORE
 * anything is decided of the sound (sfz16_looped, sfz16_loop_of, a note). */
typedef int (*sfz16_read)(void *host, uint32_t at, void *dst, uint32_t n);
int        sfz16_takes_file_loop(const sfz16_instrument *inst, int sample);
int        sfz16_wav_loop(sfz16_read read, void *host, uint32_t size, uint32_t *start, uint32_t *end);
void       sfz16_file_loop(sfz16_instrument *inst, int sample, uint32_t start, uint32_t end);
/* Is this voice going round its loop: until its key is released (loop_sustain), or its release is over (loop_continuous). */
int        sfz16_looping(const sfz16_voice_state *v);
sfz16_keep sfz16_keep_as(sfz16_want want, int looped, uint8_t channels, uint32_t rate, uint32_t board);
uint32_t   sfz16_kept_bytes(sfz16_keep keep, uint32_t frames);

/* RESAMPLED ONCE, AS IT IS LOADED (MESURES 496): down only, through a long low-pass, so that nothing is left
 * to fold and a sound at the board's own rate is read frame by frame, without interpolation. The host owns the
 * two blocks; the table is kept from a sound to the next of the same rates.
 *   sfz16_resample_ratio: up / down, reduced (48000 -> 44100: 147 / 160). 0 when it is not worth it: going up,
 *     equal, or rates with too little in common — the voice then reads the file's rate, as always.
 *   sfz16_resample_begin: `smooth` cuts a little lower, for what 8 points then leave of the mirrored highs.
 *   sfz16_resample: `frames` of one channel, `stride` apart, in as many calls as the host likes, `last` on the
 *     last one; `out` (same stride) may be `in`. Returns the frames written: ceil(all * up / down) in the end. The last call also
 *     writes the 32 frames at most the low-pass held back: in pieces and in place, leave them room. */
#define SFZ16_RS_TAPS 704
typedef struct {
    uint32_t up, down, taps;
    uint32_t in, out;              /* frames taken, written                                          */
    uint32_t src, phase, at;       /* the next one written is phase / up after frame src; where past goes on */
    uint32_t scale;                /* of the table: 2^scale is 1                                     */
    int16_t  past[2 * SFZ16_RS_TAPS + 8];
} sfz16_resampler;
int      sfz16_resample_ratio(uint32_t from, uint32_t to, uint32_t *up, uint32_t *down);
size_t   sfz16_resample_table(uint32_t up, uint32_t down);         /* its bytes                       */
void     sfz16_resample_begin(sfz16_resampler *r, int16_t *table, uint32_t up, uint32_t down, int smooth);
void     sfz16_resample_again(sfz16_resampler *r);                 /* another sound of the same rates */
uint32_t sfz16_resample(sfz16_resampler *r, const int16_t *table, int16_t *out, const int16_t *in,
                        uint32_t frames, uint32_t stride, int last);
uint32_t sfz16_resampled(uint32_t frames, uint32_t up, uint32_t down);

/* Refuses (naming it in `err`) if a sample still has no data — a missing
 * file on the card, not silence. */
int sfz16_link(sfz16_instrument *inst, char *err, size_t err_len);

/* Engine. Kept apart from the instrument: voices are the audio path, they
 * live in internal RAM and persist across instrument swaps. */
void sfz16_engine_init(sfz16_engine *eng, float host_sample_rate);

/* Swap instruments (NULL = silent). Sounding voices are fast-released (3 ms)
 * against the OLD instrument: the caller keeps it alive until the voices
 * drained (query sfz16_active_voices(old) == 0, a few ms), as play-list
 * keeps a stream for the fading clip. */
void sfz16_set_instrument(sfz16_engine *eng, sfz16_instrument *inst);

/* note-on plays the regions of trigger attack / first / legato; note-off releases them and plays those of
 * trigger release / release_key, at the note-on's velocity, rt_decay taken off for the time it was held. */
/* A NOTE WITH A GAIN OF ITS OWN (a constellation of instruments): the next note-on, and it alone, plays at `gain` and is
 * known by `tag` (not 0); sfz16_place_note then moves its gain, glided over some blocks. */
void sfz16_strike(sfz16_engine *eng, uint32_t tag, float gain);
void sfz16_place_note(sfz16_engine *eng, uint32_t tag, float gain);
void sfz16_note_on(sfz16_engine *eng, uint8_t note, uint8_t velocity);
void sfz16_note_off(sfz16_engine *eng, uint8_t note);
void sfz16_note_on_ch(sfz16_engine *eng, uint8_t channel, uint8_t note, uint8_t velocity);
void sfz16_note_off_ch(sfz16_engine *eng, uint8_t channel, uint8_t note);
/* Raw MIDI bytes. Channel is zero-based as in the status byte. */
void sfz16_midi(sfz16_engine *eng, uint8_t status, uint8_t a, uint8_t b);
void sfz16_all_notes_off(sfz16_engine *eng);
/* The CC state is read at the note (locc/hicc gates, CC crossfades) AND at
 * each render (CC crossfades follow the controller): keep eng->cc current. */
void sfz16_cc(sfz16_engine *eng, uint8_t cc, uint8_t value);
int  sfz16_active_voices(const sfz16_engine *eng);

/* Does the host have to call sfz16_render? True with an instrument, and ALSO
 * with none while voices are still sounding: set_instrument only starts their
 * fast release, a voice dies by being rendered (render never reads eng->inst).
 * A host that skips the render on a NULL instrument freezes them. */
int  sfz16_needs_render(const sfz16_engine *eng);

/* Render `frames` of stereo audio, summing every active voice into out_l and
 * out_r (float, as the reference core — the firmware converts at its bus).
 * Buffers are NOT cleared: the caller zeroes them first. */
void sfz16_render(sfz16_engine *eng, float *out_l, float *out_r, uint32_t frames);

#ifdef __cplusplus
}
#endif

#endif /* SFZ16_H */
