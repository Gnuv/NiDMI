// VCA (Faust) - light series, Gain / VCA family. Exercise zero: a
// multiplication. Where envelopes, LFOs and sensors meet the signal.
import("stdfaust.lib");
gain = hslider("gain", 0.8, 0, 1, 0.01) : si.smoo;
process = par(i, 2, *(gain));
