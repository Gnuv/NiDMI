// Sine (Faust) - light series, Oscillators family. The minimal instrument: one
// voice is a sine and its envelope. freq, gate, gain are the NOTE (the card and
// the browser set them); the other sliders are the block's parameters.
import("stdfaust.lib");
freq    = hslider("freq", 440, 20, 20000, 0.01);
gate    = button("gate");
gain    = hslider("gain", 0.5, 0, 1, 0.01);
attack  = hslider("attack[unit:s][scale:log]", 0.005, 0.001, 2, 0.001);
release = hslider("release[unit:s][scale:log]", 0.3, 0.005, 5, 0.001);
level   = hslider("level", 0.5, 0, 1, 0.01) : si.smoo;
process = os.oscs(freq) * en.asr(attack, 1, release, gate) * gain * level;
