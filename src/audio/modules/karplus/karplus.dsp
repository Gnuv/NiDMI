// Karplus (Faust) - light series, Physical modeling family. The plucked string of Karplus and
// Strong: a burst of noise, one period long, sent around a delay line one period long, each
// pass slightly low-passed - the string is the line, its tone the loop's filter.
// One voice: freq, gate, gain are the note. Each new gate plucks; the string rings for Decay
// seconds while the note is held, and dies in Release once it is let go.
// The line holds 4 096 samples: down to ~11 Hz, 16 KB a voice.
import("stdfaust.lib");
// A free voice does not run: its smoothed settings stay where the last note left them. The card raises `snap` for the
// first block of a note on such a voice: they start where they are asked, and glide from there (Instruments.h).
snap    = nentry("snap[nidmi:hidden]", 0, 0, 1, 1);
glide   = si.smooth((1 - snap) * (1 - 44.1 / ma.SR));

freq    = hslider("freq", 220, 20, 8000, 0.01);
gate    = button("gate");
gain    = hslider("gain", 0.5, 0, 1, 0.01);
decay   = hslider("decay[unit:s][scale:log]", 3, 0.05, 20, 0.01);
bright  = hslider("brightness", 0.5, 0, 1, 0.01) : glide;
color   = hslider("color", 0.7, 0, 1, 0.01);
release = hslider("release[unit:s][scale:log]", 0.15, 0.005, 5, 0.001);
level   = hslider("level", 0.7, 0, 1, 0.01) : glide;

period = ma.SR / freq;                                  // samples a period (freq: once a block)
// The loop's filter, a mix of the sample and the two-point mean: brightness 1 keeps every
// harmonic, 0 is Karplus-Strong's average (half a sample of delay, counted in the length).
damp(y) = y * (0.5 + 0.5 * bright) + y' * (0.5 - 0.5 * bright);
len = period - 1 - 0.5 * (1 - bright) : max(1) : min(4094);
// A gain a pass that makes the string fall by 60 dB in Decay seconds: 0.001^(period / decay),
// of sliders only - once a block. Let go, the string falls in Release instead.
fbOf(t) = exp(-6.9077553 / (freq * t));
// Not glided: smoothed from 0, the loop lost the pluck in its first tens of milliseconds.
fb = ba.if(gate > 0, fbOf(decay), fbOf(release));

// The pluck: noise for one period after each new gate, its colour a one-pole low-pass.
trig  = gate > gate';
burst = no.noise * (ba.countup(1 << 20, trig) < period);
c = 0.05 + 0.95 * color;
excite = burst : *(c) : + ~ *(1 - c);

// A fractional delay at two taps split by a cast: de.fdelay calls floor() a sample (§390).
fdel(n, d, x) = (1 - f) * de.delay(n, i, x) + f * de.delay(n, i + 1, x) with { i = int(d); f = d - i; };
string = (+ : fdel(4096, len) : damp) ~ *(fb);
// The envelope only keeps the voice from ending on a click: the string itself rings and dies.
env = en.asr(0.0005, 1, release, gate);
process = excite : string : *(env * gain * level);
