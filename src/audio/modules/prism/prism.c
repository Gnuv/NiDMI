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
    /* the sections (MESURES §468): optional; a malformed one is refused, an unknown one skipped */
    size_t at = rd32(b + 24);
    if (at) {
        if (at < need || (at & 3)) { say(err, errlen, "sections misplaced"); return -1; }
        while (at + 8 <= bytes) {
            const uint32_t tag = rd32(b + at), len = rd32(b + at + 4);
            const uint8_t *q = b + at + 8;
            if ((len & 3) || at + 8 + (size_t)len > bytes) { say(err, errlen, "section truncated"); return -1; }
            if (tag == 0x4C425457u) {                                 /* "WTBL" */
                prism_table *t = &m->table;
                if (len < 12) { say(err, errlen, "wavetable malformed"); return -1; }
                t->frames = rd16(q); t->levels = rd16(q + 2); t->len0 = rd16(q + 4); t->harmonics = rd16(q + 6);
                t->f0 = rdf(q + 8);
                if (!t->frames || !t->levels || t->levels > PRISM_TB_LEVELS || t->len0 < 16 || (t->len0 & (t->len0 - 1))
                    || (t->len0 >> (t->levels - 1)) < 8 || !(t->f0 > 0.0f)) { say(err, errlen, "wavetable malformed"); return -1; }
                size_t o = 12;
                t->times = (const float *)(q + o); o += 4u * t->frames;
                t->gains = (const float *)(q + o); o += 4u * t->frames;
                for (int l = 0; l < t->levels; l++) { t->level[l] = (const int16_t *)(q + o); o += 2u * t->frames * (size_t)(t->len0 >> l); }
                if (o > len) { say(err, errlen, "wavetable truncated"); memset(t, 0, sizeof *t); return -1; }
            } else if (tag == 0x53494F4Eu) {                          /* "NOIS" */
                prism_noise *z = &m->noise;
                if (len < 4) { say(err, errlen, "noise malformed"); return -1; }
                z->bands = rd16(q);
                if (z->bands > PRISM_NZ_BANDS || 4u + 12u * z->bands > len) { say(err, errlen, "noise malformed"); memset(z, 0, sizeof *z); return -1; }
                z->band = (const float *)(q + 4);
            }
            at += 8 + (size_t)len;
        }
    }
    return 0;
}

static const uint8_t *variant(const prism_model *m, int i) { return m->variants + (size_t)i * m->variant_bytes; }

/* ── the object: one model, or a morph ───────────────────────────────────── */

int prism_object_open(prism_object *o, const void *blob, size_t bytes, char *err, size_t errlen) {
    const uint8_t *b = (const uint8_t *)blob;
    memset(o, 0, sizeof(*o));
    if (b && bytes >= 4 && b[0] == 'P' && b[1] == 'R' && b[2] == 'S' && b[3] == 'X') {
        if (bytes < 16) { say(err, errlen, "morph truncated"); return -1; }
        const uint16_t ver = rd16(b + 4), hdr = rd16(b + 6);
        if (ver > 2) { say(err, errlen, "morph format newer than this core"); return -1; }
        uint32_t off[PRISM_MAX_CHAIN], len[PRISM_MAX_CHAIN];
        uint16_t k, ns;
        if (ver <= 1) {                                  /* two models: offsets at 8, slots at 24 */
            if (bytes < HEADER_BYTES) { say(err, errlen, "morph truncated"); return -1; }
            if (hdr != HEADER_BYTES) { say(err, errlen, "unexpected header size"); return -1; }
            k = 2;
            off[0] = rd32(b + 8); len[0] = rd32(b + 12); off[1] = rd32(b + 16); len[1] = rd32(b + 20);
            ns = rd16(b + 24);
        } else {
            k = rd16(b + 8); ns = rd16(b + 10);
            if (k < 2 || k > PRISM_MAX_CHAIN) { say(err, errlen, "chain of 2 to 4 models only"); return -1; }
            if (hdr != 16u + 8u * k || bytes < hdr) { say(err, errlen, "unexpected header size"); return -1; }
            for (int m = 0; m < k; m++) { off[m] = rd32(b + 16 + 8 * m); len[m] = rd32(b + 20 + 8 * m); }
        }
        if (!ns || ns > PRISM_MAX_MODES || (uint32_t)hdr + (uint32_t)k * ns > bytes) { say(err, errlen, "malformed morph"); return -1; }
        for (int m = 0; m < k; m++) {
            if ((off[m] & 3) || (uint64_t)off[m] + len[m] > bytes) { say(err, errlen, "malformed morph"); return -1; }
            if (prism_open(&o->chain[m], b + off[m], len[m], err, errlen)) return -1;
        }
        for (int j = 0; j < ns; j++) {
            int any = 0;
            for (int m = 0; m < k; m++) {
                const uint8_t v = b[hdr + k * j + m];
                if (v != PRISM_NO_MODE && v >= o->chain[m].n_modes) { say(err, errlen, "slot out of the models"); return -1; }
                o->cs[m][j] = v; any |= v != PRISM_NO_MODE;
            }
            if (!any) { say(err, errlen, "slot out of the models"); return -1; }
        }
        o->morph = 1; o->n_chain = (uint8_t)k; o->chain_slots = ns; o->seg = 0xFF;
        prism_object_select(o, 0.0f);
        return 0;
    }
    if (prism_open(&o->a, blob, bytes, err, errlen)) return -1;
    o->n_chain = 1;
    o->n_slots = o->a.n_modes > PRISM_MAX_MODES ? PRISM_MAX_MODES : o->a.n_modes;
    for (int j = 0; j < o->n_slots; j++) { o->sa[j] = (uint8_t)j; o->sb[j] = PRISM_NO_MODE; }
    return 0;
}

float prism_object_select(prism_object *o, float position) {
    if (o->n_chain < 2) return 0.0f;
    position = position < 0.0f ? 0.0f : position > 1.0f ? 1.0f : position;
    const float p = position * (float)(o->n_chain - 1);
    int seg = (int)p;
    if (seg > o->n_chain - 2) seg = o->n_chain - 2;
    if (seg != o->seg) {                                 /* the link's slots: those that sound in either model */
        o->seg = (uint8_t)seg;
        o->a = o->chain[seg]; o->b = o->chain[seg + 1];
        int n = 0;
        for (int j = 0; j < o->chain_slots; j++) {
            const uint8_t x = o->cs[seg][j], y = o->cs[seg + 1][j];
            if (x == PRISM_NO_MODE && y == PRISM_NO_MODE) continue;
            o->sa[n] = x; o->sb[n] = y; n++;
        }
        o->n_slots = (uint16_t)n;
    }
    const float t = p - (float)seg;
    return t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
}

float prism_object_register(const prism_object *o, float note) {
    const int K = o->n_chain;
    if (K < 2) return -1.0f;
    for (int k = 1; k < K; k++) if (o->chain[k].key_center <= o->chain[k - 1].key_center) return -1.0f;
    if (note <= (float)o->chain[0].key_center) return 0.0f;
    if (note >= (float)o->chain[K - 1].key_center) return 1.0f;
    int k = 0;
    while (note > (float)o->chain[k + 1].key_center) k++;
    const float lo = (float)o->chain[k].key_center, hi = (float)o->chain[k + 1].key_center;
    return ((float)k + (note - lo) / (hi - lo)) / (float)(K - 1);
}

float prism_object_key(const prism_object *o, float morph) {
    if (!o->morph || morph <= 0.0f) return (float)o->a.key_center;
    if (morph >= 1.0f) return (float)o->b.key_center;
    return (float)o->a.key_center + morph * ((float)o->b.key_center - (float)o->a.key_center);
}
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

/* What the rattle's contact force gives its resonances (calibrated: a loud strike's rattle a fraction of the body). */
#define BUZZ_GAIN 0.1f

/* ── the voice ──────────────────────────────────────────────────────────── */

void prism_voice_init(prism_voice *v) {
    memset(v, 0, sizeof(*v));
    v->decay = 1.0f;
    v->bend_r = 1.0f;
    v->attack = 1.0f;
    v->stretch_e = 1.0f;
    for (int j = 0; j < PRISM_MAX_MODES; j++) v->btilt[j] = 1.0f;
    v->tb_speed = 1.0f; v->tb_dir = 1.0f;
    v->nz_rng = 0x6d2b79f5u;
    v->buzz_tone = 2100.0f; v->buzz_spread = 1.6f; v->buzz_decay = 0.06f; v->buzz_jit = 0.3f; v->buzz_gain = 1.0f;
    v->buzz_drift[0] = v->buzz_drift[1] = v->buzz_drift[2] = 1.0f;
}

/* The loose part's three resonances, from its shape and the strike's drifts. */
static void buzz_tune(prism_voice *v) {
    if (v->rate <= 0.0f) return;
    float f = v->buzz_tone, t = v->buzz_decay;
    static const float tk[3] = {1.0f, 0.75f, 0.5f};
    for (int r = 0; r < 3; r++, f *= v->buzz_spread) {
        float fr = f * v->buzz_drift[r];
        if (fr > 0.45f * v->rate) fr = 0.45f * v->rate;
        const float w = 6.2831853f * fr / v->rate, rr = expf(-6.9077553f / (t * tk[r] * v->rate));
        v->buzz_c[r] = rr * cosf(w); v->buzz_k[r] = rr * sinf(w);
    }
}

void prism_voice_buzz_shape(prism_voice *v, float tone, float spread, float decay, float jitter, int sides, float gain) {
    tone = tone < 100.0f ? 100.0f : tone > 12000.0f ? 12000.0f : tone;
    spread = spread < 1.0f ? 1.0f : spread > 4.0f ? 4.0f : spread;
    decay = decay < 0.002f ? 0.002f : decay > 2.0f ? 2.0f : decay;
    jitter = jitter < 0.0f ? 0.0f : jitter > 1.0f ? 1.0f : jitter;
    gain = gain < 0.0f ? 0.0f : gain;
    v->buzz_jit = jitter; v->buzz_sides = sides ? 1 : 0; v->buzz_gain = gain;
    if (tone == v->buzz_tone && spread == v->buzz_spread && decay == v->buzz_decay) return;
    v->buzz_tone = tone; v->buzz_spread = spread; v->buzz_decay = decay;
    buzz_tune(v);                                       /* what rings follows: three cosf/sinf/expf, on a change only */
}

static void coefficient(prism_voice *v, int j) {
    const float r = v->t60[j] > 0.0f ? expf(-6.9077553f / (v->t60[j] * v->decay * v->rate)) : 0.0f;
    v->c[j] = r * v->cw[j];
    v->k[j] = r * v->sw[j];
    v->rub[j] = r > 0.0f ? v->amp[j] * sqrtf(1.0f - r * r) : 0.0f;
}

void prism_voice_pressure(prism_voice *v, float pressure, float level) {
    pressure = pressure < 0.0f ? 0.0f : pressure > 1.0f ? 1.0f : pressure;
    v->press = pressure;
    v->press_gain = 1.7320508f * level;               /* a uniform noise of variance 1/3: × sqrt 3 */
    if (!v->press_rng) v->press_rng = 0x9e3779b9u;
    if (pressure > 0.0f && !v->sounding && v->n > 0 && v->rel_mul >= 1.0f) {   /* held, fallen silent: again */
        v->sounding = 1;
        v->env = 1.0f;
    }
}

void prism_voice_hardness(prism_voice *v, float h) {
    v->hard = h < -1.0f ? -1.0f : h > 1.0f ? 1.0f : h;
}

void prism_voice_buzz(prism_voice *v, float amount, float level) {
    amount = amount < 0.0f ? 0.0f : amount > 1.0f ? 1.0f : amount;
    v->buzz_amt = amount;
    v->buzz_level = level;
    v->buzz_g = amount;                                 /* the threshold itself is the object's: set at the strike */
    if (!v->buzz_rng) v->buzz_rng = 0x2545f491u;
}

/* The motion of a loud hit of the object: the mean, over the variants of its loudest layer, of the sum of the first
 * four slots' amplitudes (a mean, not the largest: one hit of the boing moved eight times as much as the others). */
static float loud_motion(const prism_object *o) {
    float sum = 0.0f;
    int count = 0;
    for (int k = 0; k < (o->morph ? 2 : 1); k++) {
        const prism_model *m = k ? &o->b : &o->a;
        const uint8_t *slots = k ? o->sb : o->sa;
        for (int i = 0; i < m->n_variants; i++) {
            if (prism_variant_layer(m, i) != m->n_layers - 1) continue;
            const uint8_t *vb = variant(m, i) + VHEAD_BYTES;
            for (int j = 0; j < 4 && j < o->n_slots; j++)
                if (slots[j] != PRISM_NO_MODE) sum += fabsf(rdf(vb + 16 * slots[j] + 8));
            count++;
        }
    }
    return count ? sum / (float)count : 0.0f;
}

void prism_voice_decay(prism_voice *v, float factor) {
    if (factor < 0.01f) factor = 0.01f;
    if (factor == v->decay) return;
    v->decay = factor;
    for (int j = 0; j < v->n; j++) coefficient(v, j);
}

/* One slot of a variant: its mode j (f, t60, amplitude, phase), or nothing. */
static void vmode(const prism_model *m, const uint8_t *vb, int j, float *f, float *t60, float *a, float *ph) {
    if (!vb || j == PRISM_NO_MODE) { *f = *t60 = *a = *ph = 0.0f; return; }
    const uint8_t *p = vb + VHEAD_BYTES + 16 * j;
    (void)m;
    *f = rdf(p); *t60 = rdf(p + 4); *a = rdf(p + 8); *ph = rdf(p + 12);
}

/* The slot's frequency and decay at x along the morph (geometric; one side absent: the other's). */
static void glide(float fa, float fb, float ta, float tb, float x, float *f, float *t60) {
    if (fa <= 0.0f) { *f = fb; *t60 = tb; return; }
    if (fb <= 0.0f || x <= 0.0f) { *f = fa; *t60 = ta; return; }
    if (x >= 1.0f) { *f = fb; *t60 = tb; return; }
    *f = fa * powf(fb / fa, x);
    *t60 = (ta > 0.0f && tb > 0.0f) ? ta * powf(tb / ta, x) : (ta > 0.0f ? ta : tb);
}

/* A mode's frequency stretched around the first slot's (MESURES §468). */
static float stretched(const prism_voice *v, float f) {
    if (v->stretch_e == 1.0f || f <= 0.0f || v->f_ref <= 0.0f) return f;
    return v->f_ref * powf(f / v->f_ref, v->stretch_e);
}

/* The brightness's gain on a mode of frequency f (as struck, before the bend). */
static float bright_gain(const prism_voice *v, float f) {
    if (v->bright == 0.0f || v->f_ref <= 0.0f || f <= v->f_ref) return 1.0f;
    const float t = powf(f / v->f_ref, v->bright);
    return t < 0.0625f ? 0.0625f : t > 4.0f ? 4.0f : t;
}

static void set_mode(prism_voice *v, int n, float f, float t60, float nyq) {
    if (f <= 0.0f || f >= nyq || t60 <= 0.0f) { v->c[n] = v->k[n] = v->cw[n] = v->sw[n] = v->t60[n] = v->rub[n] = 0.0f; return; }
    const float w = 6.2831853f * f / v->rate;
    v->cw[n] = cosf(w); v->sw[n] = sinf(w); v->t60[n] = t60;
    coefficient(v, n);
}

static void strike(prism_voice *v, const prism_object *o, int ia, int ib, float x, int profile, float gain,
                   float semitones, float rate) {
    const prism_model *ma = &o->a, *mb = o->morph ? &o->b : 0;
    const uint8_t *va = variant(ma, ia), *vb2 = mb ? variant(mb, ib) : 0;
    if (!mb) x = 0.0f;
    x = x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x;
    const float wa = 1.0f - x, wb = x;
    const float ratio = powf(2.0f, semitones / 12.0f);
    const float nyq = 0.45f * rate;
    if (profile > o->n_slots) profile = o->n_slots;
    if (profile > PRISM_MAX_MODES) profile = PRISM_MAX_MODES;
    /* Slot j is the same pair of modes in every variant: what still rings there is halved (a mallet on a ringing
     * object) and the new strike added — the old part takes the new variant's coefficients, a drift of a few
     * cents. A voice never computes more than its profile, however many strikes. */
    const float keep = v->sounding ? 0.5f * v->env : 0.0f;
    if (v->decay <= 0.0f) v->decay = 1.0f;
    v->rate = rate;
    v->morph = x; v->ratio = ratio; v->glides = mb != 0;
    const int n_old = v->sounding ? v->n : 0;
    /* the hardness tilts around the first slot (the strongest) */
    float f_ref, t_ref;
    {
        float fa, ta, aa, pa, fb, tb, ab, pb;
        vmode(ma, va, o->sa[0], &fa, &ta, &aa, &pa);
        vmode(mb, vb2, o->sb[0], &fb, &tb, &ab, &pb);
        glide(fa, fb, ta, tb, x, &f_ref, &t_ref);
    }
    const float h = v->hard;
    v->f_ref = f_ref * ratio;
    int n = 0;
    for (int j = 0; j < profile; j++, n++) {
        float fa, ta, aa, pa, fb, tb, ab, pb, f, t60;
        vmode(ma, va, o->sa[j], &fa, &ta, &aa, &pa);
        vmode(mb, vb2, o->sb[j], &fb, &tb, &ab, &pb);
        glide(fa, fb, ta, tb, x, &f, &t60);
        f *= ratio;
        float a = (wb == 0.0f ? aa : wa == 0.0f ? ab : wa * aa + wb * ab) * gain;
        const float ph = x < 0.5f ? (fa > 0.0f ? pa : pb) : (fb > 0.0f ? pb : pa);
        if (h != 0.0f && f_ref > 0.0f && f > f_ref * ratio) {   /* a shelf: the modes under the first untouched */
            float t = powf(f / (f_ref * ratio), h);
            a *= t < 0.0625f ? 0.0625f : t > 4.0f ? 4.0f : t;
        }
        const float bg = bright_gain(v, f);                      /* the brightness: the old part keeps its tilt, */
        a *= bg;                                                 /*   the new one takes the current (§468) */
        const float s0 = j < n_old ? v->s[j] * keep * (bg / v->btilt[j]) : 0.0f;
        const float q0 = j < n_old ? v->q[j] * keep * (bg / v->btilt[j]) : 0.0f;
        v->btilt[n] = bg;
        v->amp[n] = gain > 0.0f ? fabsf(a) / gain : 0.0f;
        v->fa[n] = fa * ratio; v->fb[n] = fb * ratio; v->ta[n] = ta; v->tb[n] = tb;
        set_mode(v, n, stretched(v, f) * v->bend_r, t60, nyq);   /* the bend (§462) moves what rings, not its tilt */
        if (v->t60[n] == 0.0f) { v->s[n] = v->q[n] = 0.0f; continue; }   /* above the band: silent, its slot kept */
        v->s[n] = s0 + (a > 0.0f ? a * cosf(ph) : 0.0f);
        v->q[n] = q0 + (a > 0.0f ? a * sinf(ph) : 0.0f);
    }
    while (n & 3) {
        v->s[n] = v->q[n] = v->c[n] = v->k[n] = v->cw[n] = v->sw[n] = v->t60[n] = 0.0f;
        v->amp[n] = v->rub[n] = 0.0f; v->btilt[n] = 1.0f;
        v->fa[n] = v->fb[n] = v->ta[n] = v->tb[n] = 0.0f; n++;
    }
    v->n = n;
    /* the residuals: A's, and B's crossfaded with it */
    const prism_model *m1 = wa > 0.0f ? ma : mb;
    const uint8_t *r1 = wa > 0.0f ? va : vb2;
    v->res = (const int16_t *)(r1 + VHEAD_BYTES + 16u * m1->n_modes);
    v->res_frames = m1->head_frames;
    v->res_scale = rdf(r1 + 8) / 32767.0f * gain * v->attack * (wa > 0.0f && wb > 0.0f ? wa : 1.0f);
    v->pos = 0.0f;
    v->step = (float)m1->rate / rate * ratio;
    if (wa > 0.0f && wb > 0.0f) {
        v->res2 = (const int16_t *)(vb2 + VHEAD_BYTES + 16u * mb->n_modes);
        v->res2_frames = mb->head_frames;
        v->res2_scale = rdf(vb2 + 8) / 32767.0f * gain * v->attack * wb;
        v->pos2 = 0.0f;
        v->step2 = (float)mb->rate / rate * ratio;
    } else {
        v->res2 = 0; v->res2_frames = 0; v->pos2 = 0.0f;
    }
    /* the residual's tilt: a one-pole lowpass, its output mixed with the input (see prism_voice_hardness) */
    v->res_lp = 0.0f; v->res2_lp = 0.0f;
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
    /* the loud motion at every strike, the rattle on or not: a dial turned up during the note finds it there
     * (MESURES §470: measured from 0 at the strike, its gain divided by nothing, the rattle burst) */
    v->buzz_ref = loud_motion(o) * v->buzz_level;
    {
        if (!v->buzz_rng) v->buzz_rng = 0x2545f491u;
        /* the loose part's resonances drift from one strike to the next, as a part that moves */
        for (int r = 0; r < 3; r++) {
            uint32_t x = v->buzz_rng; x ^= x << 13; x ^= x >> 17; x ^= x << 5; v->buzz_rng = x;
            v->buzz_drift[r] = 1.0f + (v->buzz_jit / 6.0f) * ((float)(int32_t)x * 4.6566e-10f);
            if (!v->sounding) { v->buzz_s[r] = v->buzz_q[r] = 0.0f; v->buzz_prev = v->buzz_ex = 0.0f; }
        }
        v->rate = rate;
        buzz_tune(v);
    }
    /* the wavetable and the noise (§468): the nearer model's, struck at the same gain and transposition */
    const prism_model *mn = (mb && x >= 0.5f) ? mb : ma;
    /* a table that sounds keeps its phase and what it last played: the first sub-block crossfades it into the
     * new strike (MESURES §470: it restarted from 0, a jump at each note) */
    const int tb_was = v->wt != 0;
    v->nz_was = v->nz != 0;
    v->wt = 0; v->nz = 0;
    v->tb_gain = gain; v->tb_ratio = ratio; v->tb_dir = 1.0f;
    if (!tb_was) { v->tb_phase = 0.0f; v->tb_lvl = -1; }
    v->tb_held = 1; v->tb_live = mn->table.frames > 0;
    if (v->tb_live && v->tb_level > 0.0f) {
        v->wt = &mn->table;
        v->tb_T = -1.0f;                                         /* placed at the first render, from pos */
    }
    v->nz_gain = gain; v->nz_live = mn->noise.bands > 0;
    if (v->nz_live) {
        const prism_noise *z = &mn->noise;
        for (int b = 0; b < z->bands; b++) {
            float fc = z->band[3 * b];
            if (fc > 0.16f * rate) fc = 0.16f * rate;          /* the Chamberlin filter's stable range */
            v->nz_f[b] = 2.0f * sinf(3.14159265f * fc / rate);
            v->nz_env[b] = 1.0f;
            if (!v->sounding) v->nz_lp[b] = v->nz_bp[b] = 0.0f;
        }
        if (v->nz_level > 0.0f) { if (!v->nz_was) v->nz_lv = v->nz_level; v->nz = z; }
    }
    v->gate = 1;
    v->env = 1.0f;
    v->rel_mul = 1.0f;
    v->sounding = 1;
}

void prism_voice_strike(prism_voice *v, const prism_model *m, int i, int profile, float gain, float semitones,
                        float rate) {
    prism_object o;
    memset(&o, 0, sizeof o);
    o.a = *m;
    o.n_slots = m->n_modes > PRISM_MAX_MODES ? PRISM_MAX_MODES : m->n_modes;
    for (int j = 0; j < o.n_slots; j++) { o.sa[j] = (uint8_t)j; o.sb[j] = PRISM_NO_MODE; }
    strike(v, &o, i, 0, 0.0f, profile, gain, semitones, rate);
}

void prism_voice_strike_object(prism_voice *v, const prism_object *o, int ia, int ib, float morph, int profile,
                               float gain, float semitones, float rate) {
    strike(v, o, ia, ib, morph, profile, gain, semitones, rate);
}

void prism_voice_morph(prism_voice *v, float morph) {
    morph = morph < 0.0f ? 0.0f : morph > 1.0f ? 1.0f : morph;
    if (!v->glides || !v->sounding || morph == v->morph) return;
    v->morph = morph;
    const float nyq = 0.45f * v->rate;
    for (int j = 0; j < v->n; j++) {
        if (v->fa[j] <= 0.0f && v->fb[j] <= 0.0f) continue;
        float f, t60;
        glide(v->fa[j], v->fb[j], v->ta[j], v->tb[j], morph, &f, &t60);
        f = stretched(v, f) * v->bend_r;
        if (f <= 0.0f || f >= nyq || t60 <= 0.0f) continue;          /* out of the band: it keeps its last turn */
        const float w = 6.2831853f * f / v->rate;
        v->cw[j] = cosf(w); v->sw[j] = sinf(w); v->t60[j] = t60;
        coefficient(v, j);
    }
}

void prism_voice_bend(prism_voice *v, float semitones) {
    if (semitones < -48.0f) semitones = -48.0f; else if (semitones > 48.0f) semitones = 48.0f;
    const float r = exp2f(semitones / 12.0f);
    if (r == v->bend_r) return;
    v->bend_r = r;
    if (!v->sounding || v->rate <= 0.0f) return;        /* the next strike takes it */
    const float nyq = 0.45f * v->rate;
    for (int j = 0; j < v->n; j++) {
        if (v->t60[j] <= 0.0f) continue;                /* a silent slot stays silent */
        float f, t60;
        glide(v->fa[j], v->fb[j], v->ta[j], v->tb[j], v->glides ? v->morph : 0.0f, &f, &t60);
        f = stretched(v, f) * r;
        if (f <= 0.0f || f >= nyq) continue;            /* out of the band: it keeps its last turn */
        const float rm = sqrtf(v->c[j] * v->c[j] + v->k[j] * v->k[j]);   /* its decay a sample, kept */
        const float w = 6.2831853f * f / v->rate;
        v->cw[j] = cosf(w); v->sw[j] = sinf(w);
        v->c[j] = rm * v->cw[j]; v->k[j] = rm * v->sw[j];
    }
}

void prism_voice_release(prism_voice *v, float seconds, float rate) {
    v->rel_mul = seconds > 0.0f ? expf(-6.9077553f / (seconds * rate)) : 1.0f;
}

/* ── MESURES §468 ────────────────────────────────────────────────────────── */

void prism_voice_layers(prism_voice *v, float attack, float table, float noise) {
    v->attack = attack < 0.0f ? 0.0f : attack > 2.0f ? 2.0f : attack;
    v->tb_level = table < 0.0f ? 0.0f : table > 2.0f ? 2.0f : table;
    v->nz_level = noise < 0.0f ? 0.0f : noise > 2.0f ? 2.0f : noise;
    /* off: faded over the next sub-block, then not rendered (render) — cut at once, it clicked (§470) */
}

void prism_voice_table_scan(prism_voice *v, float pos, float speed, float loop) {
    v->tb_pos = pos < 0.0f ? 0.0f : pos > 1.0f ? 1.0f : pos;
    v->tb_speed = speed < -4.0f ? -4.0f : speed > 4.0f ? 4.0f : speed;
    v->tb_loop = loop < 0.0f ? 0.0f : loop > 1.0f ? 1.0f : loop;
}

void prism_voice_noise_shape(prism_voice *v, float color, float hold) {
    v->nz_color = color < -1.0f ? -1.0f : color > 1.0f ? 1.0f : color;
    v->nz_hold = hold < 0.0f ? 0.0f : hold > 1.0f ? 1.0f : hold;
}

void prism_voice_gate(prism_voice *v, int held) {
    v->gate = held ? 1 : 0;
    if (!held) v->tb_held = 0;
}

/* Every ringing mode's frequency again (stretch, morph, bend), its decay a sample kept. */
static void retune(prism_voice *v) {
    if (!v->sounding || v->rate <= 0.0f) return;
    const float nyq = 0.45f * v->rate;
    for (int j = 0; j < v->n; j++) {
        if (v->t60[j] <= 0.0f) continue;
        float f, t60;
        glide(v->fa[j], v->fb[j], v->ta[j], v->tb[j], v->glides ? v->morph : 0.0f, &f, &t60);
        f = stretched(v, f) * v->bend_r;
        if (f <= 0.0f || f >= nyq) continue;
        const float rm = sqrtf(v->c[j] * v->c[j] + v->k[j] * v->k[j]);
        const float w = 6.2831853f * f / v->rate;
        v->cw[j] = cosf(w); v->sw[j] = sinf(w);
        v->c[j] = rm * v->cw[j]; v->k[j] = rm * v->sw[j];
    }
}

void prism_voice_stretch(prism_voice *v, float stretch) {
    stretch = stretch < -1.0f ? -1.0f : stretch > 1.0f ? 1.0f : stretch;
    const float e = exp2f(0.5f * stretch);
    if (e == v->stretch_e) return;
    v->stretch_e = e;
    retune(v);
}

void prism_voice_bright(prism_voice *v, float bright) {
    bright = bright < -1.0f ? -1.0f : bright > 1.0f ? 1.0f : bright;
    if (bright == v->bright) return;
    v->bright = bright;
    if (!v->sounding) return;
    for (int j = 0; j < v->n; j++) {
        if (v->t60[j] <= 0.0f) continue;
        float f, t60;
        glide(v->fa[j], v->fb[j], v->ta[j], v->tb[j], v->glides ? v->morph : 0.0f, &f, &t60);
        const float g = bright_gain(v, f), m = g / v->btilt[j];
        v->s[j] *= m; v->q[j] *= m; v->amp[j] *= m; v->rub[j] *= m;
        v->btilt[j] = g;
    }
}

void prism_voice_profile(prism_voice *v, int profile) {
    if (profile < 0) profile = 0;
    const int n = (profile + 3) & ~3;
    if (n >= v->n) return;
    for (int j = profile; j < v->n; j++) {
        v->s[j] = v->q[j] = v->c[j] = v->k[j] = v->t60[j] = v->rub[j] = v->amp[j] = 0.0f;
    }
    v->n = n;
}

/* ── the wavetable's reading ── */

/* The frame index (0..K-1, fractional) at time T after the strike; beyond the last, the last. */
static float tb_index(const prism_table *t, float T) {
    const int K = t->frames;
    if (K < 2 || T <= t->times[0]) return 0.0f;
    if (T >= t->times[K - 1]) return (float)(K - 1);
    int k = 0;
    while (k < K - 2 && T >= t->times[k + 1]) k++;
    return (float)k + (T - t->times[k]) / (t->times[k + 1] - t->times[k]);
}
static float tb_time(const prism_table *t, float p) {
    const int K = t->frames;
    if (K < 2 || p <= 0.0f) return t->times[0];
    if (p >= (float)(K - 1)) return t->times[K - 1];
    const int k = (int)p;
    return t->times[k] + (p - (float)k) * (t->times[k + 1] - t->times[k]);
}
/* The two frames, the weight of the second, and the gain, at time T: past the last frame, its decay carried on
 * (the slope of the last two, in dB) — a freed table dies as the object did. */
static void tb_at(const prism_table *t, float T, int *ka, int *kb, float *u, float *g) {
    const int K = t->frames;
    if (K < 2) { *ka = *kb = 0; *u = 0.0f; *g = t->gains[0]; return; }
    if (T > t->times[K - 1]) {
        const float ga = t->gains[K - 2] > 1e-12f ? t->gains[K - 2] : 1e-12f, gb = t->gains[K - 1];
        const float slope = logf((gb > 1e-12f ? gb : 1e-12f) / ga) / (t->times[K - 1] - t->times[K - 2]);
        *ka = *kb = K - 1; *u = 0.0f;
        *g = gb * expf((slope < 0.0f ? slope : -1.0f) * (T - t->times[K - 1]));
        return;
    }
    const float p = tb_index(t, T);
    int k = (int)p;
    if (k > K - 2) k = K - 2;
    *ka = k; *kb = k + 1; *u = p - (float)k;
    const float g1 = t->gains[k] > 1e-12f ? t->gains[k] : 1e-12f, g2 = t->gains[k + 1] > 1e-12f ? t->gains[k + 1] : 1e-12f;
    *g = g1 * powf(g2 / g1, *u);                             /* geometric: the frames decay in dB */
}

/* The table's time after `len` frames: frozen, free, or turning back and forth in its window. */
static void tb_advance(prism_voice *v, int len) {
    const prism_table *t = v->wt;
    const float K1 = (float)(t->frames - 1);
    const float pa = v->tb_pos * K1;
    const float Ta = pa <= 0.0f ? 0.0f : tb_time(t, pa);
    if (v->tb_T < 0.0f) v->tb_T = Ta;                          /* the first render: where pos says */
    const float dt = (float)len / v->rate / (v->decay > 0.0f ? v->decay : 1.0f);
    if (!v->tb_held) { v->tb_T += dt; return; }                /* let go: forward, its own decay */
    if (v->tb_speed == 0.0f) { v->tb_T = Ta; return; }         /* frozen: pos is the moment */
    if (v->tb_loop <= 0.0f) {
        v->tb_T += dt * v->tb_speed;
        if (v->tb_T < 0.0f) v->tb_T = 0.0f;
        return;
    }
    float pb = pa + v->tb_loop * K1;
    if (pb > K1) pb = K1;
    const float Tb = tb_time(t, pb);
    if (Tb <= Ta) { v->tb_T = Ta; return; }
    float T = v->tb_T + dt * v->tb_speed * v->tb_dir;
    if (T < Ta || T > Tb) {                                    /* the window moved, or its edge reached: turn */
        if (T > Tb) { T = Tb - (T - Tb); v->tb_dir = -v->tb_dir; }
        if (T < Ta) { T = Ta + (Ta - T); v->tb_dir = -v->tb_dir; }
        if (T < Ta) T = Ta; if (T > Tb) T = Tb;
    }
    v->tb_T = T;
}

/* One pair of frames of the table at one level, added to dst: each frame's weight ramps from its first to its last
 * value over the sub-block; the phase in cycles (0..1), so that a change of level keeps it. */
static void tb_pair(const prism_table *t, int lvl, int ka, int kb, float phn, float incn,
                    float ca, float cb, float ca1, float cb1, float *dst, int len) {
    const int L = t->len0 >> lvl, mask = L - 1;
    const int16_t *A = t->level[lvl] + (size_t)ka * L, *B = t->level[lvl] + (size_t)kb * L;
    const float da = (ca1 - ca) / (float)len, db = (cb1 - cb) / (float)len, inc = incn * (float)L;
    float ph = phn * (float)L;
    for (int n = 0; n < len; n++) {
        const int i = (int)ph & mask, i1 = (i + 1) & mask;
        const float fr = ph - floorf(ph);
        const float a = (float)A[i] + fr * (float)(A[i1] - A[i]);
        const float b = (float)B[i] + fr * (float)(B[i1] - B[i]);
        dst[n] += ca * a + cb * b;
        ca += da; cb += db;
        ph += inc;
        if (ph >= (float)L) ph -= (float)L;
    }
}

int prism_voice_render(prism_voice *v, float *out, int frames) {
    if (!v->sounding) return 0;
    const int env_moves = v->rel_mul < 1.0f;
    const int buzzes = v->buzz_g > 0.0f && v->buzz_ref > 1e-9f && v->n > 0;
    const int rubs = (v->press > 0.0f || v->press_now > 1e-5f) && v->n > 0;
    const int layered = v->wt || v->nz;                    /* §468: the table and the noise, a sub-block at a time */
    float tmp[64];                                     /* a release: the block in pieces, the envelope on each */
    float body[64];                                    /* the rattle: the first four slots' motion */
    float rub[64];                                     /* the pressure: its noise, a sample each */
    int done = 0;
    float energy = 0.0f;
    while (done < frames) {
        const int len = (env_moves || buzzes || rubs || layered) ? (frames - done < 64 ? frames - done : 64) : frames;
        if (env_moves) memset(tmp, 0, sizeof(float) * (size_t)len);
        float *dst = env_moves ? tmp : out + done;
        if (rubs) {                                      /* the pressure smoothed (~7 ms), times a white noise */
            float pn = v->press_now;
            const float target = v->press, g = v->press_gain;
            uint32_t r = v->press_rng;
            for (int n = 0; n < len; n++) {
                pn += 0.003f * (target - pn);
                r ^= r << 13; r ^= r >> 17; r ^= r << 5;
                rub[n] = pn * g * ((float)(int32_t)r * 4.6566e-10f);
            }
            v->press_now = pn < 1e-6f && target == 0.0f ? 0.0f : pn;
            v->press_rng = r;
        }
        for (int i = 0; i < v->n; i += 4) {
            float s0 = v->s[i], s1 = v->s[i + 1], s2 = v->s[i + 2], s3 = v->s[i + 3];
            float q0 = v->q[i], q1 = v->q[i + 1], q2 = v->q[i + 2], q3 = v->q[i + 3];
            const float c0 = v->c[i], c1 = v->c[i + 1], c2 = v->c[i + 2], c3 = v->c[i + 3];
            const float k0 = v->k[i], k1 = v->k[i + 1], k2 = v->k[i + 2], k3 = v->k[i + 3];
            if (rubs) {                                  /* the turn, then what the pressure feeds each mode */
                const float e0 = v->rub[i], e1 = v->rub[i + 1], e2 = v->rub[i + 2], e3 = v->rub[i + 3];
                float *bd = (buzzes && i == 0) ? body : 0;
                for (int n = 0; n < len; n++) {
                    const float y = (s0 + s1) + (s2 + s3);
                    if (bd) bd[n] = y;
                    dst[n] += y;
                    const float w = rub[n];
                    float t;
                    t = c0 * s0 - k0 * q0; q0 = k0 * s0 + c0 * q0; s0 = t + e0 * w;
                    t = c1 * s1 - k1 * q1; q1 = k1 * s1 + c1 * q1; s1 = t + e1 * w;
                    t = c2 * s2 - k2 * q2; q2 = k2 * s2 + c2 * q2; s2 = t + e2 * w;
                    t = c3 * s3 - k3 * q3; q3 = k3 * s3 + c3 * q3; s3 = t + e3 * w;
                }
            } else
            if (buzzes && i == 0) {                      /* the same turn, its sum kept for the rattle */
                for (int n = 0; n < len; n++) {
                    const float y = (s0 + s1) + (s2 + s3);
                    body[n] = y; dst[n] += y;
                    float t;
                    t = c0 * s0 - k0 * q0; q0 = k0 * s0 + c0 * q0; s0 = t;
                    t = c1 * s1 - k1 * q1; q1 = k1 * s1 + c1 * q1; s1 = t;
                    t = c2 * s2 - k2 * q2; q2 = k2 * s2 + c2 * q2; s2 = t;
                    t = c3 * s3 - k3 * q3; q3 = k3 * s3 + c3 * q3; s3 = t;
                }
            } else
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
        /* the attack residual, read at the model's rate (linear interpolation); a morph adds B's */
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
        if (v->res2 && v->pos2 < (float)(v->res2_frames - 1)) {
            const float last = (float)(v->res2_frames - 1);
            const float a = v->res_a, wx = v->res_wx, wl = v->res_wl;
            float lp = v->res2_lp;
            for (int n = 0; n < len && v->pos2 < last; n++) {
                const int ip = (int)v->pos2;
                const float fr = v->pos2 - (float)ip;
                const float x = ((float)v->res2[ip] + fr * (float)(v->res2[ip + 1] - v->res2[ip])) * v->res2_scale;
                lp += a * (x - lp);
                dst[n] += wx * x + wl * lp;
                v->pos2 += v->step2;
            }
            v->res2_lp = lp;
        }
        if (v->wt) {                                     /* §468: the wavetable — two frames crossfaded, one cycle a frame */
            const prism_table *t = v->wt;
            int ka0, kb0, ka1, kb1; float u0, g0, u1, g1;
            if (v->tb_T < 0.0f) tb_advance(v, 0);
            tb_at(t, v->tb_T, &ka0, &kb0, &u0, &g0);
            tb_advance(v, len);
            tb_at(t, v->tb_T, &ka1, &kb1, &u1, &g1);
            const float fplay = t->f0 * v->tb_ratio * v->bend_r;
            int lvl = 0;                                    /* the level whose harmonics stay under 0.45 of the rate */
            while (lvl < t->levels - 1 && (float)(t->harmonics >> lvl) * fplay >= 0.45f * v->rate) lvl++;
            const float sc = v->tb_gain * v->tb_level / 32767.0f;
            /* where the last sub-block ended — its table, pair, level and weights: each sub-block starts there
             * (§470: the level, a dial, a strike, a frame crossed, all moved the table by a step) */
            const prism_table *t0 = t;
            int lvl0 = lvl;
            float ca0 = (1.0f - u0) * g0 * sc, cb0 = u0 * g0 * sc;
            if (v->tb_lvl >= 0) {
                t0 = v->tb_t0; ka0 = v->tb_ka; kb0 = v->tb_kb; lvl0 = v->tb_lvl; ca0 = v->tb_ca; cb0 = v->tb_cb;
            }
            const float ea = (1.0f - u1) * g1 * sc, eb = u1 * g1 * sc;
            const float incn = fplay / v->rate;             /* the phase in cycles: the same whatever the level */
            if (incn < 0.5f) {                              /* above the rate's half, nothing to play */
                if (t0 == t && ka0 == ka1 && kb0 == kb1 && lvl0 == lvl) {
                    tb_pair(t, lvl, ka1, kb1, v->tb_phase, incn, ca0, cb0, ea, eb, dst, len);
                } else {                                    /* the old one fades out as the new one fades in */
                    tb_pair(t0, lvl0, ka0, kb0, v->tb_phase, incn, ca0, cb0, 0.0f, 0.0f, dst, len);
                    tb_pair(t, lvl, ka1, kb1, v->tb_phase, incn, 0.0f, 0.0f, ea, eb, dst, len);
                }
            }
            v->tb_t0 = t; v->tb_ka = (int16_t)ka1; v->tb_kb = (int16_t)kb1; v->tb_lvl = (int8_t)lvl;
            v->tb_ca = incn < 0.5f ? ea : 0.0f; v->tb_cb = incn < 0.5f ? eb : 0.0f;
            float ph = v->tb_phase + incn * (float)len;
            v->tb_phase = ph - floorf(ph);
            if (v->tb_level == 0.0f
                || (g1 * v->tb_gain * v->tb_level < 1e-6f && (!v->tb_held || (v->tb_speed > 0.0f && v->tb_loop <= 0.0f)))) {
                v->wt = 0;                                  /* faded, and nothing will bring it back: done */
                v->tb_lvl = -1;
            }
        }
        if (v->nz) {                                     /* §468: the noise, a band filter a band on one white noise */
            const prism_noise *z = v->nz;
            const float hold = v->gate ? v->nz_hold : 0.0f;
            const float slow = 1.0f / (1.0f - 0.999f * hold);
            float wn[64];
            uint32_t r = v->nz_rng;
            for (int n = 0; n < len; n++) { r ^= r << 13; r ^= r >> 17; r ^= r << 5; wn[n] = (float)(int32_t)r * 4.6566e-10f; }
            v->nz_rng = r;
            float live = 0.0f;
            for (int b = 0; b < z->bands; b++) {
                const float fc = z->band[3 * b], gb = z->band[3 * b + 1], t60 = z->band[3 * b + 2];
                const float e0 = v->nz_env[b];
                const float e1 = t60 > 0.0f ? e0 * expf(-6.9077553f * (float)len / (t60 * v->decay * slow * v->rate)) : 0.0f;
                v->nz_env[b] = e1 < 1e-7f ? 0.0f : e1;
                live += e1;
                if (e0 == 0.0f) continue;
                const float tilt = v->nz_color != 0.0f ? powf(fc / 1000.0f, v->nz_color) : 1.0f;
                const float k = gb * tilt * v->nz_gain;       /* its level ramps from the last sub-block's (§470) */
                float g = e0 * k * v->nz_lv;
                const float dg = (e1 * k * v->nz_level - g) / (float)len;
                const float f = v->nz_f[b], q = 1.0f / 1.4f;
                float lp = v->nz_lp[b], bp = v->nz_bp[b];
                for (int n = 0; n < len; n++) {
                    const float hp = wn[n] - lp - q * bp;
                    bp += f * hp; lp += f * bp;
                    dst[n] += bp * g;
                    g += dg;
                }
                if (fabsf(lp) + fabsf(bp) < 1e-12f) lp = bp = 0.0f;
                v->nz_lp[b] = lp; v->nz_bp[b] = bp;
            }
            if (live == 0.0f || v->nz_level == 0.0f) v->nz = 0;
            v->nz_lv = v->nz_level;
        }
        if (buzzes) {                                    /* the contact past the gap rings the loose part */
            /* the speed as a share of the loud motion's, whatever the object's pitch: ÷ its first slot's angle a sample */
            const float w0 = v->sw[0] > 1e-3f ? v->sw[0] : 1e-3f;
            const float th = (1.0f - 0.95f * v->buzz_amt) * v->buzz_ref, g = BUZZ_GAIN * v->buzz_g * v->buzz_gain * v->buzz_level / ((v->buzz_ref > 1e-9f ? v->buzz_ref : 1e-9f) * w0);
            const float jit = v->buzz_jit;
            const float hmax = 2.0f * BUZZ_GAIN * v->buzz_g * v->buzz_gain * v->buzz_level;
            /* the ceiling: half the level at its rattle level 1, the level itself at 2 and over */
            const float ceil_ = 0.5f * v->buzz_level * (v->buzz_gain < 2.0f ? v->buzz_gain : 2.0f);
            const float inv_ceil = ceil_ > 1e-6f ? 1.0f / ceil_ : 1e6f;
            const int both = v->buzz_sides;
            float s0 = v->buzz_s[0], s1 = v->buzz_s[1], s2 = v->buzz_s[2];
            float q0 = v->buzz_q[0], q1 = v->buzz_q[1], q2 = v->buzz_q[2];
            const float c0 = v->buzz_c[0], c1 = v->buzz_c[1], c2 = v->buzz_c[2];
            const float k0 = v->buzz_k[0], k1 = v->buzz_k[1], k2 = v->buzz_k[2];
            uint32_t r = v->buzz_rng;
            float prev = v->buzz_prev;
            float ex = v->buzz_ex;
            const float ex_a = 1.0f - expf(-6.2831853f * 2500.0f / v->rate);
            for (int n = 0; n < len; n++) {
                const float b = body[n];
                float f = 0.0f;
                float hit = 0.0f;
                if (b > th && prev <= th) hit = b - prev;                  /* it reaches the part: as hard as it moves */
                else if (both && b < -th && prev >= -th) hit = prev - b;   /* … or, both sides, on the way back */
                if (hit > 0.0f) {
                    r ^= r << 13; r ^= r >> 17; r ^= r << 5;
                    /* a hit's speed as a share of the loud motion's, at most twice it: the upper modes move the body
                     * far faster than its first slot does, and many modes made a hit a hundred times too strong (§470) */
                    float h = hit * g;
                    h = h > hmax ? hmax : h;
                    f = h * (1.0f + jit * ((float)(int32_t)r * 4.6566e-10f));
                }
                prev = b;
                /* a contact lasts a while: the hit through a one-pole of ~2.5 kHz, never a one-sample step (§470) */
                ex += ex_a * (f - ex);
                f = ex;
                {   /* never louder than its ceiling: the hits pile up in what rings, a soft bend under it (§470) */
                    /* the sine side of what rings: a hit starts it from 0, where the cosine side jumped */
                    const float y = q0 + 0.8f * q1 + 0.6f * q2;
                    dst[n] += y / (1.0f + fabsf(y) * inv_ceil);
                }
                float t;
                t = c0 * s0 - k0 * q0; q0 = k0 * s0 + c0 * q0; s0 = t + f;
                t = c1 * s1 - k1 * q1; q1 = k1 * s1 + c1 * q1; s1 = t + f;
                t = c2 * s2 - k2 * q2; q2 = k2 * s2 + c2 * q2; s2 = t + f;
            }
            if (fabsf(s0) + fabsf(q0) + fabsf(s1) + fabsf(q1) + fabsf(s2) + fabsf(q2) < 1e-10f) s0 = q0 = s1 = q1 = s2 = q2 = 0.0f;
            v->buzz_s[0] = s0; v->buzz_s[1] = s1; v->buzz_s[2] = s2;
            v->buzz_q[0] = q0; v->buzz_q[1] = q1; v->buzz_q[2] = q2;
            v->buzz_rng = r;
            v->buzz_prev = prev;
            v->buzz_ex = fabsf(ex) < 1e-12f ? 0.0f : ex;
        }
        if (env_moves) {
            float env = v->env;
            for (int n = 0; n < len; n++) { env *= v->rel_mul; out[done + n] += tmp[n] * env; }
            v->env = env;
        }
        done += len;
    }
    const int residual_left = (v->res && v->pos < (float)(v->res_frames - 1))
                           || (v->res2 && v->pos2 < (float)(v->res2_frames - 1));
    if ((energy < 1e-6f && !residual_left && !rubs && !v->wt && !v->nz) || v->env < 1e-5f) {
        v->sounding = 0;                                 /* its modes kept: a pressure on the held note wakes them */
        v->press_now = 0.0f;
    }
    return v->sounding;
}
