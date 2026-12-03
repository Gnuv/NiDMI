// Saturator (Faust) - light series, Distortion family. A gain into a soft clip, the cubic
// x - x^3/3 (the classic of J. O. Smith's cubicnl, rewritten), an offset that makes it
// asymmetric (even harmonics), a DC blocker after it, a tone control and a dry/wet.
// Every exp and pow is of a slider: once a block.
import("stdfaust.lib");

drive  = hslider("drive[unit:dB]", 12, 0, 40, 0.1);
offset = hslider("offset", 0, 0, 0.5, 0.01) : si.smoo;
tone   = hslider("tone[unit:Hz][scale:log]", 8000, 500, 16000, 1);
level  = hslider("level", 0.7, 0, 1, 0.01) : si.smoo;
mix    = hslider("mix", 1, 0, 1, 0.01) : si.smoo;

pre  = ba.db2linear(drive) : si.smoo;
// Louder in, quieter out: the drive does not change the level much.
post = ba.db2linear(-0.5 * drive) : si.smoo;
a = 1 - exp(-2 * ma.PI * tone / ma.SR) : si.smoo;
// Its state flushed to zero under 1e-15: a tail that fades would end in denormals.
ftz(x) = x * (abs(x) > 1e-15);
lp = *(a) : + ~ (*(1 - a) : ftz);

cubic(x) = x - x * x * x / 3;
// fi.dcblocker, its state flushed too.
dcblock = (_ <: _, mem : -) : + ~ (*(0.995) : ftz);
sat(x) = x * pre + offset : max(-1) : min(1) : cubic : dcblock : lp : *(post * 1.5);
chan(x) = (x * (1 - mix) + sat(x) * mix) * level;

process = chan, chan;
