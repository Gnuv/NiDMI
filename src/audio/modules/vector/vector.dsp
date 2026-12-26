// Vector (Faust) - light series, Vector family. Vector synthesis, after Sequential's Prophet VS:
// four oscillators at the corners of a square, A left, B top, C right, D bottom, mixed by where a
// point sits in it (X, Y); at each note the point travels from its start to its end in Time, and
// an LFO sways it. Each corner picks its wave; B and D are detuned against A and C.
// One voice: freq, gate, gain are the note. No library call a sample (MESURES §390): the sine a
// corrected parabola, the saw and the square smoothed by a polyBLEP, the noise Faust's.
import("stdfaust.lib");
// A free voice does not run: its smoothed settings stay where the last note left them. The card raises `snap` for the
// first block of a note on such a voice: they start where they are asked, and glide from there (Instruments.h).
snap    = nentry("snap[nidmi:hidden]", 0, 0, 1, 1);
glide   = si.smooth((1 - snap) * (1 - 44.1 / ma.SR));

freq    = hslider("freq", 220, 20, 20000, 0.01);
gate    = button("gate");
gain    = hslider("gain", 0.5, 0, 1, 0.01);
wave_a  = nentry("wave_a", 0, 0, 4, 1);                     // sine, saw, square, triangle, noise
wave_b  = nentry("wave_b", 1, 0, 4, 1);
wave_c  = nentry("wave_c", 2, 0, 4, 1);
wave_d  = nentry("wave_d", 3, 0, 4, 1);
detune  = hslider("detune", 0.08, 0, 1, 0.01);              // semitones, up to one
x0      = hslider("x", 0.5, 0, 1, 0.01) : glide;
y0      = hslider("y", 0.5, 0, 1, 0.01) : glide;
x1      = hslider("x_end", 0.5, 0, 1, 0.01) : glide;
y1      = hslider("y_end", 0.5, 0, 1, 0.01) : glide;
vtime   = hslider("vec_time[unit:s][scale:log]", 1, 0.01, 10, 0.01);
lrate   = hslider("lfo_rate[unit:Hz][scale:log]", 2, 0.05, 20, 0.01);
ldepth  = hslider("lfo_depth", 0, 0, 1, 0.01) : glide;
attack  = hslider("attack[unit:s][scale:log]", 0.01, 0.001, 3, 0.001);
decay   = hslider("decay[unit:s][scale:log]", 0.3, 0.001, 10, 0.001);
sustain = hslider("sustain", 0.8, 0, 1, 0.01);
release = hslider("release[unit:s][scale:log]", 0.3, 0.005, 10, 0.001);
level   = hslider("level", 0.5, 0, 1, 0.01) : glide;

wrap(x) = x - (x >= 1);
phasor(f) = (+(f / ma.SR) : wrap) ~ _;
sin2pi(x) = 0.225 * (y * abs(y) - y) + y with { v = 2 * x - 1; y = 0 - 4 * v * (1 - abs(v)); };
blep(t, n) = ba.if(t * n < 1, 2 * t * n - (t * n) * (t * n) - 1,
             ba.if((1 - t) * n < 1, ((t - 1) * n) * ((t - 1) * n) + 2 * (t - 1) * n + 1, 0));
sawAt(t, n) = 2 * t - 1 - blep(t, n);
sqAt(t, n) = 0.5 * (sawAt(t, n) - sawAt(wrap(t + 0.5), n)) * 2;
// The detune: 2^(d/12) ~ 1 + 0.0578 d for d up to one semitone (0.2 cent).
f2 = freq * (1 + 0.05776 * detune + 0.00167 * detune * detune);
n1 = ma.SR / freq : max(1);
n2 = ma.SR / f2 : max(1);
p1 = phasor(freq); p2 = phasor(f2);
nz = no.noise;
wave(w, t, n) = ba.selectn(5, w, sin2pi(t), sawAt(t, n), sqAt(t, n), 4 * abs(t - 0.5) - 1, nz);

// The point: from (x, y) to (x_end, y_end) in Time at each note, swayed by a triangle LFO.
move = en.asr(vtime, 1, 0.001, gate);
lfo = 4 * abs(phasor(lrate) - 0.5) - 1;
px = x0 + (x1 - x0) * move + 0.5 * ldepth * lfo : max(0) : min(1);
py = y0 + (y1 - y0) * move : max(0) : min(1);
// A left (x 0), C right (x 1); B top (y 0), D bottom (y 1): each axis a crossfade, the two summed.
mixd = 0.5 * ((1 - px) * wave(wave_a, p1, n1) + px * wave(wave_c, p1, n1))
     + 0.5 * ((1 - py) * wave(wave_b, p2, n2) + py * wave(wave_d, p2, n2));
env = en.adsr(attack, decay, sustain, release, gate);
process = mixd * env * gain * level;
