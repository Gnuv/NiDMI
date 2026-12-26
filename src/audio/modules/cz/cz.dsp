// CZ (Faust) - light series, FM/PM/PD family. The phase distortion of Casio's CZ: a cosine read
// by a phase that runs fast then slow. Its knee, the DCW, turns a sine into a saw, a square, a
// pulse; the resonant wave windows a cosine running Res times faster. A DCW envelope opens the
// tone at each note, an ADSR shapes its level.
// One voice: freq, gate, gain are the note. The cosine is a parabola, corrected once (0.1 %):
// no library call a sample (MESURES §390); one division, by the knee.
import("stdfaust.lib");
// A free voice does not run: its smoothed settings stay where the last note left them. The card raises `snap` for the
// first block of a note on such a voice: they start where they are asked, and glide from there (Instruments.h).
snap    = nentry("snap[nidmi:hidden]", 0, 0, 1, 1);
glide   = si.smooth((1 - snap) * (1 - 44.1 / ma.SR));

freq    = hslider("freq", 440, 20, 20000, 0.01);
gate    = button("gate");
gain    = hslider("gain", 0.5, 0, 1, 0.01);
wave    = nentry("wave", 0, 0, 3, 1);                  // saw, square, pulse, resonance
dcw     = hslider("dcw", 0.6, 0, 1, 0.01) : glide;
dcw_env = hslider("dcw_env", 0.3, 0, 1, 0.01) : glide;
dcw_dec = hslider("dcw_decay[unit:s][scale:log]", 0.4, 0.01, 10, 0.01);
attack  = hslider("attack[unit:s][scale:log]", 0.005, 0.001, 3, 0.001);
decay   = hslider("decay[unit:s][scale:log]", 0.3, 0.001, 10, 0.001);
sustain = hslider("sustain", 0.7, 0, 1, 0.01);
release = hslider("release[unit:s][scale:log]", 0.3, 0.005, 10, 0.001);
level   = hslider("level", 0.5, 0, 1, 0.01) : glide;

inverse = ffunction(float nidmi_inverse(float), "FaustArch.h", "");
wrap(x) = x - (x >= 1);
phase = (+(freq / ma.SR) : wrap) ~ _;
// cos(2 pi x), x in [0, 1): a sine of the phase shifted by a quarter, by a parabola and its
// correction.
cos2pi(x) = 0 - (0.225 * (y * abs(y) - y) + y)
with { u = wrap(x + 0.25); v = 2 * u - 1; y = 4 * v * (1 - abs(v)); };

denv = en.adsr(0.001, dcw_dec, 0, release, gate);
// The knee: 0.5 is no distortion (the sine), towards 0.01 the sharpest.
d = 0.5 - 0.49 * (dcw + dcw_env * denv : min(1));
id2 = inverse(2 * d);
id1 = inverse(1 - d);

p = phase;
sawPh = ba.if(p < d, p * 0.5 * id2 * 2, 0.5 + (p - d) * 0.5 * id1);
half = p >= 0.5; t = 2 * p - half;
sqPh = 0.5 * half + 0.5 * min(t * id2, 1);
pulsePh = min(p * id2, 1);
res = 1 + (1 - 2 * d) * 14;
r = p * res; resOut = (1 - p) * cos2pi(r - int(r));

osc = ba.if(wave >= 3, resOut,
      cos2pi(ba.selectn(3, wave : min(2), sawPh, sqPh, pulsePh)));
env = en.adsr(attack, decay, sustain, release, gate);
process = osc * env * gain * level;
