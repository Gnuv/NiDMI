/* cuecast.c — the portable core of Cuecast, version 1. See cuecast.h and CUECAST_SPEC.md. */
#include "cuecast.h"
#include <math.h>
#include <string.h>

/* Behaviour constants (CUECAST_SPEC.md §5, §6, §8). */
#define LOCK_BUCKETS      4          /* locked after 4 seconds heard */
#define SILENT_US         2000000    /* 2 s without a beacon: holdover */
#define OTHER_MASTER_US   3000000    /* another session is adopted after 3 s of silence */
#define REJECT_US         300.0      /* a second more than this above the line is dropped */
#define STEP_US           1000       /* a second this far from the line... */
#define STEP_SECONDS      3          /* ...three times in a row, on the same side: a step */
#define TAP_TOLERANCE_US  50000      /* a late tactus beat, without an estimate of the beat */

/* ── Wire ───────────────────────────────────────────────────────────────────── */

static uint16_t rd16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static int64_t rd64(const uint8_t* p) { return (int64_t)((uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32)); }
static float rdf(const uint8_t* p) { uint32_t u = rd32(p); float f; memcpy(&f, &u, 4); return f; }

static void wr16(uint8_t* p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void wr32(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static void wr64(uint8_t* p, int64_t v) { wr32(p, (uint32_t)(uint64_t)v); wr32(p + 4, (uint32_t)((uint64_t)v >> 32)); }
static void wrf(uint8_t* p, float f) { uint32_t u; memcpy(&u, &f, 4); wr32(p, u); }

int cuecast_decode(const uint8_t* b, size_t len, cuecast_beacon* o) {
    if (len < CUECAST_SIZE) return -1;
    if (memcmp(b, "CUEC", 4) != 0) return -2;
    if (b[4] != CUECAST_VERSION) return -3;
    o->flags = b[5];
    o->lead_us = (uint32_t)rd16(b + 6) * 16u;
    o->session = rd32(b + 8);
    o->generation = rd16(b + 12);
    o->priority = b[14];
    o->group = b[15];
    o->seq = rd32(b + 16);
    o->master_us = rd64(b + 20);
    o->anchor_us = rd64(b + 28);
    o->beat_us = rdf(b + 36);
    o->num = b[40]; o->den = b[41]; o->list = b[42]; o->beat = b[43];
    o->cue = rd32(b + 44);
    o->cue_us = rd64(b + 48);
    o->next_us = rd64(b + 56);
    o->next_beat_us = rdf(b + 64);
    o->next_num = b[68]; o->next_den = b[69];
    o->bar = rd16(b + 70);
    o->next_cue = rd32(b + 72);
    o->form_seq = rd32(b + 76);
    return 0;
}

void cuecast_encode(const cuecast_beacon* s, uint8_t b[CUECAST_SIZE]) {
    memset(b, 0, CUECAST_SIZE);
    memcpy(b, "CUEC", 4);
    b[4] = CUECAST_VERSION;
    b[5] = s->flags;
    wr16(b + 6, (uint16_t)(s->lead_us / 16u > 0xffff ? 0xffff : s->lead_us / 16u));
    wr32(b + 8, s->session);
    wr16(b + 12, s->generation);
    b[14] = s->priority; b[15] = s->group;
    wr32(b + 16, s->seq);
    wr64(b + 20, s->master_us);
    wr64(b + 28, s->anchor_us);
    wrf(b + 36, s->beat_us);
    b[40] = s->num; b[41] = s->den; b[42] = s->list; b[43] = s->beat;
    wr32(b + 44, s->cue);
    wr64(b + 48, s->cue_us);
    wr64(b + 56, s->next_us);
    wrf(b + 64, s->next_beat_us);
    b[68] = s->next_num; b[69] = s->next_den;
    wr16(b + 70, s->bar);
    wr32(b + 72, s->next_cue);
    wr32(b + 76, s->form_seq);
}

/* ── Follower ───────────────────────────────────────────────────────────────── */

static int64_t floor_div(int64_t a, int64_t b) { int64_t q = a / b; return (a % b != 0 && ((a < 0) != (b < 0))) ? q - 1 : q; }

void cuecast_init(cuecast_follower* f, const cuecast_config* cfg) {
    memset(f, 0, sizeof *f);
    if (cfg) f->cfg = *cfg;
    f->cur_sec = INT64_MIN;
}

static void reset_estimator(cuecast_follower* f) {
    f->n_buckets = 0; f->first_bucket = 0;
    f->cur_sec = INT64_MIN; f->cur_count = 0;
    f->valid = 0; f->ever_locked = 0; f->ppm = 0.0; f->residual_us = 0.0; f->step_count = 0;
}

static cuecast_bucket_* bucket_at(cuecast_follower* f, int i) {
    return &f->buckets[(f->first_bucket + i) % CUECAST_BUCKETS];
}

static void push_bucket(cuecast_follower* f, int64_t t, int64_t off) {
    if (f->n_buckets < CUECAST_BUCKETS) {
        f->buckets[(f->first_bucket + f->n_buckets) % CUECAST_BUCKETS] = (cuecast_bucket_){ t, off };
        f->n_buckets++;
    } else {
        f->buckets[f->first_bucket] = (cuecast_bucket_){ t, off };
        f->first_bucket = (f->first_bucket + 1) % CUECAST_BUCKETS;
    }
}

static int64_t line_offset(const cuecast_follower* f, int64_t t) {
    return f->a + (int64_t)llround(f->ppm * (double)(t - f->tref) / 1e6);
}

/* A line through the seconds' minima; the seconds above it dropped and the line fitted again: only
 * the lower envelope tells the path's true delay. Fewer than LOCK_BUCKETS: the slope is kept. */
static void fit(cuecast_follower* f) {
    const int n = f->n_buckets;
    if (n == 0) return;
    const int64_t tref = bucket_at(f, n - 1)->t, oref = bucket_at(f, n - 1)->off;
    int keep[CUECAST_BUCKETS];
    for (int i = 0; i < n; i++) keep[i] = 1;
    double ppm = f->ppm, a = 0.0;
    for (int pass = 0; pass < 2; pass++) {
        double sx = 0, sy = 0, sxx = 0, sxy = 0; int k = 0;
        for (int i = 0; i < n; i++) if (keep[i]) {
            const double x = (double)(bucket_at(f, i)->t - tref) / 1e6, y = (double)(bucket_at(f, i)->off - oref);
            sx += x; sy += y; sxx += x * x; sxy += x * y; k++;
        }
        if (k == 0) return;
        const double den = k * sxx - sx * sx;
        if (k >= LOCK_BUCKETS && den > 1e-9) { ppm = (k * sxy - sx * sy) / den; a = (sy - ppm * sx) / k; }
        else a = (sy - ppm * sx) / k;
        if (pass == 1) {
            double ss = 0; int m = 0;
            for (int i = 0; i < n; i++) if (keep[i]) {
                const double x = (double)(bucket_at(f, i)->t - tref) / 1e6;
                const double r = (double)(bucket_at(f, i)->off - oref) - (a + ppm * x);
                ss += r * r; m++;
            }
            f->residual_us = m ? sqrt(ss / m) : 0.0;
            break;
        }
        for (int i = 0; i < n; i++) {
            const double x = (double)(bucket_at(f, i)->t - tref) / 1e6;
            const double r = (double)(bucket_at(f, i)->off - oref) - (a + ppm * x);
            if (r > REJECT_US) keep[i] = 0;
        }
    }
    f->valid = 1; f->tref = tref; f->a = oref + (int64_t)llround(a); f->ppm = ppm;
    if (n >= LOCK_BUCKETS) f->ever_locked = 1;
}

/* A second is complete: its minimum joins the fit — or, the third time in a row it lies far on the
 * same side of the line, the fit restarts from it (a new route, another access point). */
static void close_second(cuecast_follower* f) {
    const int64_t t = f->cur_min_t, off = f->cur_min_off;
    f->spread_us = f->cur_max_off - f->cur_min_off;
    if (f->valid && f->n_buckets >= LOCK_BUCKETS) {
        const int64_t r = off - line_offset(f, t);
        const int side = r > STEP_US ? 1 : r < -STEP_US ? -1 : 0;
        if (side && (f->step_count == 0 || (f->step_count > 0) == (side > 0))) f->step_count += side;
        else f->step_count = side;
        if (f->step_count >= STEP_SECONDS || f->step_count <= -STEP_SECONDS) {
            const double ppm = f->ppm;
            f->n_buckets = 0; f->first_bucket = 0; f->step_count = 0;
            f->ppm = ppm;
        }
    }
    push_bucket(f, t, off);
    fit(f);
}

static void sample(cuecast_follower* f, int64_t local, int64_t master) {
    const int64_t off = local - master;
    const int64_t sec = floor_div(local, 1000000);
    if (sec != f->cur_sec) {
        if (f->cur_count) close_second(f);
        f->cur_sec = sec; f->cur_count = 0;
    }
    if (!f->cur_count || off < f->cur_min_off) { f->cur_min_off = off; f->cur_min_t = local; }
    if (!f->cur_count || off > f->cur_max_off) f->cur_max_off = off;
    f->cur_count++;
}

static void adopt(cuecast_follower* f, const cuecast_beacon* b, int new_session) {
    if (new_session) {
        reset_estimator(f);
        f->has_beacon = 0; f->last_seq = 0; f->received = 0; f->lost = 0;
    }
    f->has_master = 1;
    f->session = b->session; f->generation = b->generation; f->priority = b->priority;
}

int cuecast_receive(cuecast_follower* f, const uint8_t* buf, size_t len, int64_t local) {
    cuecast_beacon b;
    const int r = cuecast_decode(buf, len, &b);
    if (r < 0) return r;
    if (b.group != f->cfg.group || b.session == 0) return 0;

    const int silent = !f->has_master || local - f->last_local > OTHER_MASTER_US;
    int new_master = 0;
    if (!f->has_master) { adopt(f, &b, 1); new_master = 1; }
    else if (b.session != f->session) {
        if (!silent) return 0;                         /* a second master: ignored while ours speaks */
        adopt(f, &b, 1); new_master = 1;
    } else {
        const int16_t d = (int16_t)(uint16_t)(b.generation - f->generation);
        if (d > 0 || (d == 0 && b.priority < f->priority)) { adopt(f, &b, 0); new_master = 1; }
        else if (d == 0 && b.priority == f->priority) { /* our master */ }
        else if (silent) { adopt(f, &b, 0); new_master = 1; }
        else return 0;                                  /* an older generation, or a backup that has not yielded */
    }
    f->last_local = local;
    f->lead_us = b.lead_us;
    sample(f, local, b.master_us);

    if (b.list == f->cfg.list) {
        f->received++;
        const int32_t ds = (int32_t)(b.seq - f->last_seq);
        if (f->has_beacon && !new_master && ds > 1 && ds < 10000) f->lost += (uint32_t)(ds - 1);
        if (!f->has_beacon || new_master || ds > 0) { f->grid = b; f->last_seq = b.seq; }
        if (!f->has_beacon || new_master || (int32_t)(b.form_seq - f->form.form_seq) >= 0) f->form = b;
        f->has_beacon = 1;
    }
    return 1;
}

cuecast_state cuecast_state_at(const cuecast_follower* f, int64_t local) {
    if (!f->has_master) return CUECAST_NONE;
    if (local - f->last_local > SILENT_US) return f->ever_locked ? CUECAST_HOLDOVER : CUECAST_LOCKING;
    return (f->valid && f->n_buckets >= LOCK_BUCKETS) ? CUECAST_LOCKED : CUECAST_LOCKING;
}

static int64_t offset_at(const cuecast_follower* f, int64_t local) {
    if (f->valid) return line_offset(f, local);
    if (f->cur_count) return f->cur_min_off;       /* the first second: its minimum so far */
    return 0;
}

int64_t cuecast_master_time(const cuecast_follower* f, int64_t local) {
    if (!f->has_master) return local;
    return local - offset_at(f, local) + (int64_t)f->lead_us + f->cfg.correction_us;
}

int64_t cuecast_local_time(const cuecast_follower* f, int64_t master) {
    if (!f->has_master) return master;
    const int64_t shift = (int64_t)f->lead_us + f->cfg.correction_us;
    int64_t l = master - shift + offset_at(f, master);
    for (int i = 0; i < 2; i++) l = master - shift + offset_at(f, l);   /* the offset moves by ppm: two turns */
    return l;
}

void cuecast_stats_get(const cuecast_follower* f, cuecast_stats* o) {
    o->drift_ppm = f->ppm; o->residual_us = f->residual_us; o->spread_us = f->spread_us;
    o->session = f->session; o->received = f->received; o->lost = f->lost;
    o->generation = f->generation; o->priority = f->priority; o->seconds = f->n_buckets;
}

/* ── Grid ───────────────────────────────────────────────────────────────────── */

typedef struct {
    int64_t anchor; int32_t bar; int beat; double beat_us; int num, den, tactus;
} grid_;

static int grid_ok(double beat_us, int num) { return beat_us > 0.0 && num > 0; }

/* The position of t in a mechanical grid: beats since the anchor, bar and beat. */
static void mech_pos(const grid_* g, int64_t t, int64_t* beat_start, int32_t* bar, int* beat, double* phase) {
    const double x = (double)(t - g->anchor) / g->beat_us;
    int64_t n = (int64_t)floor(x + 1e-6);              /* a beat's own instant, rounded, is that beat */
    int64_t start = g->anchor + (int64_t)llround((double)n * g->beat_us);
    if (start > t) { n--; start = g->anchor + (int64_t)llround((double)n * g->beat_us); }
    const int64_t idx = (int64_t)g->beat + n;
    *bar = g->bar + (int32_t)floor_div(idx, g->num);
    *beat = (int)(idx - floor_div(idx, g->num) * g->num);
    *beat_start = start;
    if (phase) { const double p = (double)(t - start) / g->beat_us; *phase = p < 0 ? 0 : p >= 1 ? 0.999999 : p; }
}

/* The grid in force at master time t (the next grid once next_us is reached). */
static int grid_at(const cuecast_follower* f, int64_t t, grid_* g) {
    if (!f->has_beacon) return 0;
    const cuecast_beacon* b = &f->grid;
    if (!(b->flags & CUECAST_GRID)) {
        /* no grid yet, one announced: it exists from its instant, bar 1 (a measured cue after silence) */
        if (!(b->flags & CUECAST_NEXT_GRID) || t < b->next_us || !grid_ok(b->next_beat_us, b->next_num)) return 0;
        g->anchor = b->next_us; g->bar = 1; g->beat = 0; g->tactus = 0;
        g->beat_us = b->next_beat_us; g->num = b->next_num; g->den = b->next_den;
        return 1;
    }
    g->anchor = b->anchor_us; g->bar = b->bar; g->beat = b->beat;
    g->beat_us = b->beat_us; g->num = b->num; g->den = b->den;
    g->tactus = (b->flags & CUECAST_TACTUS) != 0;
    if (!g->tactus && !grid_ok(g->beat_us, g->num)) return 0;
    if ((b->flags & CUECAST_NEXT_GRID) && t >= b->next_us) {
        if (!grid_ok(b->next_beat_us, b->next_num)) return 0;   /* next_beat_us 0: the grid ends there */
        int32_t bar = 1;
        if (g->tactus && !(b->flags & CUECAST_START)) bar = g->bar + 1;
        else if (!(b->flags & CUECAST_START)) {
            int64_t s; int beat;
            mech_pos(g, b->next_us, &s, &bar, &beat, NULL);
            if (beat > 0 || s < b->next_us) bar++;     /* next_us is a barline: the bar that begins there */
        }
        g->anchor = b->next_us; g->bar = bar; g->beat = 0; g->tactus = 0;
        g->beat_us = b->next_beat_us; g->num = b->next_num; g->den = b->next_den;
    }
    return 1;                                          /* a tactus: num 0 = free, beats numbered by bar */
}

static void fill_beat(cuecast_beat* o, const grid_* g, int64_t at, int32_t bar, int beat) {
    o->master_us = at; o->bar = bar; o->beat = (uint8_t)beat;
    o->num = (uint8_t)g->num; o->den = (uint8_t)g->den; o->beat_us = (float)g->beat_us;
    o->tactus = g->tactus; o->late = 0;
}

int cuecast_position(const cuecast_follower* f, int64_t t, cuecast_beat* out, double* phase) {
    grid_ g;
    if (!grid_at(f, t, &g)) return 0;
    if (g.tactus) {
        fill_beat(out, &g, g.anchor, g.bar, g.beat);
        if (phase) *phase = 0.0;
        return 1;
    }
    int64_t s; int32_t bar; int beat;
    mech_pos(&g, t, &s, &bar, &beat, phase);
    fill_beat(out, &g, s, bar, beat);
    return 1;
}

int cuecast_next_beat(const cuecast_follower* f, int64_t after, int64_t now, cuecast_beat* out) {
    grid_ g;
    if (!grid_at(f, after, &g)) {
        /* no grid until an announced one: its first beat is its anchor */
        const cuecast_beacon* b = &f->grid;
        if (!f->has_beacon || (b->flags & CUECAST_GRID) || !(b->flags & CUECAST_NEXT_GRID) || after >= b->next_us) return 0;
        if (!grid_at(f, b->next_us, &g)) return 0;
        fill_beat(out, &g, b->next_us, g.bar, g.beat);
        return 1;
    }
    if (g.tactus) {
        if (g.anchor <= after) {                        /* no press, no beat — unless a grid is announced */
            const cuecast_beacon* b = &f->grid;
            grid_ h;
            if (!(b->flags & CUECAST_NEXT_GRID) || after >= b->next_us || !grid_at(f, b->next_us, &h)) return 0;
            fill_beat(out, &h, b->next_us, h.bar, h.beat);
            return 1;
        }
        const int64_t tol = g.beat_us > 0.0 ? (int64_t)(g.beat_us / 4.0) : TAP_TOLERANCE_US;
        if (now - g.anchor > tol) return 0;             /* too late to be a beat */
        fill_beat(out, &g, g.anchor, g.bar, g.beat);
        out->late = g.anchor < now;
        return 1;
    }
    /* the beat counted from the anchor: never re-derived from its rounded instant */
    int64_t n = (int64_t)floor((double)(after - g.anchor) / g.beat_us) + 1;
    int64_t t = g.anchor + (int64_t)llround((double)n * g.beat_us);
    while (t <= after) t = g.anchor + (int64_t)llround((double)(++n) * g.beat_us);
    const cuecast_beacon* b = &f->grid;
    if ((b->flags & CUECAST_NEXT_GRID) && after < b->next_us && t >= b->next_us) {
        grid_ h;                                         /* the next grid's first beat: its anchor */
        if (!grid_at(f, b->next_us, &h)) return 0;
        fill_beat(out, &h, b->next_us, h.bar, h.beat);
        return 1;
    }
    const int64_t idx = (int64_t)g.beat + n;
    fill_beat(out, &g, t, g.bar + (int32_t)floor_div(idx, g.num), (int)(idx - floor_div(idx, g.num) * g.num));
    return 1;
}

/* ── Form ───────────────────────────────────────────────────────────────────── */

int cuecast_form_at(const cuecast_follower* f, int64_t t, cuecast_form* o) {
    if (!f->has_beacon) return 0;
    const cuecast_beacon* b = &f->form;
    memset(o, 0, sizeof *o);
    o->form_seq = b->form_seq;
    if ((b->flags & CUECAST_START) && b->next_us <= t) {      /* the scheduled start has happened */
        o->state = CUECAST_FORM_PLAYING; o->cue = b->next_cue;
        o->since_us = b->next_us; o->position_us = t - b->next_us;
        return 1;
    }
    o->cue = b->cue;
    if (b->flags & CUECAST_PLAYING) { o->state = CUECAST_FORM_PLAYING; o->since_us = b->cue_us; o->position_us = t - b->cue_us; }
    else if (b->flags & CUECAST_PAUSED) { o->state = CUECAST_FORM_PAUSED; o->position_us = b->cue_us; }
    else if (b->flags & CUECAST_STOPPED) { o->state = CUECAST_FORM_STOPPED; o->since_us = b->cue_us; }
    else o->state = CUECAST_IDLE;
    if (b->flags & CUECAST_START) { o->scheduled = 1; o->next_cue = b->next_cue; o->next_us = b->next_us; }
    return 1;
}
