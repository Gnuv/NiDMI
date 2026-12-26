// FM 2-op (Faust) - light series, FM / PM / PD family. Two operators, naked: what Plaits charges
// 1484 cycles for, at a fraction of it. The carrier is the note, the modulator a ratio of it, the
// index its deviation in modulator frequencies. Sines by their phase (no table: os.osc reads a
// static 256 KB one, out of the card's reach).
import("stdfaust.lib");
// A free voice does not run: its smoothed settings stay where the last note left them. The card raises `snap` for the
// first block of a note on such a voice: they start where they are asked, and glide from there (Instruments.h).
snap    = nentry("snap[nidmi:hidden]", 0, 0, 1, 1);
glide   = si.smooth((1 - snap) * (1 - 44.1 / ma.SR));
freq    = hslider("freq", 440, 20, 20000, 0.01);
gate    = button("gate");
gain    = hslider("gain", 0.5, 0, 1, 0.01);
attack  = hslider("attack[unit:s][scale:log]", 0.005, 0.001, 2, 0.001);
release = hslider("release[unit:s][scale:log]", 0.3, 0.005, 5, 0.001);
level   = hslider("level", 0.5, 0, 1, 0.01) : glide;
env     = en.asr(attack, 1, release, gate);
ratio   = hslider("ratio", 2, 0.25, 16, 0.01) : glide;
index   = hslider("index", 1, 0, 10, 0.01) : glide;
sine(f) = sin(2 * ma.PI * os.lf_sawpos(f));
modf    = ratio * freq;
process = sine(freq + index * modf * sine(modf)) * env * gain * level;
