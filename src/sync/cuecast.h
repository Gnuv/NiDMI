/* cuecast.h — the portable core of NiDMI Cuecast, version 1.
 *
 * NiDMI Cuecast (Cuecast, for short): broadcast the clock and the cues to every device in the room. One master broadcasts an
 * 80-byte beacon; nobody answers. Specification: CUECAST_SPEC.md (NiDMI app repository).
 *
 * This core does no I/O, reads no clock, starts no task and allocates nothing. The host receives
 * the UDP datagram its own way, stamps its arrival with its own monotonic clock (microseconds, as
 * early as it can), and hands both to cuecast_receive(). Everything else is a question asked with
 * a time: the master's time now, the next beat after T, the form at T.
 *
 * The same core runs in the NiDMI firmware, in the Pure Data external [cuecast], in the tests on a
 * computer. C99, no dependency beyond libm. Not thread-safe: one owner per follower (a host that
 * receives in one thread and asks in another puts a lock around both).
 *
 * Licence: MIT (to be confirmed with the protocol's licence). */
#ifndef CUECAST_H
#define CUECAST_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CUECAST_VERSION  1
#define CUECAST_SIZE     80
#define CUECAST_PORT     8010

enum {
    CUECAST_GRID      = 1u << 0,   /* a grid runs */
    CUECAST_NEXT_GRID = 1u << 1,   /* a new grid begins at next_us */
    CUECAST_PLAYING   = 1u << 2,   /* cue plays since cue_us */
    CUECAST_START     = 1u << 3,   /* next_cue is scheduled at next_us */
    CUECAST_BACKUP    = 1u << 4,   /* the emitter is a backup that took over */
    CUECAST_STOPPED   = 1u << 5,   /* the form is stopped since cue_us */
    CUECAST_PAUSED    = 1u << 6,   /* cue is paused at position cue_us */
    CUECAST_TACTUS    = 1u << 7,   /* the grid is beaten by hand */
};

/* Bit 7 of den and next_den: the beat is the DOTTED note value (6/8 beaten in two: num 2, den 4 | DOTTED). */
#define CUECAST_DOTTED   0x80u

/* ── The beacon ─────────────────────────────────────────────────────────────── */

typedef struct {
    uint8_t  flags;
    uint32_t lead_us;              /* a multiple of 16 on the wire */
    uint32_t session;
    uint16_t generation;
    uint8_t  priority, group;
    uint32_t seq;
    int64_t  master_us;
    int64_t  anchor_us;
    float    beat_us;
    uint8_t  num, den, list, beat;
    uint32_t cue;                  /* thousandths: 4500 = "4.5"; 0 = none */
    int64_t  cue_us;
    int64_t  next_us;
    float    next_beat_us;
    uint8_t  next_num, next_den;
    uint16_t bar;                  /* 0 = no grid */
    uint32_t next_cue;
    uint32_t form_seq;
} cuecast_beacon;

/* 0, or < 0: too short (-1), not Cuecast (-2), another version (-3). Bytes beyond 80 are ignored. */
int  cuecast_decode(const uint8_t* buf, size_t len, cuecast_beacon* out);
/* Writes exactly CUECAST_SIZE bytes. */
void cuecast_encode(const cuecast_beacon* b, uint8_t out[CUECAST_SIZE]);

/* ── The follower ───────────────────────────────────────────────────────────── */

typedef enum {
    CUECAST_NONE = 0,              /* nothing heard: master time is the local time */
    CUECAST_LOCKING,               /* fewer than 4 seconds heard */
    CUECAST_LOCKED,
    CUECAST_HOLDOVER,              /* was locked; silent for 2 s: going on along the line */
} cuecast_state;

typedef struct {
    uint8_t group;                 /* which show (default 0) */
    uint8_t list;                  /* which cue list's grid and form (default 0); the clock uses all */
    int64_t correction_us;         /* this device's constant correction (model, access point) */
} cuecast_config;

#define CUECAST_BUCKETS 32

typedef struct { int64_t t, off; } cuecast_bucket_;

/* Opaque in spirit: read it through the functions. Its size is fixed (~1 KB): the host owns it. */
typedef struct {
    cuecast_config cfg;
    /* the master followed */
    int      has_master;
    uint32_t session;
    uint16_t generation;
    uint8_t  priority;
    int64_t  last_local;           /* last accepted beacon, local time */
    uint32_t lead_us;
    /* the estimator */
    cuecast_bucket_ buckets[CUECAST_BUCKETS];
    int      n_buckets, first_bucket;
    int64_t  cur_sec, cur_min_off, cur_min_t, cur_max_off;
    uint32_t cur_count;
    int      valid, ever_locked;
    int64_t  tref, a;
    double   ppm, residual_us;
    int64_t  spread_us;
    int      step_count;
    /* the list followed: the latest beacon, and the latest form */
    int      has_beacon;
    cuecast_beacon grid;           /* latest by seq: the grid fields */
    cuecast_beacon form;           /* latest by form_seq: the form fields */
    uint32_t last_seq;
    uint32_t received, lost;
} cuecast_follower;

void cuecast_init(cuecast_follower* f, const cuecast_config* cfg);   /* cfg may be NULL: defaults */

/* A datagram arrived at local_us. Returns 1 if the beacon was taken (its master, its group), 0 if
 * it was ignored, < 0 if it is not a valid Cuecast beacon. */
int  cuecast_receive(cuecast_follower* f, const uint8_t* buf, size_t len, int64_t local_us);

cuecast_state cuecast_state_at(const cuecast_follower* f, int64_t local_us);
int64_t cuecast_master_time(const cuecast_follower* f, int64_t local_us);
int64_t cuecast_local_time(const cuecast_follower* f, int64_t master_us);

typedef struct {
    double   drift_ppm;
    double   residual_us;          /* rms of the kept seconds around the line */
    int64_t  spread_us;            /* max − min offset in the last complete second */
    uint32_t session, received, lost;
    uint16_t generation;
    uint8_t  priority;
    int      seconds;              /* buckets in the fit */
} cuecast_stats;
void cuecast_stats_get(const cuecast_follower* f, cuecast_stats* out);

/* ── The grid ───────────────────────────────────────────────────────────────── */

typedef struct {
    int64_t  master_us;            /* when the beat falls, in master time */
    int32_t  bar;                  /* from 1; ≤ 0 in a count-in */
    uint8_t  beat;                 /* within the bar, from 0 */
    uint8_t  num, den;
    float    beat_us;
    int      tactus;
    int      late;                 /* tactus: announced after it fell (still within tolerance) */
} cuecast_beat;

/* The position at master time t: 1 and *out filled (bar, beat, num, den, beat_us; master_us = the
 * beat's start), with *phase in [0, 1) within the beat. 0 without a grid. A tactus grid reports
 * the last beaten beat (phase 0): it never extrapolates. */
int cuecast_position(const cuecast_follower* f, int64_t t, cuecast_beat* out, double* phase);

/* The first beat strictly after master time `after`: 1 and *out, or 0 (no grid, or a tactus grid
 * whose next beat is not beaten yet). `now` is the master time now: a tactus beat older than the
 * tolerance (a quarter beat, 50 ms without an estimate) is not returned. A host keeps the last
 * beat it produced and asks again with it. */
int cuecast_next_beat(const cuecast_follower* f, int64_t after, int64_t now, cuecast_beat* out);

/* ── The form ───────────────────────────────────────────────────────────────── */

typedef enum {
    CUECAST_IDLE = 0,
    CUECAST_FORM_PLAYING,
    CUECAST_FORM_PAUSED,
    CUECAST_FORM_STOPPED,
} cuecast_form_state;

typedef struct {
    cuecast_form_state state;
    uint32_t cue;                  /* thousandths */
    int64_t  since_us;             /* playing or stopped: since when (master time) */
    int64_t  position_us;          /* playing: t − since; paused: the position */
    int      scheduled;            /* a start is scheduled after t */
    uint32_t next_cue;
    int64_t  next_us;
    uint32_t form_seq;
} cuecast_form;

/* The form at master time t, as the latest beacons describe it — a start scheduled before t has
 * happened, even if no beacon said so since. 0 before any beacon. */
int cuecast_form_at(const cuecast_follower* f, int64_t t, cuecast_form* out);

#ifdef __cplusplus
}
#endif
#endif
