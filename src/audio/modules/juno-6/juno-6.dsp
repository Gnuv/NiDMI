// Juno-6 (Faust) - light series, Subtractive family. The exercise: a DCO pair (saw + sub pulse), a
// resonant low-pass, an ADSR. The chorus and the ladder filter come later - the cheap, honest core.
// One voice: freq, gate, gain are the note.
import("stdfaust.lib");
freq    = hslider("freq", 440, 20, 20000, 0.01);
gate    = button("gate");
gain    = hslider("gain", 0.5, 0, 1, 0.01);
attack  = hslider("attack[unit:s][scale:log]", 0.005, 0.001, 2, 0.001);
decay   = hslider("decay[unit:s][scale:log]", 0.3, 0.001, 5, 0.001);
sustain = hslider("sustain", 0.7, 0, 1, 0.01);
release = hslider("release[unit:s][scale:log]", 0.3, 0.005, 5, 0.001);
cutoff  = hslider("cutoff[unit:Hz][scale:log]", 3000, 50, 12000, 0.1) : si.smoo;
q       = hslider("resonance", 1, 0.5, 10, 0.01) : si.smoo;
level   = hslider("level", 0.4, 0, 1, 0.01) : si.smoo;
env     = en.adsr(attack, decay, sustain, release, gate);
dco     = os.sawtooth(freq) + 0.5 * os.square(freq / 2);
process = dco : fi.resonlp(cutoff, q, 1) : *(env * gain * level);
