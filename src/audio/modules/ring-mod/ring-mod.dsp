// Ring Mod (Faust) - light series, AM / Ring mod family. The shortest exercise of the catalogue:
// a carrier times a modulator. The carrier is the note, the modulator a ratio of it.
import("stdfaust.lib");
freq    = hslider("freq", 440, 20, 20000, 0.01);
gate    = button("gate");
gain    = hslider("gain", 0.5, 0, 1, 0.01);
attack  = hslider("attack[unit:s][scale:log]", 0.005, 0.001, 2, 0.001);
release = hslider("release[unit:s][scale:log]", 0.3, 0.005, 5, 0.001);
level   = hslider("level", 0.5, 0, 1, 0.01) : si.smoo;
env     = en.asr(attack, 1, release, gate);
ratio   = hslider("ratio", 1.5, 0.1, 16, 0.01) : si.smoo;
// Sines by their phase: os.oscs, a resonator, gave NaN under the bench's sweeps (a ratio that moves).
sine(f) = sin(2 * ma.PI * os.lf_sawpos(f));
process = sine(freq) * sine(freq * ratio) * env * gain * level;
