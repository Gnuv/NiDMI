// Wavefolder (Faust) - Distortion family. An external: a module the firmware does not carry, loaded apart
// (MESURES §397): each side driven into a triangle folder - past full scale the wave folds back
// instead of clipping, richer the harder it is driven -, a bias for its symmetry, dry/wet.
// No library call a sample (MESURES §390): the fold wraps by an int cast, not floor().
import("stdfaust.lib");

drive = hslider("drive[unit:dB]", 6, 0, 30, 0.1) : ba.db2linear : si.smoo;  // db2linear: once a block
bias  = hslider("bias", 0, -1, 1, 0.01) : si.smoo;
mix   = hslider("mix", 1, 0, 1, 0.01) : si.smoo;

// A triangle of period 4 through 0 with slope 1: 1 - 4|frac(x/4 + 1/4) - 1/2| (64 keeps it positive).
fold(x) = 1 - 4 * abs(f - 0.5) with { w = (x * drive + bias) * 0.25 + 64.25; f = w - int(w); };
dc = fi.dcblocker;   // the bias folds into a DC: taken away
side(x) = x * (1 - mix) + (fold(x) : dc) * mix * 0.7;
process = side, side;
