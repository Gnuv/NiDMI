/*
 * prism.c — the DSP core of the prism of sound. See prism.h (MESURES §445).
 *
 * The modes are coupled-form resonators — a phasor turned by w and shrunk by r each frame — the form that stays
 * stable at every frequency in single-precision float (the direct form blew up at low frequencies, §438), four
 * per pass over the output with their state in registers for the whole block: ~12.5 cycles a mode and a frame on
 * the card (§438). The coefficients are computed at the strike only (libm there, never per frame).
 */
#include "prism.h"

#include <math.h>
#include <string.h>

#define HEADER_BYTES 32
#define VHEAD_BYTES  16

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static float rdf(const uint8_t *p) { uint32_t u = rd32(p); float f; memcpy(&f, &u, 4); return f; }

static void say(char *err, size_t n, const char *what) {
    if (!err || !n) return;
    size_t i = 0;
    for (; what[i] && i + 1 < n; i++) err[i] = what[i];
    err[i] = 0;
}

int prism_open(prism_model *m, const void *blob, size_t bytes, char *err, size_t errlen) {
    const uint8_t *b = (const uint8_t *)blob;
    memset(m, 0, sizeof(*m));
    say(err, errlen, "");
    if (!b || bytes < HEADER_BYTES || b[0] != 'P' || b[1] != 'R' || b[2] != 'S' || b[3] != 'M') { say(err, errlen, "not a prism model"); return -1; }
    if (rd16(b + 4) > PRISM_VERSION) { say(err, errlen, "model format newer than this core"); return -1; }
    if (rd16(b + 6) != HEADER_BYTES) { say(err, errlen, "unexpected header size"); return -1; }
    if (((uintptr_t)b) & 3) { say(err, errlen, "model not 4-byte aligned in memory"); return -1; }
    m->rate = rd32(b + 8);
    m->n_modes = rd16(b + 12);
    m->n_variants = rd16(b + 14);
    m->head_frames = rd16(b + 16);
    m->n_layers = b[18];
    m->n_places = b[19];
    m->key_center = b[20] ? b[20] : 60;
    if (!m->rate || !m->n_modes || !m->n_variants || !m->n_layers || !m->n_places || (m->head_frames & 1)) {
        say(err, errlen, "empty or malformed model"); return -1;
    }
    m->variant_bytes = VHEAD_BYTES + (uint32_t)m->n_modes * 16u + (uint32_t)m->head_frames * 2u;
    const size_t need = HEADER_BYTES + (size_t)m->n_modes * 16u + (size_t)m->n_variants * m->variant_bytes;
    if (bytes < need) { say(err, errlen, "model truncated"); return -1; }
    m->modes = (const prism_mode *)(b + HEADER_BYTES);
    m->variants = b + HEADER_BYTES + (size_t)m->n_modes * 16u;
    for (int i = 0; i < m->n_variants; i++) {
        const uint8_t *v = m->variants + (size_t)i * m->variant_bytes;
        if (v[0] >= m->n_layers || v[1] >= m->n_places) { say(err, errlen, "variant out of the grid"); return -1; }
    }
    return 0;
}

static const uint8_t *variant(const prism_model *m, int i) { return m->variants + (size_t)i * m->variant_bytes; }
uint8_t prism_variant_layer(const prism_model *m, int i) { return variant(m, i)[0]; }
uint8_t prism_variant_place(const prism_model *m, int i) { return variant(m, i)[1]; }
float   prism_variant_peak(const prism_model *m, int i) { return rdf(variant(m, i) + 4); }

/* ── the choice ─────────────────────────────────────────────────────────── */

static uint32_t xorshift(uint32_t *s) {
    uint32_t x = *s ? *s : 0x9e3779b9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return *s = x;
}

void prism_picker_init(prism_picker *p, uint32_t seed) { p->rng = seed ? seed : 1u; p->last = -1; }

int prism_pick(const prism_model *m, prism_picker *p, float velocity, float place) {
    if (velocity < 0) velocity = 0; if (velocity > 1) velocity = 1;
    if (place < 0) place = 0; if (place > 1) place = 1;
    int L = (int)(velocity * m->n_layers); if (L >= m->n_layers) L = m->n_layers - 1;
    const float P = place * (float)(m->n_places - 1);
    /* the distance to the cell: a layer away weighs two places — a softer hit of the same place sounds nearer than
     * the same force elsewhere on the object */
    float best = 1e9f;
    int count = 0;
    for (int i = 0; i < m->n_variants; i++) {
        const float d = 2.0f * fabsf((float)prism_variant_layer(m, i) - (float)L)
                      + fabsf((float)prism_variant_place(m, i) - P);
        if (d < best - 0.25f) { best = d; count = 1; }
        else if (d < best + 0.25f) count++;
    }
    const int avoid = (count > 1) ? p->last : -1;
    int pick = (int)(xorshift(&p->rng) % (uint32_t)(count - (avoid >= 0 ? 1 : 0)));
    for (int i = 0; i < m->n_variants; i++) {
        const float d = 2.0f * fabsf((float)prism_variant_layer(m, i) - (float)L)
                      + fabsf((float)prism_variant_place(m, i) - P);
        if (d >= best + 0.25f || i == avoid) continue;
        if (pick-- == 0) { p->last = i; return i; }
    }
    p->last = -1;
    return 0;
}

/* ── the voice ──────────────────────────────────────────────────────────── */

void prism_voice_init(prism_voice *v) { memset(v, 0, sizeof(*v)); v->decay = 1.0f; }

static void coefficient(prism_voice *v, int j) {
    const float r = v->t60[j] > 0.0f ? expf(-6.9077553f / (v->t60[j] * v->decay * v->rate)) : 0.0f;
    v->c[j] = r * v->cw[j];
    v->k[j] = r * v->sw[j];
}

void prism_voice_hardness(prism_voice *v, float h) {
    v->hard = h < -1.0f ? -1.0f : h > 1.0f ? 1.0f : h;
}

void prism_voice_decay(prism_voice *v, float factor) {
    if (factor < 0.01f) factor = 0.01f;
    if (factor == v->decay) return;
    v->decay = factor;
    for (int j = 0; j < v->n; j++) coefficient(v, j);
}

void prism_voice_strike(prism_voice *v, const prism_model *m, int i, int profile, float gain, float semitones,
                        float rate) {
    const uint8_t *vb = variant(m, i);
    const float ratio = powf(2.0f, semitones / 12.0f);
    const float nyq = 0.45f * rate;
    if (profile > m->n_modes) profile = m->n_modes;
    if (profile > PRISM_MAX_MODES) profile = PRISM_MAX_MODES;
    /* Slot j is mode j of the bank in every variant: what still rings there is halved (a mallet on a ringing
     * object) and the new strike added — the old part takes the new variant's coefficients, a drift of a few
     * cents. A voice never computes more than its profile, however many strikes. */
    const float keep = v->sounding ? 0.5f * v->env : 0.0f;
    if (v->decay <= 0.0f) v->decay = 1.0f;
    v->rate = rate;
    const int n_old = v->sounding ? v->n : 0;
    const uint8_t *mm = vb + VHEAD_BYTES;
    const float h = v->hard, f_ref = rdf(mm);          /* the hardness tilts around the first (strongest) mode */
    int n = 0;
    for (int j = 0; j < profile; j++, n++) {
        const float f = rdf(mm + 16 * j) * ratio, t60 = rdf(mm + 16 * j + 4);
        float a = rdf(mm + 16 * j + 8) * gain;
        const float ph = rdf(mm + 16 * j + 12);
        if (h != 0.0f && f_ref > 0.0f && f > f_ref * ratio) {   /* a shelf: the modes under the first untouched */
            float t = powf(f / (f_ref * ratio), h);
            a *= t < 0.0625f ? 0.0625f : t > 4.0f ? 4.0f : t;
        }
        const float s0 = j < n_old ? v->s[j] * keep : 0.0f, q0 = j < n_old ? v->q[j] * keep : 0.0f;
        if (f <= 0.0f || f >= nyq || t60 <= 0.0f) {          /* above the band: silent, its slot kept */
            v->c[n] = v->k[n] = v->s[n] = v->q[n] = v->cw[n] = v->sw[n] = v->t60[n] = 0.0f;
            continue;
        }
        const float w = 6.2831853f * f / rate;
        v->cw[n] = cosf(w); v->sw[n] = sinf(w); v->t60[n] = t60;
        coefficient(v, n);
        v->s[n] = s0 + (a > 0.0f ? a * cosf(ph) : 0.0f);
        v->q[n] = q0 + (a > 0.0f ? a * sinf(ph) : 0.0f);
    }
    while (n & 3) { v->s[n] = v->q[n] = v->c[n] = v->k[n] = v->cw[n] = v->sw[n] = v->t60[n] = 0.0f; n++; }
    v->n = n;
    v->res = (const int16_t *)(vb + VHEAD_BYTES + 16u * m->n_modes);
    v->res_frames = m->head_frames;
    v->res_scale = rdf(vb + 8) / 32767.0f * gain;
    v->pos = 0.0f;
    v->step = (float)m->rate / rate * ratio;
    /* the residual's tilt: a one-pole lowpass, its output mixed with the input (see prism_voice_hardness) */
    v->res_lp = 0.0f;
    if (h > 0.0f) {
        v->res_a = 1.0f - expf(-6.2831853f * 2000.0f / rate);
        v->res_wx = 1.0f + 2.0f * h; v->res_wl = -2.0f * h;
    } else if (h < 0.0f) {
        float fc = 12000.0f * exp2f(5.0f * h);
        if (fc > 0.45f * rate) fc = 0.45f * rate;
        v->res_a = 1.0f - expf(-6.2831853f * fc / rate);
        v->res_wx = 0.0f; v->res_wl = 1.0f;
    } else {
        v->res_a = 0.0f; v->res_wx = 1.0f; v->res_wl = 0.0f;
    }
    v->env = 1.0f;
    v->rel_mul = 1.0f;
    v->sounding = 1;
}

void prism_voice_release(prism_voice *v, float seconds, float rate) {
    v->rel_mul = seconds > 0.0f ? expf(-6.9077553f / (seconds * rate)) : 1.0f;
}

int prism_voice_render(prism_voice *v, float *out, int frames) {
    if (!v->sounding) return 0;
    const int env_moves = v->rel_mul < 1.0f;
    float tmp[64];                                     /* a release: the block in pieces, the envelope on each */
    int done = 0;
    float energy = 0.0f;
    while (done < frames) {
        const int len = env_moves ? (frames - done < 64 ? frames - done : 64) : frames;
        if (env_moves) memset(tmp, 0, sizeof(float) * (size_t)len);
        float *dst = env_moves ? tmp : out + done;
        for (int i = 0; i < v->n; i += 4) {
            float s0 = v->s[i], s1 = v->s[i + 1], s2 = v->s[i + 2], s3 = v->s[i + 3];
            float q0 = v->q[i], q1 = v->q[i + 1], q2 = v->q[i + 2], q3 = v->q[i + 3];
            const float c0 = v->c[i], c1 = v->c[i + 1], c2 = v->c[i + 2], c3 = v->c[i + 3];
            const float k0 = v->k[i], k1 = v->k[i + 1], k2 = v->k[i + 2], k3 = v->k[i + 3];
            for (int n = 0; n < len; n++) {
                dst[n] += (s0 + s1) + (s2 + s3);                 /* the output BEFORE the turn: t = 0 is the strike */
                float t;
                t = c0 * s0 - k0 * q0; q0 = k0 * s0 + c0 * q0; s0 = t;
                t = c1 * s1 - k1 * q1; q1 = k1 * s1 + c1 * q1; s1 = t;
                t = c2 * s2 - k2 * q2; q2 = k2 * s2 + c2 * q2; s2 = t;
                t = c3 * s3 - k3 * q3; q3 = k3 * s3 + c3 * q3; s3 = t;
            }
            /* a mode under -200 dB is zero: no denormals for the rest of its life */
            if (fabsf(s0) + fabsf(q0) < 1e-10f) s0 = q0 = 0; if (fabsf(s1) + fabsf(q1) < 1e-10f) s1 = q1 = 0;
            if (fabsf(s2) + fabsf(q2) < 1e-10f) s2 = q2 = 0; if (fabsf(s3) + fabsf(q3) < 1e-10f) s3 = q3 = 0;
            v->s[i] = s0; v->s[i + 1] = s1; v->s[i + 2] = s2; v->s[i + 3] = s3;
            v->q[i] = q0; v->q[i + 1] = q1; v->q[i + 2] = q2; v->q[i + 3] = q3;
            energy += fabsf(s0) + fabsf(s1) + fabsf(s2) + fabsf(s3) + fabsf(q0) + fabsf(q1) + fabsf(q2) + fabsf(q3);
        }
        /* the attack residual, read at the model's rate (linear interpolation) */
        if (v->res && v->pos < (float)(v->res_frames - 1)) {
            const float last = (float)(v->res_frames - 1);
            if (v->res_wl == 0.0f) {                     /* as recorded */
                for (int n = 0; n < len && v->pos < last; n++) {
                    const int ip = (int)v->pos;
                    const float fr = v->pos - (float)ip;
                    dst[n] += ((float)v->res[ip] + fr * (float)(v->res[ip + 1] - v->res[ip])) * v->res_scale;
                    v->pos += v->step;
                }
            } else {                                     /* tilted by the hardness */
                const float a = v->res_a, wx = v->res_wx, wl = v->res_wl;
                float lp = v->res_lp;
                for (int n = 0; n < len && v->pos < last; n++) {
                    const int ip = (int)v->pos;
                    const float fr = v->pos - (float)ip;
                    const float x = ((float)v->res[ip] + fr * (float)(v->res[ip + 1] - v->res[ip])) * v->res_scale;
                    lp += a * (x - lp);
                    dst[n] += wx * x + wl * lp;
                    v->pos += v->step;
                }
                v->res_lp = lp;
            }
        }
        if (env_moves) {
            float env = v->env;
            for (int n = 0; n < len; n++) { env *= v->rel_mul; out[done + n] += tmp[n] * env; }
            v->env = env;
        }
        done += len;
    }
    const int residual_left = v->res && v->pos < (float)(v->res_frames - 1);
    if ((energy < 1e-6f && !residual_left) || v->env < 1e-5f) {
        v->sounding = 0;
        v->n = 0;
    }
    return v->sounding;
}
