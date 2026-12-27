/**
 * sfz16.c — SFZ kernel for the board: parse + voices, pure C99.
 *
 * Same behaviour as the reference core (sfz_parse.c / sfz_engine.c, kept for
 * the browser prototype and the parity test), with the decisions of
 * MESURES §206: int16 samples, split fixed-point playhead (integer frame
 * index + 32-bit phase accumulator, 32-bit arithmetic only in the per-sample
 * loop), float envelope and gains. Two deliberate fixes:
 *   - <global> inherits into <region> even with no <group> in between;
 *   - limits REFUSE with a message instead of truncating in silence.
 *
 * No allocation anywhere: everything lives in caller-owned blocks. The one
 * place sample data is read is the inline read in sfz16_render — the seam
 * where heads + streaming will plug in.
 */

#include "sfz16.h"
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <math.h>
#include <stdio.h>

/* The bench measured this kernel at -O3 (MESURES 206); it was never proven
 * at -Os, and the whole firmware stays at its long-proven -Os (platform.txt:35)
 * — the pragma keeps just this file where it was measured. */
#pragma GCC optimize ("O3")

/* ── 8 products at once ───────────────────────────────────────────────────── */

/* The sum of 8 * n8 products, shifted down: `h` on 16 bytes, `x` anywhere (up to 16 bytes past it are read). The
 * ESP32-S3 does 8 in one instruction (its manual, 1.8: ACCX holds 40 bits, SRS saturates to 32); elsewhere, the same to
 * the bit. The compiler knows nothing of the q registers: nothing stays in them from one asm to the next. */
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif
#if CONFIG_IDF_TARGET_ESP32S3
#define ALIGNED16 __attribute__((aligned(16)))
static inline int32_t dot8(const int16_t *x, const int16_t *h) {
    int32_t y;
    __asm__ volatile(
        "ee.ld.128.usar.ip q0, %[x], 16\n ee.vld.128.ip q2, %[h], 0\n ee.vld.128.ip q1, %[x], 0\n ee.zero.accx\n"
        "ee.src.q q0, q0, q1\n ee.vmulas.s16.accx q0, q2\n ee.srs.accx %[y], %[z], 0\n"
        : [y] "=r"(y), [x] "+r"(x) : [h] "r"(h), [z] "r"(0), "m"(*(const int16_t (*)[16])x), "m"(*(const int16_t (*)[8])h));
    return y;
}
/* Not inlined: its hardware loop must not meet one of the compiler's. */
static int32_t __attribute__((noinline)) dot8n(const int16_t *x, const int16_t *h, uint32_t n8, uint32_t down) {
    int32_t y;
    __asm__ volatile(
        "ee.zero.accx\n ee.ld.128.usar.ip q0, %[x], 16\n"
        "loopnez %[n], 1f\n"
        "ee.vld.128.ip q1, %[x], 16\n ee.vld.128.ip q2, %[h], 16\n ee.src.q q0, q0, q1\n"
        "ee.vmulas.s16.accx q0, q2\n ee.orq q0, q1, q1\n"
        "1: ee.srs.accx %[y], %[d], 0\n"
        : [y] "=&r"(y), [x] "+r"(x), [h] "+r"(h) : [n] "r"(n8), [d] "r"(down) : "memory");
    return y;
}
#else
#define ALIGNED16
static inline int32_t dot8(const int16_t *x, const int16_t *h) {
    return x[0] * h[0] + x[1] * h[1] + x[2] * h[2] + x[3] * h[3] + x[4] * h[4] + x[5] * h[5] + x[6] * h[6] + x[7] * h[7];
}
static int32_t dot8n(const int16_t *x, const int16_t *h, uint32_t n8, uint32_t down) {
    int64_t y = 0;
    for (uint32_t k = 0; k < 8 * n8; k++) y += (int32_t)x[k] * h[k];
    y >>= down;
    return (int32_t)(y > INT32_MAX ? INT32_MAX : y < INT32_MIN ? INT32_MIN : y);
}
#endif

/* ── small string helpers (no allocation) ────────────────────────────────── */

static int s16_strncasecmp(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        int ca = tolower((unsigned char)a[i]);
        int cb = tolower((unsigned char)b[i]);
        if (ca != cb) return ca - cb;
        if (ca == 0)  return 0;
    }
    return 0;
}

static void s16_strlcpy(char *dst, const char *src, size_t cap) {
    if (cap == 0) return;
    size_t i = 0;
    for (; src[i] && i < cap - 1; i++) dst[i] = src[i];
    dst[i] = 0;
}

/* note name → MIDI number, as the reference parser ("60" or "c4"/"f#3"). */
static int s16_note_to_midi(const char *s) {
    int all_digit = 1;
    for (const char *p = s; *p; p++) {
        if (p == s && (*p == '-' || *p == '+')) continue;
        if (!isdigit((unsigned char)*p)) { all_digit = 0; break; }
    }
    if (all_digit) return atoi(s);

    char note = (char)tolower((unsigned char)s[0]);
    const int base_tab[7] = { 9, 11, 0, 2, 4, 5, 7 }; /* a..g */
    if (note < 'a' || note > 'g') return atoi(s) ? atoi(s) : 60;
    int base = base_tab[note - 'a'];

    int idx = 1, acc = 0;
    if (s[idx] == '#') { acc = 1; idx++; }
    else if (s[idx] == 'b') { acc = -1; idx++; }

    int oct = atoi(&s[idx]);
    int midi = (oct + 1) * 12 + base + acc;
    if (midi < 0) midi = 0;
    if (midi > 127) midi = 127;
    return midi;
}

/* Reading the .sfz text, before anything plays: for size, not speed (MESURES §513). The rendering stays at -O3. */
#pragma GCC push_options
#pragma GCC optimize ("Os")

/* ── region defaults — same values as the reference parser ───────────────── */

static void region_set_defaults(sfz16_region *r) {
    memset(r, 0, sizeof(*r));
    r->hikey = 127;
    r->hivel = 127;
    r->pitch_keycenter = 60;
    r->pitch_keytrack = 100.0f;
    r->amp_veltrack = 100.0f;
    r->ampeg_attack = 0.001f;
    r->ampeg_sustain = 1.0f;
    r->ampeg_release = 0.05f;
    r->loop_mode = SFZ16_LOOP_UNSAID;
    r->loop_start = -1;
    r->loop_end = -1;
    r->end = -1;
    r->seq_length = 1;
    r->seq_position = 1;
    r->sample_index = -1;
    for (int i = 0; i < SFZ16_MAX_CC_CONDS; i++) {
        r->cc[i] = 0; r->cc_lo[i] = 0; r->cc_hi[i] = 127; /* no constraint */
    }
    /* no crossfade: fully in from 0, fully out only past 127 */
    r->xfout_lovel = r->xfout_hivel = 127;
    r->xfout_lokey = r->xfout_hikey = 127;
    for (int i = 0; i < SFZ16_MAX_XF_CC; i++) {
        r->xfout_locc[i] = r->xfout_hicc[i] = 127;
    }
    r->off_time = 0.006f;
    r->sw_last = r->sw_lokey = r->sw_hikey = r->sw_default = -1;
    r->fil_keycenter = 60;           /* trigger, fil_type (lpf_2p), cutoff 0 = none: the zeros */
}

/* The slot of a CC crossfade entry for controller `cc`, created on first use.
 * -1 when the sparse table is full (a refusal, named by the caller). */
static int xf_cc_slot(sfz16_region *t, int cc) {
    for (int i = 0; i < t->xf_cc_count; i++)
        if (t->xf_cc[i] == (uint8_t)cc) return i;
    if (t->xf_cc_count >= SFZ16_MAX_XF_CC) return -1;
    const int slot = t->xf_cc_count++;
    t->xf_cc[slot] = (uint8_t)cc;
    t->xfin_locc[slot] = t->xfin_hicc[slot] = 0;
    t->xfout_locc[slot] = t->xfout_hicc[slot] = 127;
    return slot;
}

static uint8_t s16_u7(const char *val) {
    int v = atoi(val); if (v < 0) v = 0; if (v > 127) v = 127;
    return (uint8_t)v;
}

static int8_t s16_key_or_unset(const char *val) {
    int k = s16_note_to_midi(val);
    return (int8_t)(k < 0 ? -1 : k > 127 ? 127 : k);
}

static uint8_t s16_curve(const char *val) {
    return !strcmp(val, "gain") ? SFZ16_XF_GAIN : SFZ16_XF_POWER;
}

/* ── sample table: distinct paths, registered as they are named ──────────── */

static int sample_index_of(const sfz16_instrument *inst, const char *path) {
    for (int i = 0; i < inst->sample_count; i++)
        if (!strcmp(inst->samples[i].path, path)) return i;
    return -1;
}

static int register_sample(sfz16_instrument *inst, const char *path,
                           char *err, size_t err_len) {
    int idx = sample_index_of(inst, path);
    if (idx >= 0) return idx;                       /* deduplicated */
    if (inst->sample_count >= inst->sample_cap) {
        snprintf(err, err_len, "trop de samples distincts (%d, max %d)",
                 inst->sample_count + 1, inst->sample_cap);
        return -1;
    }
    sfz16_sample *s = &inst->samples[inst->sample_count];
    s16_strlcpy(s->path, path, SFZ16_PATH_LEN);
    s->data = NULL;                                 /* the host fills it */
    s->frames = 0;
    s->held = 0;
    s->channels = 0;
    s->sample_rate = 0.0f;
    s->codec = SFZ16_PCM;
    s->scale = 0.0f;
    s->smooth = 0;
    s->source = NULL;
    return inst->sample_count++;
}

/* ── opcode application — same conversions as the reference parser ───────── */

/* Returns -1 only for a refusal (CC table full); unknown opcodes are counted
 * in `rep`, never fatal. */
static int apply_opcode(sfz16_instrument *inst, sfz16_region *t,
                        const char *key, const char *val,
                        const char *default_path,
                        sfz16_report *rep, char *err, size_t err_len) {
    char path[SFZ16_PATH_LEN];

    if (!strcmp(key, "sample")) {
        if (default_path[0] && val[0] != '/')
            snprintf(path, sizeof(path), "%s%s", default_path, val);
        else
            s16_strlcpy(path, val, sizeof(path));
        for (char *p = path; *p; p++) if (*p == '\\') *p = '/';
        if (strlen(path) >= SFZ16_PATH_LEN) {
            snprintf(err, err_len, "chemin de sample trop long : %s", val);
            return -1;
        }
        int idx = register_sample(inst, path, err, err_len);
        if (idx < 0) return -1;
        t->sample_index = (int16_t)idx;
    } else if (!strcmp(key, "lokey")) {
        t->lokey = (uint8_t)s16_note_to_midi(val);
    } else if (!strcmp(key, "hikey")) {
        t->hikey = (uint8_t)s16_note_to_midi(val);
    } else if (!strcmp(key, "key")) {
        uint8_t k = (uint8_t)s16_note_to_midi(val);
        t->lokey = t->hikey = t->pitch_keycenter = k;
    } else if (!strcmp(key, "pitch_keycenter")) {
        t->pitch_keycenter = (uint8_t)s16_note_to_midi(val);
    } else if (!strcmp(key, "lovel")) {
        t->lovel = (uint8_t)atoi(val);
    } else if (!strcmp(key, "hivel")) {
        t->hivel = (uint8_t)atoi(val);
    } else if (!strcmp(key, "tune")) {
        t->tune = (int16_t)atoi(val);
    } else if (!strcmp(key, "volume")) {
        t->volume_db = (float)atof(val);
    } else if (!strcmp(key, "amp_veltrack")) {
        t->amp_veltrack = (float)atof(val);
    } else if (!strcmp(key, "ampeg_attack")) {
        t->ampeg_attack = (float)atof(val);
    } else if (!strcmp(key, "ampeg_release")) {
        t->ampeg_release = (float)atof(val);
    } else if (!strcmp(key, "ampeg_delay")) {
        t->ampeg_delay = (float)atof(val);
    } else if (!strcmp(key, "ampeg_hold")) {
        t->ampeg_hold = (float)atof(val);
    } else if (!strcmp(key, "ampeg_decay")) {
        t->ampeg_decay = (float)atof(val);
    } else if (!strcmp(key, "ampeg_sustain")) {
        t->ampeg_sustain = (float)atof(val) / 100.0f;
    } else if (!strcmp(key, "width")) {
        const float w = (float)atof(val);
        t->mono = w == 0.0f;                      /* 100: as recorded; between the two: named, played at 100 */
        if (w != 0.0f && w != 100.0f) goto unknown;
    } else if (!strcmp(key, "nidmi_rate")) {
        const int hz = atoi(val);
        if (hz < 1000) goto unknown;
        t->keep_rate = (uint16_t)(hz < 65535 ? hz : 65535);
    } else if (!strcmp(key, "nidmi_bits")) {
        const int bits = atoi(val);
        if (bits != 16 && bits != 8 && bits != 4) goto unknown;
        t->keep_bits = (uint8_t)bits & 31;
    } else if (!strcmp(key, "nidmi_mono")) {
        if (strcmp(val, "0") && strcmp(val, "1")) goto unknown;
        t->keep_mono = (uint8_t)(1 + (val[0] == '1'));
    } else if (!strcmp(key, "pan")) {
        t->pan = (float)atof(val);
    } else if (!strcmp(key, "transpose")) {
        t->transpose = (int8_t)atoi(val);
    } else if (!strcmp(key, "pitch_keytrack")) {
        t->pitch_keytrack = (float)atof(val);
    } else if (!strcmp(key, "loop_start") || !strcmp(key, "loopstart")) {
        t->loop_start = atoi(val);
    } else if (!strcmp(key, "loop_end") || !strcmp(key, "loopend")) {
        t->loop_end = atoi(val);
    } else if (!strcmp(key, "offset")) {
        t->offset = atoi(val);
    } else if (!strcmp(key, "end")) {
        t->end = atoi(val);
    } else if (!strcmp(key, "group")) {
        t->group = (int16_t)atoi(val);
    } else if (!strcmp(key, "off_by") || !strcmp(key, "offby")) {
        t->off_by = (int16_t)atoi(val);
    } else if (!strcmp(key, "seq_length")) {
        int v = atoi(val); if (v < 1) v = 1; if (v > 128) v = 128;
        t->seq_length = (uint8_t)v;
    } else if (!strcmp(key, "seq_position")) {
        int v = atoi(val); if (v < 1) v = 1; if (v > 128) v = 128;
        t->seq_position = (uint8_t)v;
    } else if (!strcmp(key, "rand_lo") || !strcmp(key, "lorand")) {
        t->rand_lo = (float)atof(val);
    } else if (!strcmp(key, "rand_hi") || !strcmp(key, "hirand")) {
        t->rand_hi = (float)atof(val);
    } else if (!strcmp(key, "loop_mode")) {
        if      (!strcmp(val, "no_loop"))         t->loop_mode = SFZ16_LOOP_NONE;
        else if (!strcmp(val, "one_shot"))        t->loop_mode = SFZ16_LOOP_ONESHOT;
        else if (!strcmp(val, "loop_continuous")) t->loop_mode = SFZ16_LOOP_CONTINUOUS;
        else if (!strcmp(val, "loop_sustain"))    t->loop_mode = SFZ16_LOOP_SUSTAIN;
    } else if (!s16_strncasecmp(key, "locc", 4) && isdigit((unsigned char)key[4])) {
        int cc = atoi(key + 4);
        if (cc >= 0 && cc < 128) {
            int v = atoi(val); if (v < 0) v = 0; if (v > 127) v = 127;
            /* find or create the entry for this controller, tightening it */
            int slot = -1;
            for (int i = 0; i < SFZ16_MAX_CC_CONDS; i++)
                if (t->cc_count > i && t->cc[i] == (uint8_t)cc) { slot = i; break; }
            if (slot < 0) {
                if (t->cc_count >= SFZ16_MAX_CC_CONDS) {
                    snprintf(err, err_len,
                             "trop de controleurs locc/hicc distincts (max %d)",
                             SFZ16_MAX_CC_CONDS);
                    return -1;
                }
                slot = t->cc_count++;
                t->cc[slot] = (uint8_t)cc;
                t->cc_lo[slot] = 0;
                t->cc_hi[slot] = 127;
            }
            if ((uint8_t)v > t->cc_lo[slot]) t->cc_lo[slot] = (uint8_t)v;
        }
    } else if (!s16_strncasecmp(key, "hicc", 4) && isdigit((unsigned char)key[4])) {
        int cc = atoi(key + 4);
        if (cc >= 0 && cc < 128) {
            int v = atoi(val); if (v < 0) v = 0; if (v > 127) v = 127;
            int slot = -1;
            for (int i = 0; i < SFZ16_MAX_CC_CONDS; i++)
                if (t->cc_count > i && t->cc[i] == (uint8_t)cc) { slot = i; break; }
            if (slot < 0) {
                if (t->cc_count >= SFZ16_MAX_CC_CONDS) {
                    snprintf(err, err_len,
                             "trop de controleurs locc/hicc distincts (max %d)",
                             SFZ16_MAX_CC_CONDS);
                    return -1;
                }
                slot = t->cc_count++;
                t->cc[slot] = (uint8_t)cc;
                t->cc_lo[slot] = 0;
                t->cc_hi[slot] = 127;
            }
            if ((uint8_t)v < t->cc_hi[slot]) t->cc_hi[slot] = (uint8_t)v;
        }
    } else if (!strcmp(key, "xfin_lovel"))  { t->xfin_lovel  = s16_u7(val);
    } else if (!strcmp(key, "xfin_hivel"))  { t->xfin_hivel  = s16_u7(val);
    } else if (!strcmp(key, "xfout_lovel")) { t->xfout_lovel = s16_u7(val);
    } else if (!strcmp(key, "xfout_hivel")) { t->xfout_hivel = s16_u7(val);
    } else if (!strcmp(key, "xfin_lokey"))  { t->xfin_lokey  = (uint8_t)s16_note_to_midi(val);
    } else if (!strcmp(key, "xfin_hikey"))  { t->xfin_hikey  = (uint8_t)s16_note_to_midi(val);
    } else if (!strcmp(key, "xfout_lokey")) { t->xfout_lokey = (uint8_t)s16_note_to_midi(val);
    } else if (!strcmp(key, "xfout_hikey")) { t->xfout_hikey = (uint8_t)s16_note_to_midi(val);
    } else if (!strcmp(key, "xf_velcurve")) { t->xf_velcurve = s16_curve(val);
    } else if (!strcmp(key, "xf_keycurve")) { t->xf_keycurve = s16_curve(val);
    } else if (!strcmp(key, "xf_cccurve"))  { t->xf_cccurve  = s16_curve(val);
    } else if ((!strncmp(key, "xfin_locc", 9) || !strncmp(key, "xfin_hicc", 9))
               && isdigit((unsigned char)key[9])) {
        int cc = atoi(key + 9);
        if ((cc >= 0 && cc < 128) || cc == 129 || cc == 130) {
            int slot = xf_cc_slot(t, cc);
            if (slot < 0) {
                snprintf(err, err_len, "trop de controleurs xfin/xfout distincts (max %d)",
                         SFZ16_MAX_XF_CC);
                return -1;
            }
            if (key[5] == 'l') t->xfin_locc[slot] = s16_u7(val);
            else               t->xfin_hicc[slot] = s16_u7(val);
        }
    } else if ((!strncmp(key, "xfout_locc", 10) || !strncmp(key, "xfout_hicc", 10))
               && isdigit((unsigned char)key[10])) {
        int cc = atoi(key + 10);
        if ((cc >= 0 && cc < 128) || cc == 129 || cc == 130) {
            int slot = xf_cc_slot(t, cc);
            if (slot < 0) {
                snprintf(err, err_len, "trop de controleurs xfin/xfout distincts (max %d)",
                         SFZ16_MAX_XF_CC);
                return -1;
            }
            if (key[6] == 'l') t->xfout_locc[slot] = s16_u7(val);
            else               t->xfout_hicc[slot] = s16_u7(val);
        }
    } else if (!strcmp(key, "amp_random")) {
        float v = (float)atof(val); t->amp_random = v < 0.0f ? 0.0f : v > 24.0f ? 24.0f : v;
    } else if (!strcmp(key, "pitch_random")) {
        float v = (float)atof(val); t->pitch_random = v < 0.0f ? 0.0f : v > 9600.0f ? 9600.0f : v;
    } else if (!strcmp(key, "offset_random")) {
        int v = atoi(val); t->offset_random = v < 0 ? 0 : v;
    } else if (!strcmp(key, "note_polyphony")) {
        int v = atoi(val); t->note_polyphony = (uint8_t)(v < 0 ? 0 : v > SFZ16_MAX_VOICES ? SFZ16_MAX_VOICES : v);
    } else if (!strcmp(key, "off_mode")) {
        t->off_mode = !strcmp(val, "normal") ? SFZ16_OFF_NORMAL
                    : !strcmp(val, "time")   ? SFZ16_OFF_TIME : SFZ16_OFF_FAST;
    } else if (!strcmp(key, "off_time")) {
        float v = (float)atof(val); t->off_time = v < 0.0f ? 0.0f : v;
        t->off_mode = SFZ16_OFF_TIME;    /* an off_time says how: the ARIA reading */
    } else if (!strcmp(key, "sw_last"))    { t->sw_last    = s16_key_or_unset(val);
    } else if (!strcmp(key, "sw_lokey"))   { t->sw_lokey   = s16_key_or_unset(val);
    } else if (!strcmp(key, "sw_hikey"))   { t->sw_hikey   = s16_key_or_unset(val);
    } else if (!strcmp(key, "sw_default")) { t->sw_default = s16_key_or_unset(val);
    } else if (!strcmp(key, "trigger")) {
        if      (!strcmp(val, "attack"))      t->trigger = SFZ16_TRIG_ATTACK;
        else if (!strcmp(val, "release"))     t->trigger = SFZ16_TRIG_RELEASE;
        else if (!strcmp(val, "release_key")) t->trigger = SFZ16_TRIG_RELEASE_KEY;
        else if (!strcmp(val, "first"))       t->trigger = SFZ16_TRIG_FIRST;
        else if (!strcmp(val, "legato"))      t->trigger = SFZ16_TRIG_LEGATO;
        else goto unknown;                    /* a value the kernel does not know: named, not guessed */
    } else if (!strcmp(key, "rt_decay")) {
        float v = (float)atof(val); t->rt_decay = v < 0.0f ? 0.0f : v > 200.0f ? 200.0f : v;
    } else if (!strcmp(key, "delay")) {
        float v = (float)atof(val); t->delay = v < 0.0f ? 0.0f : v > 100.0f ? 100.0f : v;
    } else if (!strcmp(key, "delay_random")) {
        float v = (float)atof(val); t->delay_random = v < 0.0f ? 0.0f : v > 100.0f ? 100.0f : v;
    } else if (!strcmp(key, "fil_type") || !strcmp(key, "filtype")) {
        if      (!strcmp(val, "lpf_2p")) t->fil_type = SFZ16_FIL_LPF_2P;
        else if (!strcmp(val, "lpf_1p")) t->fil_type = SFZ16_FIL_LPF_1P;
        else if (!strcmp(val, "hpf_1p")) t->fil_type = SFZ16_FIL_HPF_1P;
        else if (!strcmp(val, "hpf_2p")) t->fil_type = SFZ16_FIL_HPF_2P;
        else if (!strcmp(val, "bpf_2p")) t->fil_type = SFZ16_FIL_BPF_2P;
        else if (!strcmp(val, "brf_2p")) t->fil_type = SFZ16_FIL_BRF_2P;
        else { t->fil_type = SFZ16_FIL_UNSUPPORTED; goto unknown; }   /* lpf_4p, pkf_2p…: unfiltered, SAID */
    } else if (!strcmp(key, "gain_cc74") || !strcmp(key, "volume_cc74")
               || !strcmp(key, "gain_oncc74") || !strcmp(key, "volume_oncc74")) {
        t->gain_cc74 = fminf(48.0f, fmaxf(-144.0f, (float)atof(val)));
    } else if (!strcmp(key, "cutoff_cc74") || !strcmp(key, "cutoff_oncc74")) {
        t->cutoff_cc74 = (int16_t)fminf(9600.0f, fmaxf(-9600.0f, (float)atof(val)));
    } else if (!strcmp(key, "cutoff")) {
        float v = (float)atof(val); t->cutoff = v < 0.0f ? 0.0f : v;
    } else if (!strcmp(key, "resonance")) {
        float v = (float)atof(val); t->resonance = v < 0.0f ? 0.0f : v > 40.0f ? 40.0f : v;
    } else if (!strcmp(key, "fil_keytrack")) {
        int v = atoi(val); t->fil_keytrack = (int16_t)(v < -1200 ? -1200 : v > 1200 ? 1200 : v);
    } else if (!strcmp(key, "fil_veltrack")) {
        int v = atoi(val); t->fil_veltrack = (int16_t)(v < -9600 ? -9600 : v > 9600 ? 9600 : v);
    } else if (!strcmp(key, "fil_keycenter")) {
        t->fil_keycenter = (uint8_t)s16_note_to_midi(val);
    } else if (strcmp(key, "default_path") != 0) {
      unknown:
        /* unknown opcode: counted and named, never fatal — a filter the core
         * does not implement must be VISIBLE, not silently dropped */
        if (rep) {
            rep->unknown_opcodes++;
            if (rep->first_unknown[0] == 0)
                s16_strlcpy(rep->first_unknown, key, sizeof(rep->first_unknown));
        }
    }
    return 0;
}

/* ── main parse — line scanner of the reference, with the <global> fix ────── */

typedef enum { S16_NONE, S16_GLOBAL, S16_CONTROL, S16_GROUP, S16_REGION } s16_section;

int sfz16_parse(sfz16_instrument *inst, const char *text, size_t len,
                sfz16_report *rep, char *err, size_t err_len) {
    if (!inst || !text) return -1;
    inst->region_count = 0;
    inst->sample_count = 0;
    if (rep) { rep->regions = 0; rep->unknown_opcodes = 0; rep->first_unknown[0] = 0; }
    if (err && err_len) err[0] = 0;

    sfz16_region group_defaults, global_defaults, current;
    region_set_defaults(&group_defaults);
    region_set_defaults(&global_defaults);
    region_set_defaults(&current);
    s16_section section = S16_NONE;
    char default_path[SFZ16_PATH_LEN]; default_path[0] = 0;

    size_t i = 0;
    char line[512];

    while (i < len) {
        size_t l = 0;
        while (i < len && text[i] != '\n' && l < sizeof(line) - 1) line[l++] = text[i++];
        if (i < len && text[i] == '\n') i++;
        line[l] = 0;

        char *cmt = strstr(line, "//");
        if (cmt) *cmt = 0;

        char *p = line;
        while (*p && isspace((unsigned char)*p)) p++;
        if (!*p) continue;

        while (*p) {
            while (*p && isspace((unsigned char)*p)) p++;
            if (!*p) break;

            if (*p == '<') {
                char hdr[16]; int hl = 0;
                p++;
                while (*p && *p != '>' && hl < 15) hdr[hl++] = *p++;
                hdr[hl] = 0;
                if (*p == '>') p++;

                if (section == S16_REGION) {
                    if (inst->region_count >= inst->region_cap) {
                        snprintf(err, err_len, "trop de regions (%d, max %d)",
                                 inst->region_cap + 1, inst->region_cap);
                        return -1;
                    }
                    inst->regions[inst->region_count++] = current;
                }

                if (!strcmp(hdr, "global")) {
                    region_set_defaults(&global_defaults);
                    /* THE FIX (seen by the bench, MESURES §206): regions
                     * inherit through group_defaults, which only met
                     * global_defaults at a <group> header — a <global> with
                     * no <group> was lost. Keep the group layer in sync
                     * while the global opcodes accumulate. */
                    section = S16_GLOBAL;
                    current = global_defaults;
                } else if (!strcmp(hdr, "control")) {
                    section = S16_CONTROL;
                } else if (!strcmp(hdr, "group")) {
                    group_defaults = global_defaults;
                    section = S16_GROUP;
                    current = group_defaults;
                } else if (!strcmp(hdr, "region")) {
                    current = group_defaults;
                    section = S16_REGION;
                }
                continue;
            }

            char key[64]; int kl = 0;
            while (*p && *p != '=' && !isspace((unsigned char)*p) && kl < 63)
                key[kl++] = (char)tolower((unsigned char)*p++);
            key[kl] = 0;
            if (*p != '=') { while (*p && !isspace((unsigned char)*p)) p++; continue; }
            p++;

            char val[SFZ16_PATH_LEN]; int vl = 0;
            const int path_like = (!strcmp(key, "sample") || !strcmp(key, "default_path"));
            if (path_like) {
                while (*p) {
                    if (isspace((unsigned char)*p)) {
                        const char *q = p;
                        while (*q && isspace((unsigned char)*q)) q++;
                        const char *w = q;
                        while (*w && !isspace((unsigned char)*w) && *w != '=') w++;
                        if (*w == '=') break;
                    }
                    if (vl < SFZ16_PATH_LEN - 1) val[vl++] = *p;
                    p++;
                }
                while (vl > 0 && isspace((unsigned char)val[vl-1])) vl--;
            } else {
                while (*p && !isspace((unsigned char)*p) && vl < SFZ16_PATH_LEN - 1)
                    val[vl++] = *p++;
            }
            val[vl] = 0;

            if (!strcmp(key, "default_path")) {
                s16_strlcpy(default_path, val, SFZ16_PATH_LEN);
                for (char *q = default_path; *q; q++) if (*q == '\\') *q = '/';
                continue;
            }
            if (apply_opcode(inst, &current, key, val, default_path,
                             rep, err, err_len) < 0)
                return -1;

            if (section == S16_GLOBAL) {
                global_defaults = current;
                group_defaults = current;    /* the fix, live */
            }
            else if (section == S16_GROUP) group_defaults = current;
        }
    }

    if (section == S16_REGION) {
        if (inst->region_count >= inst->region_cap) {
            snprintf(err, err_len, "trop de regions (%d, max %d)",
                     inst->region_cap + 1, inst->region_cap);
            return -1;
        }
        inst->regions[inst->region_count++] = current;
    }
    if (rep) rep->regions = inst->region_count;

    const size_t words = SFZ16_KEY_WORDS(inst->region_cap);
    memset(inst->key_regions, 0, 128 * words * sizeof(uint32_t));
    for (int r = 0; r < inst->region_count; r++)
        for (int k = inst->regions[r].lokey; k <= inst->regions[r].hikey && k < 128; k++)
            inst->key_regions[k * words + r / 32] |= 1u << (r % 32);

    /* keyswitches: one range per instrument, the union of what regions say;
     * the starting state is the first sw_default met */
    inst->sw_lokey = inst->sw_hikey = inst->sw_current = -1;
    for (int r = 0; r < inst->region_count; r++) {
        const sfz16_region *reg = &inst->regions[r];
        if (reg->sw_lokey >= 0 && (inst->sw_lokey < 0 || reg->sw_lokey < inst->sw_lokey))
            inst->sw_lokey = reg->sw_lokey;
        if (reg->sw_hikey >= 0 && reg->sw_hikey > inst->sw_hikey)
            inst->sw_hikey = reg->sw_hikey;
        if (reg->sw_default >= 0 && inst->sw_current < 0)
            inst->sw_current = reg->sw_default;
    }
    if (inst->sw_lokey >= 0 && inst->sw_hikey < 0) inst->sw_hikey = inst->sw_lokey;
    if (inst->sw_hikey >= 0 && inst->sw_lokey < 0) inst->sw_lokey = inst->sw_hikey;
    return 0;
}

#pragma GCC pop_options

int sfz16_wants_mono(const sfz16_instrument *inst, int sample) {
    int named = 0;
    for (int r = 0; r < inst->region_count; r++) {
        if (inst->regions[r].sample_index != sample) continue;
        if (!inst->regions[r].mono) return 0;
        named = 1;
    }
    return named;
}

void sfz16_fold(int16_t *mono, const int16_t *stereo, uint32_t frames) {
    for (uint32_t i = 0; i < frames; i++)
        mono[i] = (int16_t)(((int32_t)stereo[2 * i] + stereo[2 * i + 1]) / 2);
}

/* ── packed samples ───────────────────────────────────────────────────────── */

/* G.711 mu-law, by its formula: no table to read across the caches. */
static int32_t ulaw_expand(uint8_t u) {
    u = (uint8_t)~u;
    const int32_t t = ((((int32_t)u & 0x0F) << 3) + 0x84) << ((u >> 4) & 7);
    return (u & 0x80) ? 0x84 - t : t - 0x84;
}
/* In a table, in internal RAM on the card (512 B): two are read per frame and per voice. Filled with the engine. */
static int16_t ulaw_table[256];
static inline int32_t ulaw_decode(uint8_t u) { return ulaw_table[u]; }

void sfz16_pack_ulaw(uint8_t *out, const int16_t *mono, uint32_t frames) {
    for (uint32_t i = 0; i < frames; i++) {
        int32_t s = mono[i];
        const int32_t sign = s < 0 ? 0x80 : 0;
        if (s < 0) s = -s;
        if (s > 32635) s = 32635;
        s += 0x84;
        int32_t seg = 7;
        while (seg > 0 && !(s & (0x80 << seg))) seg--;
        out[i] = (uint8_t)~(sign | (seg << 4) | ((s >> (seg + 3)) & 0x0F));
    }
}

/* The IMA step table and index moves. Not const: in internal RAM on the card, where a voice reads them
 * for every frame (a const goes to the flash, behind the cache the samples fill). */
static int16_t ima_steps[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
    107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428,
    4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350,
    22385, 24623, 27086, 29794, 32767 };
static int8_t ima_moves[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };

/* One frame: the decoder, which the encoder runs too. */
static inline __attribute__((always_inline)) int32_t ima_advance(int32_t pred, int32_t *step, uint32_t nibble) {
    const int32_t d = ((int32_t)(2 * (nibble & 7) + 1) * ima_steps[*step]) >> 3;
    pred += (nibble & 8) ? -d : d;
    if (pred > 32767) pred = 32767; else if (pred < -32768) pred = -32768;
    int32_t s = *step + ima_moves[nibble & 7];
    *step = s < 0 ? 0 : s > 88 ? 88 : s;
    return pred;
}

static uint32_t ima_choose(int32_t pred, int32_t step, int32_t x) {
    int32_t d = x - pred;
    const uint32_t sign = d < 0 ? 8 : 0;
    if (d < 0) d = -d;
    const int32_t n = (d << 2) / ima_steps[step];       /* the nearest of (2n+1)/8 step */
    return sign | (uint32_t)(n > 7 ? 7 : n);
}

uint32_t sfz16_pack_ima(uint8_t *out, const int16_t *mono, uint32_t frames, sfz16_ima_state *st) {
    if (!frames) return 0;
    if (!st->begun) {
        /* The step a sound begins at is chosen, not climbed to: from 0 the first frames of an attack
         * would be a slope. The one that follows the first 32 frames best. */
        st->begun = 1;
        st->pred = mono[0];
        const uint32_t n = frames < 32 ? frames : 32;
        uint64_t best = ~(uint64_t)0;
        for (int32_t first = 0; first < 89; first++) {
            int32_t pred = mono[0], step = first;
            uint64_t err = 0;
            for (uint32_t i = 0; i < n; i++) {
                pred = ima_advance(pred, &step, ima_choose(pred, step, mono[i]));
                const int64_t e = mono[i] - pred;
                err += (uint64_t)(e * e);
            }
            if (err < best) { best = err; st->step = first; }
        }
    }
    uint8_t *o = out;
    int32_t pred = st->pred, step = st->step;
    for (uint32_t i = 0; i < frames; i += SFZ16_IMA_FRAMES) {
        const uint32_t n = frames - i < SFZ16_IMA_FRAMES ? frames - i : SFZ16_IMA_FRAMES;
        const int16_t p = (int16_t)pred;
        memcpy(o, &p, 2); o[2] = (uint8_t)step; o[3] = 0;
        o += 4;
        for (uint32_t k = 0; k < n; k++) {
            const uint32_t nib = ima_choose(pred, step, mono[i + k]);
            pred = ima_advance(pred, &step, nib);
            if (k & 1) *o++ |= (uint8_t)(nib << 4); else *o = (uint8_t)nib;
        }
        if (n & 1) o++;
    }
    st->pred = pred; st->step = step;
    return (uint32_t)(o - out);
}

uint32_t sfz16_bytes(sfz16_codec codec, uint32_t frames, uint8_t channels) {
    if (codec == SFZ16_ULAW) return frames * channels;
    if (codec == SFZ16_IMA) {
        const uint32_t rest = frames % SFZ16_IMA_FRAMES;
        return frames / SFZ16_IMA_FRAMES * SFZ16_IMA_BYTES + (rest ? 4 + (rest + 1) / 2 : 0);
    }
    return frames * channels * (uint32_t)sizeof(int16_t);
}

int sfz16_looped(const sfz16_instrument *inst, int sample) {
    for (int r = 0; r < inst->region_count; r++) {
        const sfz16_region *reg = &inst->regions[r];
        if (reg->sample_index == sample
            && (reg->loop_mode == SFZ16_LOOP_CONTINUOUS || reg->loop_mode == SFZ16_LOOP_SUSTAIN)) return 1;
    }
    return 0;
}

/* A region's last frame and its loop, for a sound whose last frame is `last` (`stop`: its `end`, in frames kept). The
 * .sfz and the WAV give the loop's LAST frame; here, `end` is the one past it. */
static void bounds(const sfz16_region *reg, int64_t stop, uint32_t last, uint32_t *play_end, uint32_t *start, uint32_t *end) {
    *play_end = (stop >= 0 && stop <= (int64_t)last) ? (uint32_t)stop : last;
    *start = (reg->loop_start >= 0) ? (uint32_t)reg->loop_start : 0;
    *end   = (reg->loop_end >= 0 && (uint32_t)reg->loop_end <= last) ? (uint32_t)reg->loop_end + 1 : last + 1;
    if (*end <= *start + 1) { *start = 0; *end = last + 1; }
}

int sfz16_loop_of(const sfz16_instrument *inst, int sample, uint32_t frames, uint32_t *start, uint32_t *end) {
    int found = 0;
    for (int r = 0; r < inst->region_count && frames; r++) {
        const sfz16_region *reg = &inst->regions[r];
        if (reg->sample_index != sample || (reg->loop_mode != SFZ16_LOOP_CONTINUOUS && reg->loop_mode != SFZ16_LOOP_SUSTAIN)) continue;
        uint32_t last, a, b;
        bounds(reg, reg->end, frames - 1, &last, &a, &b);
        if (b > last + 1) continue;                         /* it ends before its loop does */
        if (found && (a != *start || b != *end)) return -1;
        *start = a; *end = b;
        if (found < 2) found = reg->loop_mode == SFZ16_LOOP_SUSTAIN ? 2 : 1;
    }
    return found;
}

/* loop_sustain leaves its loop with the key; loop_continuous goes round until its release is over. A voice of
 * trigger=release has no key to hold it: it plays its sound once. */
int sfz16_looping(const sfz16_voice_state *v) {
    if (v->loop_end > v->play_end + 1) return 0;
    return v->region->loop_mode == SFZ16_LOOP_SUSTAIN ? v->held
         : v->region->loop_mode == SFZ16_LOOP_CONTINUOUS && (v->held || v->releasing || v->release_after_attack);
}

/* THE LOOP WRITTEN IN A WAV (its smpl chunk, often after the data), as SFZ players take it: what the .sfz says wins. */
int sfz16_takes_file_loop(const sfz16_instrument *inst, int sample) {
    for (int r = 0; r < inst->region_count; r++) {
        const sfz16_region *reg = &inst->regions[r];
        if (reg->sample_index != sample || reg->trigger == SFZ16_TRIG_RELEASE || reg->trigger == SFZ16_TRIG_RELEASE_KEY) continue;
        if (reg->loop_mode == SFZ16_LOOP_UNSAID) return 1;
        if ((reg->loop_mode == SFZ16_LOOP_CONTINUOUS || reg->loop_mode == SFZ16_LOOP_SUSTAIN)
            && (reg->loop_start < 0 || reg->loop_end < 0)) return 1;
    }
    return 0;
}

void sfz16_file_loop(sfz16_instrument *inst, int sample, uint32_t start, uint32_t end) {
    if (end <= start || end > INT32_MAX) return;
    for (int r = 0; r < inst->region_count; r++) {
        sfz16_region *reg = &inst->regions[r];
        if (reg->sample_index != sample || reg->trigger == SFZ16_TRIG_RELEASE || reg->trigger == SFZ16_TRIG_RELEASE_KEY) continue;
        if (reg->loop_mode == SFZ16_LOOP_UNSAID) reg->loop_mode = SFZ16_LOOP_CONTINUOUS;
        if (reg->loop_start < 0) reg->loop_start = (int32_t)start;
        if (reg->loop_end < 0) reg->loop_end = (int32_t)end;
    }
}

int sfz16_wav_loop(sfz16_read read, void *host, uint32_t size, uint32_t *start, uint32_t *end) {
    uint8_t b[52];
    if (size < 12 || !read(host, 0, b, 12) || memcmp(b, "RIFF", 4) || memcmp(b + 8, "WAVE", 4)) return 0;
    for (uint32_t at = 12; size - at >= 8;) {
        if (!read(host, at, b, 8)) return 0;
        const uint32_t n = b[4] | b[5] << 8 | b[6] << 16 | (uint32_t)b[7] << 24, rest = size - at - 8;
        if (!memcmp(b, "smpl", 4)) {
            if (n < 52 || rest < 52 || !read(host, at + 8, b, 52)) return 0;
            if (!(b[28] | b[29] | b[30] | b[31])) return 0;
            *start = b[44] | b[45] << 8 | b[46] << 16 | (uint32_t)b[47] << 24;
            *end   = b[48] | b[49] << 8 | b[50] << 16 | (uint32_t)b[51] << 24;
            return *end > *start;
        }
        if (n >= rest) return 0;
        at += 8 + n + (n & 1);
        if (at > size) return 0;
    }
    return 0;
}

uint32_t sfz16_farthest(const sfz16_instrument *inst, int sample) {
    int64_t far = 0;
    for (int r = 0; r < inst->region_count; r++) {
        const sfz16_region *reg = &inst->regions[r];
        const int64_t at = (int64_t)(reg->offset > 0 ? reg->offset : 0) + (reg->offset_random > 0 ? reg->offset_random : 0);
        if (reg->sample_index == sample && at > far) far = at;
    }
    return far < UINT32_MAX ? (uint32_t)far : UINT32_MAX;
}

sfz16_want sfz16_want_of(const sfz16_instrument *inst, int sample, int level) {
    sfz16_want w = { 0, 16, (uint8_t)(level == SFZ16_MONO || sfz16_wants_mono(inst, sample)) };
    if (level != SFZ16_KIT) return w;
    int bits = 0, folded = 0, stereo = 0;
    uint32_t finest = 0;
    for (int r = 0; r < inst->region_count; r++) {
        const sfz16_region *reg = &inst->regions[r];
        if (reg->sample_index != sample) continue;
        if (reg->keep_rate > finest) finest = reg->keep_rate;
        if (reg->keep_bits > bits) bits = reg->keep_bits;
        stereo |= reg->keep_mono == 1;
        folded |= reg->keep_mono == 2;
    }
    w.rate = finest == 65535 ? 0 : finest;                  /* above any board: untouched */
    if (bits) w.bits = (uint8_t)bits;
    if (folded && !stereo) w.mono = 1;
    return w;
}

/* The fraction nearest to `want` / `rate`, the simplest within a thousandth: a small table to compute. */
static void nearest_ratio(uint32_t rate, uint32_t want, uint32_t *up, uint32_t *down) {
    const double aim = (double)want / rate;
    double best = 1.0;
    *up = *down = 1;
    for (uint32_t d = 2; d <= 160; d++) {
        const uint32_t u = (uint32_t)(aim * d + 0.5);
        if (!u || u >= d || d * 56 > u * SFZ16_RS_TAPS) continue;
        const double off = fabs((double)u / d - aim) / aim;
        if (off < best - 0.001) { best = off; *up = u; *down = d; }
    }
}

sfz16_keep sfz16_keep_as(sfz16_want want, int looped, uint8_t channels, uint32_t rate, uint32_t board) {
    sfz16_keep k = { SFZ16_PCM, channels, 0, 1, 1 };
    if (want.bits == 8) k.codec = SFZ16_ULAW;
    if (want.bits == 4) k.codec = SFZ16_IMA;
    if (want.mono || want.bits == 4) k.channels = 1;
    if (looped || !rate) return k;
    const uint32_t top = board && board < rate ? board : rate;
    if (want.rate && want.rate < top) {
        nearest_ratio(rate, want.rate, &k.up, &k.down);
        k.smooth = k.up != k.down;
    }
    if (!k.smooth && !sfz16_resample_ratio(rate, board, &k.up, &k.down)) k.up = k.down = 1;
    return k;
}

uint32_t sfz16_kept_bytes(sfz16_keep keep, uint32_t frames) {
    return sfz16_bytes((sfz16_codec)keep.codec, sfz16_resampled(frames, keep.up, keep.down), keep.channels);
}

/* ── resampling, as a sound is loaded ─────────────────────────────────────── */

int sfz16_resample_ratio(uint32_t from, uint32_t to, uint32_t *up, uint32_t *down) {
    if (!from || !to || to >= from) return 0;
    uint32_t a = from, b = to;
    while (b) { const uint32_t t = a % b; a = b; b = t; }
    *up = to / a; *down = from / a;
    return *up <= 320 && (uint64_t)*down * 56 <= (uint64_t)*up * SFZ16_RS_TAPS;
}

/* The low-pass, in taps of the source: as steep for the output whatever the ratio. */
static uint32_t resample_taps(uint32_t up, uint32_t down) { return (56 * down / up + 7) & ~7u; }

size_t sfz16_resample_table(uint32_t up, uint32_t down) {
    return (size_t)up * resample_taps(up, down) * sizeof(int16_t) + 15;     /* read on 16 bytes, wherever it begins */
}

uint32_t sfz16_resampled(uint32_t frames, uint32_t up, uint32_t down) {
    return (uint32_t)(((uint64_t)frames * up + down - 1) / down);
}

static float bessel0(float x) {
    float sum = 1.0f, term = 1.0f;
    for (int k = 1; k < 30; k++) { term *= x / (2.0f * k); sum += term * term; }
    return sum;
}

static int16_t *aligned16(const int16_t *p) { return (int16_t *)(((uintptr_t)p + 15) & ~(uintptr_t)15); }

void sfz16_resample_again(sfz16_resampler *r) {
    r->in = r->out = r->src = r->phase = r->at = 0;
    memset(r->past, 0, sizeof(r->past));
}

void sfz16_resample_begin(sfz16_resampler *r, int16_t *table, uint32_t up, uint32_t down, int smooth) {
    sfz16_resample_again(r);
    r->up = up; r->down = down; r->taps = resample_taps(up, down);
    const int half = (int)r->taps / 2;
    /* of the source's half rate: down 70 dB at the new one */
    const float cut = (smooth ? 0.84f : 0.92f) * (float)up / (float)down;
    const float whole = bessel0(7.0f);
    r->scale = 15;                                           /* its largest tap is `cut`: all the bits it has room for */
    while (cut * (float)(2u << r->scale) < 32000.0f) r->scale++;
    const float one = (float)(1u << r->scale);
    table = aligned16(table);
    for (uint32_t p = 0; p < up; p++) {                      /* the output frame is p / up after a source frame */
        int16_t *h = table + (size_t)p * r->taps;
        float sum = 0.0f, error = 0.0f;
        for (int pass = 0; pass < 2; pass++) for (int k = 0; k < (int)r->taps; k++) {
            const float x = (float)(k - half + 1) - (float)p / (float)up, w = x / (float)half;
            const float a = 3.14159265f * x;
            const float y = w * w >= 1.0f ? 0.0f
                 : (fabsf(x) < 1e-6f ? cut : sinf(a * cut) / a) * bessel0(7.0f * sqrtf(1.0f - w * w)) / whole;
            if (!pass) { sum += y; continue; }
            const float exact = y / sum * one + error;       /* what rounding took goes to the next: the level is exact */
            h[k] = (int16_t)lrintf(exact);
            error = exact - (float)h[k];
        }
    }
}

uint32_t sfz16_resample(sfz16_resampler *r, const int16_t *table, int16_t *out, const int16_t *in,
                        uint32_t frames, uint32_t stride, int last) {
    const uint32_t taps = r->taps, half = taps / 2, all = r->in + frames;
    const uint32_t end = last ? sfz16_resampled(all, r->up, r->down) : 0;
    const uint32_t step = r->down / r->up, rest = r->down % r->up;
    uint32_t wrote = 0;
    table = aligned16(table);
    for (uint32_t i = 0; i < frames || (last && r->out < end); i++) {
        r->past[r->at] = r->past[r->at + taps] = i < frames ? in[(size_t)i * stride] : 0;   /* twice: the last `taps` always in one piece */
        if (++r->at == taps) r->at = 0;
        r->in++;
        /* the output frames whose window ends with this one: source frame src + half */
        while (r->src + half < r->in && !(last && r->out >= end)) {
            const int32_t y = (dot8n(r->past + r->at, table + (size_t)r->phase * taps, taps / 8, r->scale - 7) + 64) >> 7;
            out[(size_t)wrote++ * stride] = (int16_t)(y > 32767 ? 32767 : y < -32768 ? -32768 : y);
            r->out++;
            r->src += step; r->phase += rest;
            if (r->phase >= r->up) { r->phase -= r->up; r->src++; }
        }
    }
    return wrote;
}

int sfz16_link(sfz16_instrument *inst, char *err, size_t err_len) {
    for (int r = 0; r < inst->region_count; r++) {
        const sfz16_region *reg = &inst->regions[r];
        if (reg->sample_index < 0) continue;         /* sampleless zone */
        const sfz16_sample *s = &inst->samples[reg->sample_index];
        if (!s->data || s->frames == 0) {
            snprintf(err, err_len, "sample manquant : %s", s->path);
            return -1;
        }
    }
    return 0;
}

/* ── engine ───────────────────────────────────────────────────────────────── */

void sfz16_count(const char *text, size_t len, int *regions, int *samples) {
    int r = 0, s = 0;
    for (size_t i = 0; i + 7 <= len; i++) {
        if (text[i] == '<' && i + 8 <= len && !memcmp(text + i, "<region>", 8)) r++;
        else if (text[i] == 's' && !memcmp(text + i, "sample=", 7)) s++;
    }
    *regions = r < 1 ? 1 : r > SFZ16_MAX_REGIONS ? SFZ16_MAX_REGIONS : r;
    *samples = s < 1 ? 1 : s > SFZ16_MAX_SAMPLES ? SFZ16_MAX_SAMPLES : s;
}

sfz16_instrument *sfz16_place(void *mem, int regions, int samples, float host_sample_rate) {
    sfz16_instrument *inst = (sfz16_instrument *)mem;
    inst->samples = (sfz16_sample *)(inst + 1);
    inst->regions = (sfz16_region *)(inst->samples + samples);
    inst->key_regions = (uint32_t *)(inst->regions + regions);
    inst->region_cap = regions;
    inst->sample_cap = samples;
    sfz16_init(inst, host_sample_rate);
    return inst;
}

void sfz16_init(sfz16_instrument *inst, float host_sample_rate) {
    const sfz16_instrument was = *inst;
    memset(inst, 0, sizeof(*inst));
    inst->regions = was.regions; inst->region_cap = was.region_cap;
    inst->samples = was.samples; inst->sample_cap = was.sample_cap;
    inst->key_regions = was.key_regions;
    memset(inst->key_regions, 0, 128 * SFZ16_KEY_WORDS(inst->region_cap) * sizeof(uint32_t));
    inst->host_sample_rate = host_sample_rate > 0 ? host_sample_rate : 48000.0f;
    inst->sw_lokey = inst->sw_hikey = inst->sw_current = -1;
}

/* 8 points for the sounds whose rate was lowered: a Kaiser low-pass at half that rate, 128 phases (and the next frame's
 * first). Q14; computed once, in internal RAM on the card (2 KB). */
#define SMOOTH_FRAMES 32
#define SMOOTH_READ   64           /* the frames of the sample a stretch may cross */
static int16_t smooth_taps[129][8] ALIGNED16;
static void tables_begin(void) {
    if (smooth_taps[0][3]) return;
    for (int u = 0; u < 256; u++) ulaw_table[u] = (int16_t)ulaw_expand((uint8_t)u);
    for (int p = 128; p >= 0; p--) {
        float h[8], sum = 0.0f;
        for (int k = 0; k < 8; k++) {
            const float x = (float)(k - 3) - (float)p / 128.0f, w = x / 4.0f, a = 3.14159265f * x;
            h[k] = w * w >= 1.0f ? 0.0f : (fabsf(x) < 1e-6f ? 1.0f : sinf(a) / a) * bessel0(4.0f * sqrtf(1.0f - w * w));
            sum += h[k];
        }
        for (int k = 0; k < 8; k++) smooth_taps[p][k] = (int16_t)lrintf(h[k] / sum * 16384.0f);
    }
}

void sfz16_engine_init(sfz16_engine *eng, float host_sample_rate) {
    memset(eng, 0, sizeof(*eng));
    eng->host_sample_rate = host_sample_rate > 0 ? host_sample_rate : 48000.0f;
}

void sfz16_set_instrument(sfz16_engine *eng, sfz16_instrument *inst) {
    tables_begin();
    /* sounding voices fast-release against the OLD instrument: the caller
     * keeps it alive until they drained (a few ms) */
    for (int i = 0; i < SFZ16_MAX_VOICES; i++) {
        sfz16_voice_state *v = &eng->voices[i];
        if (!v->active) continue;
        v->held = 0;
        v->releasing = 1;
        v->env_stage = 5;
        const float rel = 0.003f;
        v->env_inc = -v->env / (rel * eng->host_sample_rate);
    }
    if (eng->inst != inst) memset(eng->keys, 0, sizeof(eng->keys));
    eng->inst = inst;
}

void sfz16_cc(sfz16_engine *eng, uint8_t cc, uint8_t value) {
    eng->cc[cc & 127] = value;
}

int sfz16_active_voices(const sfz16_engine *eng) {
    int n = 0;
    for (int i = 0; i < SFZ16_MAX_VOICES; i++)
        if (eng->voices[i].active) n++;
    return n;
}

int sfz16_needs_render(const sfz16_engine *eng) {
    return eng->inst != NULL || sfz16_active_voices(eng) > 0;
}

/* ── region matching — sparse CC entries instead of the 128-slot walk ────── */

static int region_matches(const sfz16_engine *eng, const sfz16_region *r,
                          uint8_t note, uint8_t vel) {
    if (note < r->lokey || note > r->hikey) return 0;
    if (vel  < r->lovel || vel  > r->hivel) return 0;
    for (int i = 0; i < r->cc_count; i++) {
        const uint8_t v = eng->cc[r->cc[i]];
        if (v < r->cc_lo[i] || v > r->cc_hi[i]) return 0;
    }
    return 1;
}

static sfz16_voice_state *alloc_voice(sfz16_engine *eng) {
    for (int i = 0; i < SFZ16_MAX_VOICES; i++)
        if (!eng->voices[i].active) return &eng->voices[i];
    for (int i = 0; i < SFZ16_MAX_VOICES; i++)
        if (eng->voices[i].releasing) return &eng->voices[i];
    return &eng->voices[0];
}

/* The polyphony (MESURES §220): at most max_voices sound — releasing ones count, they cost the
 * same; beyond it the oldest not already stolen fades out in 5 ms, as a retriggered note. */
static void limit_voices(sfz16_engine *eng) {
    const int max = (eng->max_voices > 0 && eng->max_voices < SFZ16_MAX_VOICES)
                    ? eng->max_voices : SFZ16_MAX_VOICES;
    for (;;) {
        int n = 0;
        sfz16_voice_state *oldest = NULL;
        for (int i = 0; i < SFZ16_MAX_VOICES; i++) {
            sfz16_voice_state *v = &eng->voices[i];
            if (!v->active || v->stolen) continue;
            n++;
            if (!oldest || v->age < oldest->age) oldest = v;
        }
        if (n < max || !oldest) return;
        oldest->stolen = 1;
        oldest->held = 0;
        oldest->releasing = 1;
        oldest->env_stage = 5;
        const float rel = 0.005f;
        oldest->env_inc = -oldest->env / (rel * eng->host_sample_rate);
    }
}

/* `roll`: ONE draw per note-on, in [0, 1), shared by every region the note reaches — the SFZ rule. Drawn per
 * region, N alternates split over lorand/hirand played none, or two or three at once (MESURES §436). */
static int region_seq_ok(sfz16_instrument *inst, const sfz16_region *r, uint8_t note, float roll) {
    if (r->seq_length > 1) {
        int pos = (inst->seq_counter[note] % r->seq_length) + 1;
        if (pos != r->seq_position) return 0;
    }
    if (r->rand_hi > r->rand_lo) {
        if (roll < r->rand_lo || roll >= r->rand_hi) return 0;
    }
    return 1;
}

enum { S16_ENV_DELAY = 0, S16_ENV_ATTACK, S16_ENV_HOLD, S16_ENV_DECAY,
       S16_ENV_SUSTAIN, S16_ENV_RELEASE };

/* ── crossfades (MESURES §433) ───────────────────────────────────────────── */

/* Gain of a fade-in over [lo, hi]: 0 at or below lo, 1 at or above hi. The
 * order of the tests makes the default (lo = hi = 0) a full 1 everywhere. */
static float xf_in(uint8_t v, uint8_t lo, uint8_t hi, uint8_t curve) {
    if (v >= hi) return 1.0f;
    if (v <= lo) return 0.0f;
    const float x = (float)(v - lo) / (float)(hi - lo);
    return curve == SFZ16_XF_GAIN ? x : sqrtf(x);
}

/* Gain of a fade-out over [lo, hi]: 1 at or below lo, 0 at or above hi; the
 * default (lo = hi = 127) is a full 1 everywhere. */
static float xf_out(uint8_t v, uint8_t lo, uint8_t hi, uint8_t curve) {
    if (v <= lo) return 1.0f;
    if (v >= hi) return 0.0f;
    const float x = (float)(hi - v) / (float)(hi - lo);
    return curve == SFZ16_XF_GAIN ? x : sqrtf(x);
}

static float xf_vel_key(const sfz16_region *r, uint8_t note, uint8_t vel) {
    return xf_in (vel,  r->xfin_lovel,  r->xfin_hivel,  r->xf_velcurve)
         * xf_out(vel,  r->xfout_lovel, r->xfout_hivel, r->xf_velcurve)
         * xf_in (note, r->xfin_lokey,  r->xfin_hikey,  r->xf_keycurve)
         * xf_out(note, r->xfout_lokey, r->xfout_hikey, r->xf_keycurve);
}

static float xf_cc_gain(const sfz16_engine *eng, const sfz16_region *r,
                        uint8_t channel_pressure, uint8_t poly_pressure) {
    float g = 1.0f;
    for (int i = 0; i < r->xf_cc_count; i++) {
        const uint8_t cc = r->xf_cc[i];
        const uint8_t v = cc == 129 ? channel_pressure : cc == 130 ? poly_pressure : eng->cc[cc];
        g *= xf_in (v, r->xfin_locc[i],  r->xfin_hicc[i],  r->xf_cccurve)
           * xf_out(v, r->xfout_locc[i], r->xfout_hicc[i], r->xf_cccurve);
    }
    return g;
}

/* 0..1, the same rand() the round-robin draws from */
static float s16_roll(void) { return (float)rand() / (float)RAND_MAX; }

/* A voice leaves in `seconds` from wherever its envelope is. */
static void voice_release_in(sfz16_voice_state *v, float seconds, float sr) {
    if (seconds < 0.0001f) seconds = 0.0001f;
    v->held = 0;
    v->releasing = 1;
    v->env_stage = S16_ENV_RELEASE;
    v->env_inc = -v->env / (seconds * sr);
}

void sfz16_fade(sfz16_voice_state *v, float host_sample_rate) { voice_release_in(v, 0.005f, host_sample_rate); }

static sfz16_key *find_key(sfz16_engine *eng, uint8_t channel, uint8_t note, int insert) {
    sfz16_key *free_key = NULL;
    for (int i = 0; i < 128; i++) {
        sfz16_key *key = &eng->keys[i];
        if (key->velocity && key->channel == channel && key->note == note) return key;
        if (!key->velocity && !free_key) free_key = key;
    }
    return insert ? free_key : NULL;
}

/* Is another key on this channel down, excluding switch keys? */
static int other_key_down(const sfz16_engine *eng, const sfz16_instrument *inst,
                          uint8_t channel, uint8_t note) {
    for (int i = 0; i < 128; i++) {
        const sfz16_key *key = &eng->keys[i];
        if (!key->velocity || key->channel != channel || key->note == note) continue;
        if (inst->sw_lokey >= 0 && key->note >= inst->sw_lokey && key->note <= inst->sw_hikey) continue;
        return 1;
    }
    return 0;
}

static void filter_coefficients(sfz16_voice_state *v, float sr) {
    const sfz16_region *r = v->region;
    const float cents = (float)r->fil_keytrack * ((float)v->note - r->fil_keycenter)
                      + (float)r->fil_veltrack * v->velocity / 127.0f
                      + (float)r->cutoff_cc74 * v->cutoff_slide / 127.0f;
    const float fc = fminf(0.49f * sr, fmaxf(5.0f, r->cutoff * powf(2.0f, cents / 1200.0f)));
    const float g = tanf(3.14159265f * fc / sr);
    if (r->fil_type == SFZ16_FIL_LPF_1P || r->fil_type == SFZ16_FIL_HPF_1P) {
        v->fa1 = g / (1.0f + g);
    } else {
        v->fa1 = 1.0f / (1.0f + g * (g + v->fk));
        v->fa2 = g * v->fa1;
        v->fa3 = g * v->fa2;
    }
}

/* Starts the voices of every region `note` reaches in this phase: at the note-on (release = 0: trigger
 * attack, first or legato) or at the note-off (release = 1: trigger release / release_key, the note-on's
 * velocity, `held_s` seconds held for rt_decay). Returns whether one started. */
static int fire_regions(sfz16_engine *eng, sfz16_instrument *inst, uint8_t note, uint8_t velocity,
                        int release, int others_down, float held_s, float roll,
                        uint8_t channel, uint8_t poly_pressure) {
    int any_fired = 0;
    const int words = (int)SFZ16_KEY_WORDS(inst->region_cap);
    const uint32_t *reach = inst->key_regions + (size_t)note * words;
    for (int word = 0; word < words; word++)
    for (uint32_t bits = reach[word]; bits; bits &= bits - 1) {
        const sfz16_region *reg = &inst->regions[word * 32 + __builtin_ctz(bits)];
        const uint8_t tr = reg->trigger;
        if (release) {
            if (tr != SFZ16_TRIG_RELEASE && tr != SFZ16_TRIG_RELEASE_KEY) continue;
        } else {
            if (tr == SFZ16_TRIG_RELEASE || tr == SFZ16_TRIG_RELEASE_KEY) continue;
            if (tr == SFZ16_TRIG_FIRST  &&  others_down) continue;
            if (tr == SFZ16_TRIG_LEGATO && !others_down) continue;
        }
        if (!region_matches(eng, reg, note, velocity)) continue;
        if (reg->sample_index < 0) continue;
        if (reg->sw_last >= 0 && reg->sw_last != inst->sw_current) continue;
        if (!region_seq_ok(inst, reg, note, roll)) continue;
        const sfz16_sample *smp = &inst->samples[reg->sample_index];
        if (!smp->data || smp->frames == 0) continue;

        /* A layer silent at this note does not take a voice (DELIBERATE, unlike
         * players that start it muted): N zones crossfaded along one CC would
         * cost N voices a hit, and the card has 32 for every kit of the cue.
         * A sustained layer therefore does not fade in by moving the CC after
         * the note — a hit, the case this is for, is the same either way. */
        const float xf_static = xf_vel_key(reg, note, velocity);
        const uint8_t channel_pressure = eng->channel_pressure[channel];
        const float xf_dyn = xf_cc_gain(eng, reg, channel_pressure, poly_pressure);
        if (xf_static <= 0.0f) continue;
        if (xf_dyn <= 0.0f) {
            int pressure_fade = 0;
            for (int i = 0; i < reg->xf_cc_count; i++) pressure_fade |= reg->xf_cc[i] >= 129;
            if (!pressure_fade) continue;
        }

        /* exclusion groups: the choked voice leaves as ITS region says */
        if (reg->group != 0) {
            for (int i = 0; i < SFZ16_MAX_VOICES; i++) {
                sfz16_voice_state *ov = &eng->voices[i];
                if (ov->active && ov->region && ov->region->off_by == reg->group) {
                    const sfz16_region *orr = ov->region;
                    const float rel = orr->off_mode == SFZ16_OFF_NORMAL ? orr->ampeg_release
                                    : orr->off_mode == SFZ16_OFF_TIME   ? orr->off_time
                                    : 0.003f;
                    voice_release_in(ov, rel, eng->host_sample_rate);
                }
            }
        }

        /* note_polyphony: past it, the oldest voice of this note in this
         * group leaves in 5 ms (a roll on one pad no longer piles up) */
        if (reg->note_polyphony > 0) {
            for (;;) {
                int n = 0;
                sfz16_voice_state *oldest = NULL;
                for (int i = 0; i < SFZ16_MAX_VOICES; i++) {
                    sfz16_voice_state *ov = &eng->voices[i];
                    if (!ov->active || ov->releasing || ov->note != note || ov->channel != channel || !ov->region
                        || ov->region->group != reg->group) continue;
                    n++;
                    if (!oldest || ov->age < oldest->age) oldest = ov;
                }
                if (n < reg->note_polyphony || !oldest) break;
                voice_release_in(oldest, 0.005f, eng->host_sample_rate);
            }
        }

        limit_voices(eng);
        sfz16_voice_state *v = alloc_voice(eng);
        v->active = 1;
        v->note = note;
        v->channel = channel;
        v->poly_pressure = poly_pressure;
        v->channel_pressure = channel_pressure;
        v->slide = eng->slide[channel];
        v->cutoff_slide = v->slide;
        v->gain_slide = v->slide;
        v->slide_gain = reg->gain_cc74 ? powf(10.0f, reg->gain_cc74 * v->slide / (20.0f * 127.0f)) : 1.0f;
        v->velocity = velocity;
        v->releasing = 0;
        v->held = release ? 0 : 1;   /* a release-triggered voice plays out its sample: no note-off for it */
        v->stolen = 0;
        v->age = ++eng->clock;
        v->region = reg;
        v->sample = smp;

        uint32_t last = smp->frames > 0 ? smp->frames - 1 : 0;
        /* a resampled sound: the .sfz counts in frames of the file (a looped one is never resampled) */
        const float scale = smp->scale > 0.0f ? smp->scale : 1.0f;
        const int64_t stop = reg->end >= 0 ? (scale == 1.0f ? reg->end : (int64_t)((double)reg->end * scale + 0.5)) : -1;
        bounds(reg, stop, last, &v->play_end, &v->loop_start, &v->loop_end);
        v->laps = 0;
        int64_t start = reg->offset > 0 ? reg->offset : 0;
        if (reg->offset_random > 0)
            start += (int64_t)(s16_roll() * (float)reg->offset_random);
        if (scale != 1.0f) start = (int64_t)((double)start * scale + 0.5);
        v->ipos = (start > 0 && (uint64_t)start <= last) ? (uint32_t)start : 0;
        v->fpos = 0;
        v->ima_next = UINT32_MAX;                    /* nothing decoded: the first frame finds its block */
        v->ahead = v->ipos;
        memset(v->past, 0, sizeof(v->past));

        /* pitch ratio — the same double math as the reference core (note_on
         * is rare: 50 us measured over 256 regions), decomposed once into
         * the 32-bit integer/fractional advance pair */
        double kt = (double)reg->pitch_keytrack / 100.0;
        double semis = ((double)note - (double)reg->pitch_keycenter) * kt
                     + (double)reg->transpose
                     + (double)reg->tune / 100.0
                     + (reg->pitch_random > 0.0f
                        ? (double)((s16_roll() * 2.0f - 1.0f) * reg->pitch_random) / 100.0
                        : 0.0);
        double pitch_ratio = pow(2.0, semis / 12.0);
        double sr_ratio = (double)smp->sample_rate / (double)eng->host_sample_rate;
        double inc = pitch_ratio * sr_ratio;
        if (inc < 0.0) inc = 0.0;
        if (inc > 1.0e9) inc = 1.0e9;                /* absurd pitch: clamp */
        v->inc_int = (uint32_t)inc;
        v->inc_frac = (uint32_t)((inc - (double)v->inc_int) * 4294967296.0 + 0.5);

        /* amplitude: velocity tracking × volume(dB) — same formulas */
        float veltrack = reg->amp_veltrack;
        float vel_gain = 1.0f - (veltrack / 100.0f) * (1.0f - (float)velocity / 127.0f);
        float vol_db   = reg->volume_db
                       + (reg->amp_random > 0.0f ? s16_roll() * reg->amp_random : 0.0f)
                       - (release ? reg->rt_decay * held_s : 0.0f);
        float vol_lin  = powf(10.0f, vol_db / 20.0f);
        v->amp = vel_gain * vol_lin * xf_static;
        v->note_tag = eng->strike_tag;
        v->note_gain = v->note_goal = eng->strike_tag ? eng->strike_gain : 1.0f;
        v->xfcc = xf_dyn * v->slide_gain * v->note_gain;

        float p = reg->pan; if (p < -100.0f) p = -100.0f; if (p > 100.0f) p = 100.0f;
        float theta = (p + 100.0f) / 200.0f * 1.57079633f;
        v->gain_l = cosf(theta);
        v->gain_r = sinf(theta);

        /* the region's delay (§437): before it, nothing plays and nothing advances — the layer is SHIFTED */
        {
            const float d = reg->delay + (reg->delay_random > 0.0f ? s16_roll() * reg->delay_random : 0.0f);
            v->wait = d > 0.0f ? (uint32_t)(d * eng->host_sample_rate + 0.5f) : 0;
            v->release_after_attack = 0;
        }

        v->fil = 0;
        if (reg->cutoff > 0.0f && reg->fil_type != SFZ16_FIL_UNSUPPORTED) {
            v->fil = (uint8_t)(reg->fil_type + 1);
            if (reg->fil_type != SFZ16_FIL_LPF_1P && reg->fil_type != SFZ16_FIL_HPF_1P)
                v->fk = 1.0f / (0.70710678f * powf(10.0f, reg->resonance / 20.0f));
            filter_coefficients(v, eng->host_sample_rate);
            v->fs[0] = v->fs[1] = v->fs[2] = v->fs[3] = 0.0f;
        }

        /* DAHDSR init */
        v->sustain_level = reg->ampeg_sustain;
        v->env = 0.0f;
        const float sr = eng->host_sample_rate;
        if (reg->ampeg_delay > 0.0f) {
            v->env_stage = S16_ENV_DELAY;
            v->stage_samples = (uint32_t)(reg->ampeg_delay * sr);
            v->env_inc = 0.0f;
        } else {
            v->env_stage = S16_ENV_ATTACK;
            float atk = reg->ampeg_attack < 0.0001f ? 0.0001f : reg->ampeg_attack;
            v->env_inc = 1.0f / (atk * sr);
        }
        any_fired = 1;
    }
    return any_fired;
}

void sfz16_note_on_ch(sfz16_engine *eng, uint8_t channel, uint8_t note, uint8_t velocity) {
    sfz16_instrument *inst = eng->inst;
    channel &= 15;
    note &= 127;
    if (!velocity) { sfz16_note_off_ch(eng, channel, note); return; }
    if (!inst) { eng->strike_tag = 0; return; }

    /* a key of the switch range chooses the regions' state (sw_last); it
     * still plays whatever region covers it, as SFZ players do */
    if (inst->sw_lokey >= 0 && note >= inst->sw_lokey && note <= inst->sw_hikey)
        inst->sw_current = (int8_t)note;

    /* retrigger: quick-release existing held voices on the same note, unless
       the new hit is weaker - then both sound (SFZ's note_selfmask=on). A
       drum pad behind stripnote() never sends a note-off, so every voice
       stays held: a pad's weak double trigger, 10 ms after the hit, cut the
       hit in 5 ms and left only itself ("the sounds get sucked away") */
    for (int i = 0; i < SFZ16_MAX_VOICES; i++) {
        sfz16_voice_state *v = &eng->voices[i];
        if (v->active && v->note == note && v->channel == channel && v->held && velocity >= v->velocity) {
            v->held = 0;
            v->releasing = 1;
            v->env_stage = S16_ENV_RELEASE;
            const float rel = 0.005f;
            v->env_inc = -v->env / (rel * eng->host_sample_rate);
        }
    }

    const int others = other_key_down(eng, inst, channel, note);
    /* Keep the same draw for the note's release and stay below hirand=1 even after rounding. */
    const float roll = fminf((float)((double)rand() / ((double)RAND_MAX + 1.0)), 0x1.fffffep-1f);
    const int any_fired = fire_regions(eng, inst, note, velocity, 0, others, 0.0f, roll, channel, 0);
    if (any_fired || inst->seq_counter[note]) inst->seq_counter[note]++;

    sfz16_key *key = find_key(eng, channel, note, 1);
    if (key) *key = (sfz16_key){roll, (uint16_t)(eng->frames >> 8), channel, note, velocity, 0, eng->strike_tag, eng->strike_gain};
    eng->strike_tag = 0;
}

void sfz16_note_off_ch(sfz16_engine *eng, uint8_t channel, uint8_t note) {
    channel &= 15;
    note &= 127;
    for (int i = 0; i < SFZ16_MAX_VOICES; i++) {
        sfz16_voice_state *v = &eng->voices[i];
        if (!v->active || v->note != note || v->channel != channel || !v->held) continue;
        v->held = 0;
        if (v->region->loop_mode == SFZ16_LOOP_ONESHOT) continue;
        if (v->wait > 0) {                /* still in its delay: it sounds, then leaves at the top of its attack */
            v->release_after_attack = 1;
            continue;
        }
        v->releasing = 1;
        v->env_stage = S16_ENV_RELEASE;
        float rel = v->region->ampeg_release < 0.0001f ? 0.0001f
                                                        : v->region->ampeg_release;
        v->env_inc = -v->env / (rel * eng->host_sample_rate);
    }

    /* the release matter (trigger=release): at the note-on's velocity, quieter the longer it was held */
    sfz16_key *key = find_key(eng, channel, note, 0);
    if (!key) return;
    const uint8_t velocity = key->velocity;
    key->velocity = 0;
    sfz16_instrument *inst = eng->inst;
    if (!inst) return;
    const uint16_t held_units = (uint16_t)((uint16_t)(eng->frames >> 8) - key->onset);
    const float held_s = (float)held_units * 256.0f / eng->host_sample_rate;
    eng->strike_tag = key->tag;                    /* its release sounds are its note's: as loud, and following it */
    eng->strike_gain = key->gain;
    fire_regions(eng, inst, note, velocity, 1, 0, held_s, key->roll, channel, key->pressure);
    eng->strike_tag = 0;
}

void sfz16_strike(sfz16_engine *eng, uint32_t tag, float gain) {
    eng->strike_tag = tag;
    eng->strike_gain = gain;
}

void sfz16_place_note(sfz16_engine *eng, uint32_t tag, float gain) {
    if (!tag) return;
    for (int i = 0; i < SFZ16_MAX_VOICES; i++)
        if (eng->voices[i].active && eng->voices[i].note_tag == tag) eng->voices[i].note_goal = gain;
    for (int i = 0; i < 128; i++)
        if (eng->keys[i].velocity && eng->keys[i].tag == tag) eng->keys[i].gain = gain;
}

void sfz16_note_on(sfz16_engine *eng, uint8_t note, uint8_t velocity) {
    sfz16_note_on_ch(eng, 0, note, velocity);
}

void sfz16_note_off(sfz16_engine *eng, uint8_t note) {
    sfz16_note_off_ch(eng, 0, note);
}

void sfz16_midi(sfz16_engine *eng, uint8_t status, uint8_t a, uint8_t b) {
    const uint8_t channel = status & 15, type = status & 0xF0;
    a &= 127;
    b &= 127;
    if (type == 0x90) { sfz16_note_on_ch(eng, channel, a, b); return; }
    if (type == 0x80) { sfz16_note_off_ch(eng, channel, a); return; }
    if (type == 0xB0) {
        sfz16_cc(eng, a, b);
        if (a == 123 || a == 120) { sfz16_all_notes_off(eng); return; }
        if (a != 74) return;
        eng->slide[channel] = b;
    } else if (type == 0xD0) {
        eng->channel_pressure[channel] = a;
    } else if (type == 0xA0) {
        sfz16_key *key = find_key(eng, channel, a, 0);
        if (key) key->pressure = b;
    } else return;
    for (int i = 0; i < SFZ16_MAX_VOICES; i++) {
        sfz16_voice_state *v = &eng->voices[i];
        if (!v->active || !v->held || v->channel != channel) continue;
        if (type == 0xB0) v->slide = b;
        else if (type == 0xD0) v->channel_pressure = a;
        else if (v->note == a) v->poly_pressure = b;
    }
}

void sfz16_all_notes_off(sfz16_engine *eng) {
    memset(eng->keys, 0, sizeof(eng->keys));   /* no release matter for a panic */
    for (int i = 0; i < SFZ16_MAX_VOICES; i++) {
        sfz16_voice_state *v = &eng->voices[i];
        if (!v->active) continue;
        v->held = 0;
        v->releasing = 1;
        v->env_stage = S16_ENV_RELEASE;
        const float rel = 0.005f;
        v->env_inc = -v->env / (rel * eng->host_sample_rate);
    }
}

/* ── envelope — the reference env_step, unchanged (parity) ───────────────── */

static inline void env_step16(sfz16_voice_state *v, float sr) {
    switch (v->env_stage) {
        case S16_ENV_DELAY:
            if (v->stage_samples > 0) { v->stage_samples--; }
            if (v->stage_samples == 0) {
                v->env_stage = S16_ENV_ATTACK;
                const sfz16_region *reg = v->region;
                float atk = reg->ampeg_attack < 0.0001f ? 0.0001f : reg->ampeg_attack;
                v->env_inc = 1.0f / (atk * sr);
            }
            break;
        case S16_ENV_ATTACK:
            v->env += v->env_inc;
            if (v->env >= 1.0f) {
                v->env = 1.0f;
                const sfz16_region *reg = v->region;
                if (v->release_after_attack) {        /* released during its delay (§437) */
                    float rel = reg->ampeg_release < 0.0001f ? 0.0001f : reg->ampeg_release;
                    v->releasing = 1;
                    v->env_stage = S16_ENV_RELEASE;
                    v->env_inc = -1.0f / (rel * sr);
                } else if (reg->ampeg_hold > 0.0f) {
                    v->env_stage = S16_ENV_HOLD;
                    v->stage_samples = (uint32_t)(reg->ampeg_hold * sr);
                } else {
                    goto enter_decay;
                }
            }
            break;
        case S16_ENV_HOLD:
            if (v->stage_samples > 0) v->stage_samples--;
            if (v->stage_samples == 0) {
              enter_decay: {
                const sfz16_region *reg = v->region;
                if (reg->ampeg_decay > 0.0f && v->sustain_level < 1.0f) {
                    v->env_stage = S16_ENV_DECAY;
                    v->env_inc = -(1.0f - v->sustain_level) / (reg->ampeg_decay * sr);
                } else {
                    v->env_stage = S16_ENV_SUSTAIN;
                    v->env = v->sustain_level;
                }
              }
            }
            break;
        case S16_ENV_DECAY:
            v->env += v->env_inc;
            if (v->env <= v->sustain_level) {
                v->env = v->sustain_level;
                v->env_stage = S16_ENV_SUSTAIN;
            }
            break;
        case S16_ENV_SUSTAIN:
            break;
        case S16_ENV_RELEASE:
            v->env += v->env_inc;
            if (v->env <= 0.0f) { v->env = 0.0f; v->active = 0; }
            break;
    }
}

/* ── render — the measured loop: int16 reads, split fixed-point playhead ─── */

enum { SRC_MONO = 0, SRC_STEREO, SRC_ULAW, SRC_IMA,   /* what the loop reads: the sample, */
       SRC_READY, SRC_COUNT };                        /* or two sides made ready: read_smooth, read_ulaw_stereo — a
                                                         loop per filter costs 1.7 KB of flash, so they share theirs */


/* One frame of an IMA sample, from the state its block begins with. */
static int32_t ima_at(const uint8_t *bytes, uint32_t frame) {
    const uint8_t *block = bytes + frame / SFZ16_IMA_FRAMES * SFZ16_IMA_BYTES;
    int32_t pred = (int16_t)(block[0] | block[1] << 8), step = block[2];
    for (uint32_t k = 0; k <= frame % SFZ16_IMA_FRAMES; k++) {
        const uint32_t two = block[4 + (k >> 1)];
        pred = ima_advance(pred, &step, (k & 1) ? two >> 4 : two & 15);
    }
    return pred;
}

/* Past the end of a loop: back at its start, however far the step went. */
static inline uint32_t wrapped(uint32_t ipos, uint32_t start, uint32_t end) {
    ipos -= end - start;
    return ipos < end ? ipos : start + (ipos - start) % (end - start);
}

/* One voice over one block. FIL (sfz16_fil_type + 1, 0 = none) and SRC are constants at every call
 * (sfz16_render's switch): the compiler writes one loop per case, with no choice left per sample — the
 * choice made per sample cost the filter most of its price (MESURES §437). */
static inline __attribute__((always_inline))
uint32_t render_voice(sfz16_voice_state *v, float *out_l, float *out_r, uint32_t n0, uint32_t frames,
                      float sr, const void *data, uint32_t stop, const int FIL, const int SRC) {
    const int STEREO = SRC == SRC_STEREO || SRC == SRC_READY;
    const sfz16_sample *s = v->sample;
    const int looping = sfz16_looping(v);          /* it does not change within a block */
    const int16_t *d = (const int16_t *)data;
    const uint8_t *bytes = (const uint8_t *)data;
    uint32_t next = v->ima_next;
    int32_t ima_a = v->ima_a, ima_b = v->ima_b, ima_step = v->ima_step;
    const uint32_t frames_s = s->frames;
    uint32_t ipos = v->ipos, fpos = v->fpos;
    const uint32_t inc_int = v->inc_int, inc_frac = v->inc_frac;
    const uint32_t ls = v->loop_start, le = v->loop_end;
    /* the frame this stretch stops at: the sound's end, or the last one of its window — one test for both */
    const uint32_t pe = !looping && v->play_end < stop ? v->play_end : stop;
    /* the neighbour of the last frame: itself at the sound's end, the loop's first in a loop — which a window holds in place */
    const int inside = looping && data == (const void *)s->data;
    const uint32_t edge = inside ? le : looping ? UINT32_MAX : frames_s;
    float xfcc = v->xfcc;
    const float xfcc_inc = v->xfcc_inc;
    const float fa1 = v->fa1, fa2 = v->fa2, fa3 = v->fa3, fk = v->fk;
    float f0 = v->fs[0], f1 = v->fs[1], f2 = v->fs[2], f3 = v->fs[3];
    const int ONE_POLE = FIL == SFZ16_FIL_LPF_1P + 1 || FIL == SFZ16_FIL_HPF_1P + 1;

    uint32_t n = n0;
    for (; n < frames; n++) {
        env_step16(v, sr);
        if (!v->active) break;

        /* THE sample-data seam: `data` is where frame 0 would be, whatever part of the sound is there */
        uint32_t i1 = ipos + 1;
        if (i1 >= edge) i1 = inside ? ls : ipos;
        const int32_t w = (int32_t)(fpos >> 17);       /* 15-bit weight */
        float l, r;
        if (SRC == SRC_READY) {
            l = ((const float *)data)[n - n0];
            r = ((const float *)data)[n - n0 + SMOOTH_FRAMES];
        } else if (!STEREO) {
            int32_t a, b;
            if (SRC == SRC_ULAW) {
                a = ulaw_decode(bytes[ipos]); b = ulaw_decode(bytes[i1]);
            } else if (SRC == SRC_IMA) {
                /* Frames ipos and i1, decoded in passing: the voice keeps the last two. Behind (a loop) or
                 * more than the rest of a block ahead (an offset, a fast transposition): from the state its
                 * block begins with — never more than a block to decode. */
                const uint32_t block = ipos / SFZ16_IMA_FRAMES, upto = i1 > ipos ? i1 : ipos;
                if (next > upto + 1 || block * SFZ16_IMA_FRAMES > next) {
                    const uint8_t *head = bytes + block * SFZ16_IMA_BYTES;
                    ima_b = (int16_t)(head[0] | head[1] << 8); ima_step = head[2];
                    next = block * SFZ16_IMA_FRAMES;
                }
                for (; next <= upto; next++) {
                    const uint32_t k = next % SFZ16_IMA_FRAMES;
                    const uint32_t two = bytes[next / SFZ16_IMA_FRAMES * SFZ16_IMA_BYTES + 4 + (k >> 1)];
                    ima_a = ima_b;
                    ima_b = ima_advance(ima_b, &ima_step, (k & 1) ? two >> 4 : two & 15);
                }
                b = ima_b; a = i1 > ipos ? ima_a : b;
                if (i1 < ipos) b = ima_at(bytes, i1);
            } else { a = d[ipos]; b = d[i1]; }
            l = (float)(a + ((w * (b - a)) >> 15)) * (1.0f / 32768.0f);
            r = l;
        } else {
            const int32_t al = d[ipos * 2], ar = d[ipos * 2 + 1];
            const int32_t bl = d[i1 * 2],    br = d[i1 * 2 + 1];
            l = (float)(al + ((w * (bl - al)) >> 15)) * (1.0f / 32768.0f);
            r = (float)(ar + ((w * (br - ar)) >> 15)) * (1.0f / 32768.0f);
        }

        /* the region's filter (§437): f0/f1 hold the left (or mono) channel, f2/f3 the right */
        if (FIL && ONE_POLE) {
            const float vl = (l - f0) * fa1, yl = vl + f0; f0 = yl + vl;
            l = FIL == SFZ16_FIL_LPF_1P + 1 ? yl : l - yl;
            if (STEREO) {
                const float vr = (r - f2) * fa1, yr = vr + f2; f2 = yr + vr;
                r = FIL == SFZ16_FIL_LPF_1P + 1 ? yr : r - yr;
            } else r = l;
        } else if (FIL) {
            /* state-variable, trapezoidal: v1 band, v2 low */
            float v3 = l - f1;
            float v1 = fa1 * f0 + fa2 * v3, v2 = f1 + fa2 * f0 + fa3 * v3;
            f0 = 2.0f * v1 - f0; f1 = 2.0f * v2 - f1;
            l = FIL == SFZ16_FIL_LPF_2P + 1 ? v2
              : FIL == SFZ16_FIL_HPF_2P + 1 ? l - fk * v1 - v2
              : FIL == SFZ16_FIL_BPF_2P + 1 ? fk * v1           /* unity at the centre */
              :                               l - fk * v1;      /* band-reject */
            if (STEREO) {
                v3 = r - f3;
                v1 = fa1 * f2 + fa2 * v3; v2 = f3 + fa2 * f2 + fa3 * v3;
                f2 = 2.0f * v1 - f2; f3 = 2.0f * v2 - f3;
                r = FIL == SFZ16_FIL_LPF_2P + 1 ? v2
                  : FIL == SFZ16_FIL_HPF_2P + 1 ? r - fk * v1 - v2
                  : FIL == SFZ16_FIL_BPF_2P + 1 ? fk * v1
                  :                               r - fk * v1;
            } else r = l;
        }

        const float g = v->env * v->amp * xfcc;
        xfcc += xfcc_inc;
        out_l[n] += l * g * v->gain_l;
        out_r[n] += r * g * v->gain_r;

        /* advance: 32-bit integer part + carry from the 2^-32 fraction */
        fpos += inc_frac;
        ipos += inc_int + (fpos < inc_frac ? 1u : 0u);

        if (looping && ipos >= le) {
            ipos = wrapped(ipos, ls, le);             /* fraction kept */
            v->laps++;
            if (SRC != SRC_READY && data != (const void *)s->data) { n++; break; }   /* its window is of the lap before */
        } else if (ipos >= pe) {
            if (!looping && ipos >= v->play_end) v->active = 0;
            n++;
            break;
        }
    }
    v->ipos = ipos;
    v->fpos = fpos;
    v->xfcc = xfcc;
    if (SRC == SRC_IMA) {
        v->ima_next = next; v->ima_a = (int16_t)ima_a; v->ima_b = (int16_t)ima_b; v->ima_step = (uint8_t)ima_step;
    }
    if (FIL) { v->fs[0] = f0; v->fs[1] = f1; v->fs[2] = f2; v->fs[3] = f3; }
    return n;
}

#define S16_RENDER_CASE(F, S) \
    case (F) * SRC_COUNT + (S): n0 = render_voice(v, out_l, out_r, n0, to, sr, data, stop, (F), (S)); break;
#define S16_RENDER_FIL(F) \
    S16_RENDER_CASE(F, SRC_MONO) \
    S16_RENDER_CASE(F, SRC_STEREO) \
    S16_RENDER_CASE(F, SRC_ULAW) \
    S16_RENDER_CASE(F, SRC_IMA) \
    S16_RENDER_CASE(F, SRC_READY)

/* The bytes before frame `frame` in a codec; an IMA window begins with a block. */
static size_t bytes_before(const sfz16_sample *s, uint32_t frame) {
    return s->codec == SFZ16_IMA ? (size_t)(frame / SFZ16_IMA_FRAMES) * SFZ16_IMA_BYTES
         : (size_t)frame * s->channels * (s->codec == SFZ16_ULAW ? 1 : 2);
}

/* Where a streamed voice reads from now: its start in memory, then the host's windows. `data` comes back as the
 * address frame 0 would have, `stop` as the last frame there (read as the neighbour of the one before). */
static int stretch(sfz16_engine *eng, int voice, const sfz16_voice_state *v, uint32_t at, const void **data, uint32_t *stop) {
    const sfz16_sample *s = v->sample;
    if (at + 1 < s->held) { *stop = s->held - 1; return 1; }
    sfz16_window w = { NULL, 0, 0, 0 };
    if (eng->fetch) eng->fetch(eng->fetch_host, voice, s, at, &w);
    if (!w.data || !w.count || w.first > at) return 0;
    const uint32_t end = w.first + w.count;                      /* the first frame past it */
    if (end >= (sfz16_looping(v) ? v->loop_end + 1 : s->frames)) *stop = UINT32_MAX;                    /* the sound's own end */
    else if (at + 1 < end) *stop = end - 1;
    else return 0;
    *data = (const void *)((uintptr_t)w.data - bytes_before(s, w.first));
    return 1;
}

/* A streamed voice whose frames run out before this block and a fade: it leaves now, on what it has. */
static void starving(sfz16_engine *eng, int voice, sfz16_voice_state *v, uint32_t frames, float sr) {
    const sfz16_sample *s = v->sample;
    const uint32_t at = s->smooth ? v->ahead : v->ipos;
    sfz16_window w = { NULL, 0, 0, s->held };
    const int looping = sfz16_looping(v);
    if (looping && v->loop_end < s->held) return;                /* its loop is in memory */
    if (eng->fetch) eng->fetch(eng->fetch_host, voice, s, at, &w);
    if (w.ready < s->held) w.ready = s->held;
    if (!looping && w.ready > v->play_end) return;
    if (v->env_stage == S16_ENV_RELEASE && v->env_inc * 0.005f * sr <= -v->env) return;   /* leaving already */
    const float step = (float)v->inc_int + (float)v->inc_frac * (1.0f / 4294967296.0f);
    float left = w.ready > at ? (float)(w.ready - at - 1) : 0.0f;
    if (s->smooth) left = fmaxf(0.0f, left - step * SMOOTH_FRAMES - 1.0f);    /* it reads a stretch whole, even its last */
    const float fade = 0.005f * sr;
    if (left >= step * ((float)frames + fade + 2.0f)) return;
    voice_release_in(v, 0.005f * fminf(1.0f, fmaxf(0.02f, left / (step * fade + 1.0f))), sr);
    eng->starved++;
}

/* `n` frames of the sample from `at` on, side by side: the voice reads them in their order, once. */
static void unpack(sfz16_voice_state *v, const void *data, uint32_t at, uint32_t n, int16_t *l, int16_t *r) {
    const sfz16_sample *s = v->sample;
    const int16_t *d = (const int16_t *)data;
    const uint8_t *bytes = (const uint8_t *)data;
    const int two = s->channels == 2;
    if (s->codec == SFZ16_IMA) {
        int32_t pred = v->ima_b, step = v->ima_step;
        uint32_t next = v->ima_next;
        if (next > at || at / SFZ16_IMA_FRAMES != next / SFZ16_IMA_FRAMES) next = at - at % SFZ16_IMA_FRAMES;
        for (; next < at + n; next++) {
            const uint32_t k = next % SFZ16_IMA_FRAMES;
            const uint8_t *block = bytes + next / SFZ16_IMA_FRAMES * SFZ16_IMA_BYTES;
            if (!k) { pred = (int16_t)(block[0] | block[1] << 8); step = block[2]; }
            const uint32_t both = block[4 + (k >> 1)];
            pred = ima_advance(pred, &step, (k & 1) ? both >> 4 : both & 15);
            if (next >= at) l[next - at] = (int16_t)pred;
        }
        v->ima_next = next; v->ima_b = (int16_t)pred; v->ima_step = (uint8_t)step;
    } else if (s->codec == SFZ16_ULAW) {
        for (uint32_t i = 0; i < n; i++) {
            l[i] = (int16_t)ulaw_decode(bytes[(at + i) << two]);
            if (two) r[i] = (int16_t)ulaw_decode(bytes[(at + i) * 2 + 1]);
        }
    } else if (two) {
        for (uint32_t i = 0; i < n; i++) { l[i] = d[(at + i) * 2]; r[i] = d[(at + i) * 2 + 1]; }
    } else memcpy(l, d + at, n * sizeof(*l));
}

/* THE NEXT FRAMES OF A SOUND WHOSE RATE WAS LOWERED, through 8 points (MESURES 498): at most `want`, from where the voice
 * is, which the loop then walks as for any other. It never loops, and each of its frames is decoded once. Returns
 * how many are ready; 0: the voice ends (`starved` says for want of data). */
static uint32_t read_smooth(sfz16_engine *eng, int voice, sfz16_voice_state *v, uint32_t want, float *out) {
    const sfz16_sample *s = v->sample;
    const int streamed = s->held && s->held < s->frames, two = s->channels == 2;
    if (v->inc_int >= SMOOTH_READ) return 0;                    /* six octaves above its key */
    const uint32_t room = SMOOTH_READ / (v->inc_int + 1);
    const uint32_t m = want < SMOOTH_FRAMES ? (want < room ? want : room) : room < SMOOTH_FRAMES ? room : SMOOTH_FRAMES;
    int16_t line[2][8 + SMOOTH_READ + 16];
    for (int c = 0; c <= two; c++) memcpy(line[c], v->past[c], sizeof(v->past[c]));
    const uint32_t last = v->ipos + (m - 1) * v->inc_int
                        + (uint32_t)((v->fpos + (uint64_t)(m - 1) * v->inc_frac) >> 32);
    const uint32_t end = last + 5, from = v->ahead;             /* four frames past the last one played */
    while (v->ahead < end) {
        const uint32_t at = v->ahead, put = at - from + 8;
        uint32_t n = end - at;
        if (at > v->play_end) {
            for (int c = 0; c <= two; c++) memset(line[c] + put, 0, n * sizeof(int16_t));
        } else {
            const void *data = s->data;
            uint32_t stop = UINT32_MAX;
            if (streamed && !stretch(eng, voice, v, at, &data, &stop)) { eng->starved++; return 0; }
            if (n > v->play_end - at + 1) n = v->play_end - at + 1;
            if (stop != UINT32_MAX && n > stop - at + 1) n = stop - at + 1;
            unpack(v, data, at, n, line[0] + put, line[1] + put);
        }
        v->ahead += n;
    }
    uint32_t ipos = v->ipos, fpos = v->fpos;
    for (uint32_t i = 0; i < m; i++) {
        const uint32_t phase = (fpos >> 25) + ((fpos >> 24) & 1);
        const uint32_t k = ipos + 5 - from;                     /* the first of the eight in the line */
        const int16_t *h = smooth_taps[phase];
        out[i] = (float)dot8(line[0] + k, h) * (1.0f / (32768.0f * 16384.0f));
        out[i + SMOOTH_FRAMES] = two ? (float)dot8(line[1] + k, h) * (1.0f / (32768.0f * 16384.0f)) : out[i];
        fpos += v->inc_frac;
        ipos += v->inc_int + (fpos < v->inc_frac ? 1u : 0u);
    }
    for (int c = 0; c <= two; c++) memcpy(v->past[c], line[c] + (v->ahead - from), sizeof(v->past[c]));
    return m;
}

/* The next frames of a sound in 8 bits stereo, between 2 points: the walk of render_voice, on a copy. */
static uint32_t read_ulaw_stereo(const sfz16_voice_state *v, const uint8_t *bytes, uint32_t stop, uint32_t want, float *out) {
    const int looping = sfz16_looping(v);
    const uint32_t frames_s = v->sample->frames, pe = !looping && v->play_end < stop ? v->play_end : stop;
    const int inside = looping && bytes == (const uint8_t *)v->sample->data;
    const uint32_t edge = inside ? v->loop_end : looping ? UINT32_MAX : frames_s;
    uint32_t ipos = v->ipos, fpos = v->fpos, i = 0;
    if (want > SMOOTH_FRAMES) want = SMOOTH_FRAMES;
    while (i < want) {
        const uint32_t i1 = ipos + 1 < edge ? ipos + 1 : inside ? v->loop_start : ipos;
        const int32_t w = (int32_t)(fpos >> 17);
        for (uint32_t c = 0; c < 2; c++) {
            const int32_t a = ulaw_decode(bytes[ipos * 2 + c]), b = ulaw_decode(bytes[i1 * 2 + c]);
            out[i + c * SMOOTH_FRAMES] = (float)(a + ((w * (b - a)) >> 15)) * (1.0f / 32768.0f);
        }
        i++;
        fpos += v->inc_frac;
        ipos += v->inc_int + (fpos < v->inc_frac ? 1u : 0u);
        if (looping && ipos >= v->loop_end) {
            ipos = wrapped(ipos, v->loop_start, v->loop_end);
            if (bytes != (const uint8_t *)v->sample->data) break;
        } else if (ipos >= pe) break;
    }
    return i;
}

void sfz16_render(sfz16_engine *eng, float *out_l, float *out_r, uint32_t frames) {
    const float sr = eng->host_sample_rate;
    for (int vi = 0; vi < SFZ16_MAX_VOICES; vi++) {
        sfz16_voice_state *v = &eng->voices[vi];
        if (!v->active) continue;
        const sfz16_sample *s = v->sample;
        const sfz16_region *reg = v->region;
        if (!s || !s->data || !reg) { v->active = 0; continue; }

        /* the region's delay (§437): nothing plays and nothing advances before it */
        uint32_t n0 = 0;
        if (v->wait) {
            if (v->wait >= frames) { v->wait -= frames; continue; }
            n0 = v->wait;
            v->wait = 0;
        }

        /* CC crossfade: its new value ramps over the block (no zipper) */
        v->xfcc_inc = 0.0f;
        if (reg->gain_cc74 && v->gain_slide != v->slide) {
            v->gain_slide = v->slide;
            v->slide_gain = powf(10.0f, reg->gain_cc74 * v->slide / (20.0f * 127.0f));
        }
        const int placed = v->note_goal != v->note_gain;
        if (placed) {
            const float d = v->note_goal - v->note_gain;
            v->note_gain = fabsf(d) < 1e-4f ? v->note_goal : v->note_gain + d * 0.15f;
        }
        if (placed || reg->xf_cc_count || reg->gain_cc74) {
            const float target = xf_cc_gain(eng, reg, v->channel_pressure, v->poly_pressure) * v->slide_gain * v->note_gain;
            v->xfcc_inc = (target - v->xfcc) / (float)(frames ? frames : 1);
        }
        if (v->fil && reg->cutoff_cc74 && v->cutoff_slide != v->slide) {
            const float delta = v->slide - v->cutoff_slide;
            v->cutoff_slide += fabsf(delta) < 0.25f ? delta : delta * fminf(1.0f, frames / (0.012f * sr));
            filter_coefficients(v, sr);
        }

        const int two = s->channels == 2;
        const int src = s->smooth || (two && s->codec == SFZ16_ULAW) ? SRC_READY : s->codec == SFZ16_IMA ? SRC_IMA
                      : s->codec == SFZ16_ULAW ? SRC_ULAW : two ? SRC_STEREO : SRC_MONO;
        const int streamed = s->held && s->held < s->frames;
        if (streamed) starving(eng, vi, v, frames - n0, sr);
        while (n0 < frames && v->active) {
        const void *data = s->data;
        uint32_t stop = UINT32_MAX, to = frames;
        float ready[2 * SMOOTH_FRAMES];
        if (s->smooth) {
            const uint32_t m = read_smooth(eng, vi, v, frames - n0, ready);
            if (!m) { v->active = 0; break; }
            data = ready;
            to = n0 + m;
        } else if (streamed && !stretch(eng, vi, v, v->ipos, &data, &stop)) { v->active = 0; eng->starved++; break; }
        if (src == SRC_READY && !s->smooth) {
            to = n0 + read_ulaw_stereo(v, (const uint8_t *)data, stop, frames - n0, ready);
            data = ready;
        }
        switch (v->fil * SRC_COUNT + src) {
            S16_RENDER_FIL(0)
            S16_RENDER_FIL(SFZ16_FIL_LPF_2P + 1)
            S16_RENDER_FIL(SFZ16_FIL_LPF_1P + 1)
            S16_RENDER_FIL(SFZ16_FIL_HPF_1P + 1)
            S16_RENDER_FIL(SFZ16_FIL_HPF_2P + 1)
            S16_RENDER_FIL(SFZ16_FIL_BPF_2P + 1)
            S16_RENDER_FIL(SFZ16_FIL_BRF_2P + 1)
            default: v->active = 0; break;            /* no such filter: never set by the kernel */
        }
        }
    }
    eng->frames += frames;
}
