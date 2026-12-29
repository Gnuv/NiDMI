#pragma once
/* THE SEQUENCERS A SCRIPT NAMES, WHILE THEY PLAY (PROPOSITION_SEQUENCEURS.md of the app repository): step.seq("name"),
 * drum.seq("name")... — the kinds of SequencerCore.h. What a step plays is there; here is what a run of the script needs around it. A PART OF
 * MappingEngine.cpp, included once, in the middle of its unnamed namespace: everything below runs under the scripts' lock.
 *
 * - ONE HIT RECEIVED IS ONE STEP. Behind clock() and grid() the step is CALCULATED (Evenement::step), so two cards play the same one;
 *   behind anything else the sequencer counts its hits.
 * - THE REST OF THE LINE RUNS ONCE PER NOTE. What it played is remembered, and closed as it was opened: a transposition moved
 *   meanwhile leaves nothing held. Only a line with a del() is run again for the end.
 * - EACH HAS ITS OWN 32 PLACES for the notes that wait, not the 16 the whole card shares. Full: the note is skipped and said.
 * - A TURN TAKES 16 MESSAGES, and a step may play 16 notes and close as many: what has no room left waits for the next turn.
 * - A LINE IS PREPARED WHEN IT CAN BE (MESURES §530): a clock of fixed values, one sequencer, `+ - *` by fixed values, note.out(n).
 *   Its text is not read again at each step: 360 to 610 µs a note, against 6. */

constexpr int SEQUENCERS_MAX = 8, WAITING_MAX = 32, NAME_BYTES = 47;

struct Waiting {
    enum Kind : uint8_t { Free, Open, Close, CloseLine };   // CloseLine: the line is run again, with a note-off
    Kind     kind = Free;
    uint8_t  note = 0, vel = 0, channel = 1, tag = MappingEngine::TAG_NONE;
    uint32_t due = 0, length = 0;                            // ms
};
struct Prepared {
    enum Source : uint8_t { No, Metro, Clock, Grid };
    Source  source = No;
    long    every = 0;
    uint8_t channel = 1, ops = 0;
    char    op[4];
    float   by[4];
};
struct Sequence {
    char     name[NAME_BYTES + 1] = {0};
    char     origin[12] = {0};                               // who runs it, for a print() after it
    bool     deferring = false, told = false;
    uint8_t  pipe = 0, seg = 0, channel = 1;
    Prepared line;
    const Sequencer::Kind* kind = nullptr;
    Sequencer::Data  d;
    Sequencer::Kept  kept;
    Sequencer::Walk  walk;
    uint32_t seed = 0, count = 0, last = 0;
    float    gap = 125;                                      // ms between its last two hits
    bool     hit = false;
    uint8_t  waiting = 0;                                    // how many places are taken, and when the first is due
    uint32_t due = 0;
    Waiting  place[WAITING_MAX];
};
/* The sequencers of ONE script in ONE place: found by its states, which each runner of a script has of its own. */
struct Rack {
    Rack*       next = nullptr;
    Etat*       etats = nullptr;
    int         nEtats = 0;
    const char* script = nullptr;                            // null: not looked at yet
    uint32_t    hash = 0, cue = 0;
    bool        horsLigne = false;
    uint8_t     n = 0;
    char*       texts = nullptr;                             // the settings, one text after the other
    Sequence*   seq[SEQUENCERS_MAX] = {};
};
Rack* g_racks = nullptr;
bool  g_closing = false;                                     // a script on its way out: its last note-offs only

/* The note-offs of what is gone: said by the next turn, never by who took the script away (the web server, the loop). */
struct Orphan { uint8_t note, channel, tag; bool horsLigne; };
constexpr int ORPHANS_MAX = 160;
Orphan* g_orphans = nullptr;
int     g_nOrphans = 0;
void orphan(uint8_t note, uint8_t channel, uint8_t tag, bool horsLigne) {
    if (!g_orphans && !(g_orphans = (Orphan*)psramOr(sizeof(Orphan) * ORPHANS_MAX))) return;
    if (g_nOrphans == ORPHANS_MAX) { Serial.println("[nms] trop de fins de note a la fois"); return; }
    g_orphans[g_nOrphans++] = { note, channel, tag, horsLigne };
}

template <class T> T* psramNew() { void* p = psramOr(sizeof(T)); return p ? new (p) T() : nullptr; }

/* ── the settings ── */
void settled(Sequence& q) {
    q.kept = Sequencer::keep(*q.kind, q.d.b);
    q.seed = Sequencer::seedIn(*q.kind, q.d.b, q.name, strlen(q.name));
}
void loadSettings(const Rack& r, Sequence& q) {
    static Sequencer::Data* work = nullptr;                  // a kilobyte: not on the stack of whoever arrives on a cue
    q.kind->fresh(q.d.b);
    size_t size = 0;
    const char* t = r.texts ? Sequencer::section(r.texts, strlen(r.texts), q.kind->word, q.name, strlen(q.name), size) : nullptr;
    if (t && (work || (work = psramNew<Sequencer::Data>()))) {
        const Sequencer::Error e = Sequencer::read(*q.kind, t, size, q.d, *work);
        if (e.what && e.what != Sequencer::EMPTY) Serial.printf("[nms] reglages de « %s » refuses, ligne %u\n", q.name, (unsigned)e.line);
    }
    settled(q);
}

/* The sequencer this segment names, `a` what is between its parentheses; null: it is something else. */
const Sequencer::Kind* kindIn(const String& seg, String& a) {
    for (const Sequencer::Kind& k : Sequencer::KINDS) if (verbe(seg, k.word, a)) return &k;
    return nullptr;
}

/* The line of a sequencer, prepared: `pipe` whole, the sequencer its first segment. Else left at Prepared::No. */
Prepared prepare(const String& pipe) {
    Prepared p, no;
#ifdef NMS_SEQUENCERS_REREAD
    return no;                                               // bench: every line read again, as one that cannot be prepared
#endif
    int from = 0, k = 0; bool out = false;
    while (from <= (int)pipe.length()) {
        const int to = prochainSep(pipe, from, ':');
        String seg = pipe.substring(from, to == -1 ? pipe.length() : to), a; seg.trim();
        if (k == 0) {
            p.source = verbe(seg, "metro", a) ? Prepared::Metro : verbe(seg, "clock", a) ? Prepared::Clock : verbe(seg, "grid", a) ? Prepared::Grid : Prepared::No;
            a.trim();
            if (!a.length() && p.source == Prepared::Grid) a = "1";
            if (!p.source || !estNombre(a)) return no;
            p.every = (long)a.toFloat();
        } else if (k > 1) {
            if (out) return no;
            if (verbe(seg, "note.out", a)) {
                int ch; if (!canalSeul(a, 1, ch)) return no;
                p.channel = (uint8_t)ch; out = true;
            } else if (verbe(seg, "+", a) || verbe(seg, "-", a) || verbe(seg, "*", a)) {
                a.trim();
                if (p.ops == 4 || !estNombre(a)) return no;
                p.op[p.ops] = seg[0]; p.by[p.ops++] = a.toFloat();
            } else return no;
        }
        k++;
        if (to == -1) break;
        from = to + 1;
    }
    return out ? p : no;
}

/* ── the rack: made once from the script's text ── */
void lookAt(Rack& r, const char* script, uint32_t hash) {
    r.script = script; r.hash = hash;
    const String s = nettoyer(script);
    int pi = 0, from = 0;
    while (from <= (int)s.length()) {
        const int sep = prochainSep(s, from, ';');
        const String pipe = s.substring(from, sep == -1 ? s.length() : sep);
        int at = prochainSep(pipe, 0, ':');
        String src = pipe.substring(0, at == -1 ? pipe.length() : at); src.trim();
        for (int si = 0; src.length() && at != -1 && si < 255; si++) {
            const int to = prochainSep(pipe, at + 1, ':');
            String seg = pipe.substring(at + 1, to == -1 ? pipe.length() : to), a; seg.trim();
            if (const Sequencer::Kind* kind = kindIn(seg, a)) {
                a.trim();
                const int len = (int)a.length() - 2;
                Sequence* q = nullptr;
                if (len < 1 || len > NAME_BYTES || a[0] != '"' || a.indexOf('"', 1) != len + 1)
                    Serial.printf("[nms] %s : un nom entre guillemets est attendu\n", seg.c_str());
                else if (r.n == SEQUENCERS_MAX) Serial.printf("[nms] %s : %d sequenceurs par script au plus\n", seg.c_str(), SEQUENCERS_MAX);
                else if (!(q = psramNew<Sequence>())) Serial.printf("[nms] %s : plus de memoire\n", seg.c_str());
                if (q) {
                    memcpy(q->name, a.c_str() + 1, len);
                    q->kind = kind; q->pipe = (uint8_t)pi; q->seg = (uint8_t)si;
                    q->deferring = to != -1 && pipe.indexOf("del(", to) != -1;
                    if (hash && si == 0) q->line = prepare(pipe);
                    loadSettings(r, *q);
                    r.seq[r.n++] = q;
                }
            }
            at = to;
        }
        if (src.length()) pi++;
        if (sep == -1) break;
        from = sep + 1;
    }
}

void anew(Sequence& q) { q.count = 0; q.hit = false; q.walk = Sequencer::Walk(); }

void takeDown(Rack& r, bool silent) {
    for (int i = 0; i < r.n; i++) {
        for (const Waiting& w : r.seq[i]->place)
            if (w.kind == Waiting::Close && !silent) orphan(w.note, w.channel, w.tag, r.horsLigne);
        free(r.seq[i]); r.seq[i] = nullptr;
    }
    r.n = 0; r.script = nullptr;
}
Rack* rackAt(const Etat* etats) { for (Rack* r = g_racks; r; r = r->next) if (r->etats == etats) return r; return nullptr; }

/* The sequencers of the script that runs; null when it names none. A cue that arrived since: they start from the saved settings. */
Rack* rackOf(const Contexte& c) {
    if (!c.sequencers) return nullptr;                       // every s("a.b") comes here: its text is not searched again
    Etat* etats = c.etats && c.nEtats > 0 ? c.etats : g_etats;
    Rack* r = rackAt(etats);
    uint32_t cue = 0; int64_t startUs;
    clockCueStart(cue, startUs);
    if (!r || r->script != c.script || r->hash != c.hash) {
        if (!strstr(c.script, ".seq(")) return nullptr;
        if (!r) {
            if (!(r = psramNew<Rack>())) return nullptr;
            r->etats = etats; r->next = g_racks; g_racks = r;
        } else takeDown(*r, false);
        r->nEtats = c.etats && c.nEtats > 0 ? c.nEtats : MAX_PIPELINES; r->horsLigne = c.horsLigne; r->cue = cue;
        lookAt(*r, c.script, c.hash);
    } else if (r->cue != cue) {
        r->cue = cue;
        for (int i = 0; i < r->n; i++) { loadSettings(*r, *r->seq[i]); anew(*r->seq[i]); }
    }
    return r->n ? r : nullptr;
}

/* ── the notes ── */
void look(Sequence& q) {                                     // its places changed
    q.waiting = 0;
    for (const Waiting& w : q.place) if (w.kind) { if (!q.waiting || (int32_t)(w.due - q.due) < 0) q.due = w.due; q.waiting++; }
}
Waiting* room(Sequence& q) { for (Waiting& w : q.place) if (!w.kind) return &w; return nullptr; }
void skipped(Sequence& q) {
    if (q.told) return;
    q.told = true;
    Serial.printf("[nms] « %s » : trop de notes en attente, une note est sautee\n", q.name);
}

/* Plays the note `w`: the rest of the line, and its end put aside. Its own place, if it had one, is free again by now. */
void open(const Rack& r, Sequence& q, const Waiting& w, uint32_t now, Sortie* out, int max, int& n) {
    if (q.deferring && !room(q)) { skipped(q); return; }     // nowhere for its end: not begun
    int from = n;
    if (q.line.source) {
        float v = w.note;
        for (int i = 0; i < q.line.ops; i++) v = q.line.op[i] == '+' ? v + q.line.by[i] : q.line.op[i] == '-' ? v - q.line.by[i] : v * q.line.by[i];
        Sortie s; s.canal = q.line.channel; s.a = sept(v); s.b = w.vel;
        emettre(out, max, n, s);
    } else {
        Evt e; e.type = Evt::NoteOn; e.a = w.note; e.b = w.vel; e.canal = w.channel;
        memcpy(e.origine, q.origin, sizeof e.origine);
        const int k = n < max ? rejouerDepuis(r.script, q.pipe, q.seg, w.note, e, r.etats, r.nEtats, out + n, max - n, r.horsLigne) : 0;
        if (k < 0) { skipped(q); return; }                   // no memory for its text: a note missed, none held
        n += k;
    }
    if (q.deferring) {
        if (Waiting* end = room(q)) { *end = w; end->kind = Waiting::CloseLine; end->due = now + w.length; }
        return;
    }
    for (; from < n; from++) {
        const Sortie s = out[from];
        if (s.type != Sortie::Note || !s.b) continue;
        Waiting* end = nullptr;
        for (Waiting& o : q.place) if (o.kind == Waiting::Close && o.note == s.a && o.channel == s.canal) end = &o;
        const bool again = end;                              // the same note, still open: closed first
        if (!end) end = room(q);
        if (!end || (again && n == max)) {
            for (int i = from + 1; i < n; i++) out[i - 1] = out[i];
            n--; from--; skipped(q); continue;
        }
        if (again) {
            for (int i = n++; i > from; i--) out[i] = out[i - 1];
            out[from].type = Sortie::NoteOff; out[from++].b = 0;
        }
        *end = Waiting(); end->kind = Waiting::Close; end->note = s.a; end->channel = s.canal; end->tag = w.tag; end->due = now + w.length;
    }
}

/* Room for one more note of `q` in what this turn says: itself and the end of the one it replaces, more for a line that may play a chord. */
bool roomy(const Sequence& q, int max, int n) { return !n || n + (q.line.source ? 2 : 8) <= max; }

/* A HIT: one step. The first note of a step sounds at once behind a clock. Behind a note, a button, a controller it sounds at the
 * next turn, within the millisecond: its beginning leaves by the way its end will take, not through the links that follow. */
void playStep(const Rack& r, Sequence& q, const Evt& e, uint32_t now, Sortie* out, int max, int& n) {
    float ms = e.stepMs;
    if (ms <= 0) {
        const uint32_t since = now - q.last;
        if (q.hit && since > 0 && since <= 2000) q.gap = since;   // longer: a rest, not a tempo
        ms = q.gap;
    }
    q.last = now; q.hit = true;
    const uint32_t step = e.stepGiven ? e.step : q.count++;
    Sequencer::Hit hits[Sequencer::HITS_MAX];
    const uint8_t k = q.kind->play(q.d.b, q.seed, step, q.walk, hits);
    memcpy(q.origin, e.origine, sizeof q.origin);
#ifndef NMS_BANC_HOTE
    /* Lit on its faceplate, when a page shows it: which link (« map:2 »), which of its sequencers, where. */
    if (!r.horsLigne && !memcmp(q.origin, "map:", 4)) for (uint8_t i = 0; i < r.n; i++) if (r.seq[i] == &q) Activite::noteStep((uint8_t)atoi(q.origin + 4), i, step, q.walk.at);
#endif
    for (uint8_t i = 0; i < k; i++) {
        Waiting w;
        w.kind = Waiting::Open; w.note = hits[i].note; w.vel = hits[i].vel; w.channel = e.canal ? e.canal : 1; w.tag = g_tag;
        w.length = (uint32_t)(hits[i].len * ms / Sequencer::STEP + 0.5f); if (!w.length) w.length = 1;
        w.due = now + (uint32_t)(hits[i].at * ms / Sequencer::STEP + 0.5f);
        if (e.type == Evt::Tick && !hits[i].at && roomy(q, max, n)) { open(r, q, w, now, out, max, n); continue; }
        if (Waiting* p = room(q)) *p = w; else skipped(q);
    }
    look(q);
}

/* step.seq("name") in a line that is read. */
void sequence(const Contexte* c, Evt& e, Sortie* out, int max, int& n) {
    if (!c || !c->script || g_closing || e.type == Evt::Init || e.type == Evt::NoteOff) return;
    Rack* r = rackOf(*c);
    for (int i = 0; r && i < r->n; i++)
        if (r->seq[i]->pipe == c->pipe && r->seq[i]->seg == c->seg) { playStep(*r, *r->seq[i], e, horlogeDe(c), out, max, n); return; }
}

/* s("name.setting"): false when this script has no such sequencer, the common registry takes it. */
bool turnSetting(const Contexte* c, const String& name, float value) {
    if (!c || !c->sequencers || !c->script || g_closing) return false;
    const int dot = name.lastIndexOf('.');
    if (dot < 1) return false;
    Rack* r = rackOf(*c);
    bool mine = false;
    for (int i = 0; r && i < r->n; i++) {
        Sequence& q = *r->seq[i];
        if ((int)strlen(q.name) != dot || memcmp(q.name, name.c_str(), dot)) continue;
        const char* w = name.c_str() + dot + 1;
        const int32_t v = (int32_t)arrondi(value);
        const bool known = Sequencer::turn(*q.kind, q.d.b, q.kept, w, strlen(w), v);
        if (!known && !q.told) { q.told = true; Serial.printf("[nms] « %s » n'a pas de reglage « %s »\n", q.name, w); }
        q.seed = Sequencer::seedIn(*q.kind, q.d.b, q.name, strlen(q.name));
        mine = true;
    }
    return mine;
}

/* What is due among the notes that wait, ends before beginnings. */
void turnSequencers(uint32_t now, bool horsLigne, Sortie* out, int max, int& n) {
    for (Rack* r = g_racks; r; r = r->next) {
        if (r->horsLigne != horsLigne) continue;
        for (int i = 0; i < r->n; i++) {
            Sequence& q = *r->seq[i];
            while (q.waiting && (int32_t)(now - q.due) >= 0 && roomy(q, max, n)) {
                Waiting* w = nullptr;
                for (Waiting& o : q.place)
                    if (o.kind && (int32_t)(now - o.due) >= 0 && (!w || (int32_t)(o.due - w->due) < 0 || (o.due == w->due && w->kind == Waiting::Open && o.kind != Waiting::Open))) w = &o;
                const Waiting was = *w;
                const uint8_t tag = g_tag; g_tag = was.tag;
                const int from = n;
                *w = Waiting();
                if (was.kind == Waiting::Open) open(*r, q, was, now, out, max, n);
                else if (was.kind == Waiting::Close) { Sortie s; s.type = Sortie::NoteOff; s.canal = was.channel; s.a = was.note; s.b = 0; emettre(out, max, n, s); }
                else {
                    Evt e; e.type = Evt::NoteOff; e.a = was.note; e.canal = was.channel; memcpy(e.origine, q.origin, sizeof e.origine);
                    const int k = rejouerDepuis(r->script, q.pipe, q.seg, was.note, e, r->etats, r->nEtats, out + n, max - n, r->horsLigne);
                    if (k < 0) { *w = was; g_tag = tag; break; }   // no memory for its text: the next turn
                    n += k;
                }
                for (int j = from; j < n; j++) out[j].tag = was.tag;
                g_tag = tag;
                look(q);
            }
        }
    }
}
