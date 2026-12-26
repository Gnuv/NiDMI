// Simple Synth - the card's basic synthesizer: one oscillator (saw, square, both band-limited, or
// sine), a resonant low-pass, one ADSR that shapes the volume and, by Env -> filter, the cutoff.
// Light on purpose: the cutoff moves a sample at a time, so g = pi*fc/SR (no tan a sample - an
// approximation that stays stable, it only brightens the top) and one division a sample
// (nidmi_inverse); the oscillators carry no table and no delay line. One voice: freq, gate, gain are the
// note. Part of the card's base (MESURES §409).
declare name "nidmi-simple-synth";
import("stdfaust.lib");
// A free voice does not run: its smoothed settings stay where the last note left them. The card raises `snap` for the
// first block of a note on such a voice: they start where they are asked, and glide from there (Instruments.h).
snap    = nentry("snap[nidmi:hidden]", 0, 0, 1, 1);
glide   = si.smooth((1 - snap) * (1 - 44.1 / ma.SR));

freq    = hslider("freq", 440, 20, 20000, 0.01);
gate    = button("gate");
gain    = hslider("gain", 0.5, 0, 1, 0.01);
wave    = nentry("wave", 0, 0, 2, 1);                               // saw, square, sine
cutoff  = hslider("cutoff[unit:Hz][scale:log]", 2000, 30, 18000, 1);
reso    = hslider("reso", 0.707, 0.5, 12, 0.01);
envamt  = hslider("envamt", 0.3, 0, 1, 0.01);
attack  = hslider("attack[unit:s][scale:log]", 0.005, 0.001, 4, 0.001);
decay   = hslider("decay[unit:s][scale:log]", 0.3, 0.005, 4, 0.001);
sustain = hslider("sustain", 0.6, 0, 1, 0.01);
release = hslider("release[unit:s][scale:log]", 0.3, 0.005, 6, 0.001);
level   = hslider("level", 0.5, 0, 1, 0.01) : glide;

inverse = ffunction(float nidmi_inverse(float), "FaustArch.h", "");
env = en.adsr(attack, decay, sustain, release, gate);
// The oscillators: one phase, band-limited by polyBLEP (no delay line: Faust's own saw and square
// carried 16 Ko of state a voice). dt and its reciprocal follow the note, computed once a block.
dt  = freq / ma.SR;
idt = 1 / dt;
ph  = os.lf_sawpos(freq);
frac(x) = x - floor(x);
blep(t) = select2(t < dt, select2(t > 1 - dt, 0, u * u + 2 * u + 1), 2 * v - v * v - 1)
with { u = (t - 1) * idt; v = t * idt; };
saw = 2 * ph - 1 - blep(ph);
sqr = select2(ph < 0.5, -1, 1) + blep(ph) - blep(frac(ph + 0.5));
osc = ba.selectn(3, wave, saw, sqr, os.oscs(freq));

top = 0.45 * ma.SR;
fc  = min(top, (cutoff : glide) + envamt * env * (top - cutoff));
g   = ma.PI * fc / ma.SR;
k   = 1 / reso : glide;

lowpass(x) = (tick ~ si.bus(2)) : (!, !, _)
with {
  a1 = inverse(1 + g * (g + k));
  a2 = g * a1;
  a3 = g * a2;
  tick(ic1, ic2) = 2 * v1 - ic1, 2 * v2 - ic2, v2
  with {
    v3 = x - ic2;
    v1 = a1 * ic1 + a2 * v3;
    v2 = ic2 + a2 * ic1 + a3 * v3;
  };
};

process = osc : lowpass : *(env * gain * level);
