// Shepard (Faust) - light series, Additive family. The endless glissando of Shepard and Risset:
// eight sines an octave apart, gliding together, each faded in at the bottom and out at the top
// by a bell over the octaves - the ear hears it rise (or fall) forever. The note is the centre of
// the bell; Speed the glide in octaves a second (negative: it falls), Tilt moves the bell.
// One voice: freq, gate, gain are the note. No library call a sample: the sines and the bell are
// parabolas corrected once (0.1 %), 2^x a power of two times a cubic, once a sample (MESURES §390, §394).
import("stdfaust.lib");
// A free voice does not run: its smoothed settings stay where the last note left them. The card raises `snap` for the
// first block of a note on such a voice: they start where they are asked, and glide from there (Instruments.h).
snap    = nentry("snap[nidmi:hidden]", 0, 0, 1, 1);
settle  = si.smooth((1 - snap) * (1 - 44.1 / ma.SR));

freq    = hslider("freq", 220, 20, 20000, 0.01);
gate    = button("gate");
gain    = hslider("gain", 0.5, 0, 1, 0.01);
speed   = hslider("speed", 0.1, -2, 2, 0.001);
tilt    = hslider("tilt", 0, -1, 1, 0.01) : settle;
attack  = hslider("attack[unit:s][scale:log]", 0.2, 0.001, 5, 0.001);
release = hslider("release[unit:s][scale:log]", 1, 0.005, 10, 0.001);
level   = hslider("level", 0.5, 0, 1, 0.01) : settle;

K = 8;
wrap(x) = x - (x >= 1) + (x < 0);
// sin(2 pi x), x in [0, 1): a parabola and its correction.
sin2pi(x) = 0.225 * (y * abs(y) - y) + y with { v = 2 * x - 1; y = 0 - 4 * v * (1 - abs(v)); };
// 2^e, e in [0, 8): its whole part from a list, its fraction by a cubic (0.01 %).
exp2(e) = ba.selectn(8, i, 1, 2, 4, 8, 16, 32, 64, 128) * (1 + f * (0.6951 + f * (0.2262 + f * 0.0787)))
with { i = int(e); f = e - i; };

glide = (+(speed / (K * ma.SR)) : wrap) ~ _;              // the place of the lowest partial, 0..1
// 2^x ONCE a sample: partial k is the lowest times 2^k, halved 8 times when its place wrapped
// (2 524 cycles a voice on the card when each partial computed its own, MESURES §394).
base = freq / 16 * exp2(K * glide);
partial(k) = sin2pi(ph) * bell * (f < 0.45 * ma.SR)
with {
  over = (glide + k / K) >= 1;
  p = glide + k / K - over;                                // its place over the eight octaves
  f = base * (1 << k) * (1 - over * 255 / 256);
  ph = (+(min(f, 0.45 * ma.SR) / ma.SR) : wrap) ~ _;   // bounded: a step past 1 would leave the phase's range
  // The bell, 0 at both ends and 1 in the middle: (4q(1 - q))^2, q the place moved by Tilt.
  q = p - 0.25 * tilt : max(0) : min(1);
  b = 4 * q * (1 - q);
  bell = b * b;
};
env = en.asr(attack, 1, release, gate);
process = par(k, K, partial(k)) :> *(0.3 * env * gain * level);
