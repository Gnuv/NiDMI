// Compressor - the mixing desk's: both sides share one detector (the louder), so the image never
// moves. The level in dB, a soft knee, the reduction glided with its attack (when it grows) and its
// release (when it shrinks), then the make-up gain. One log and one exp a sample - natural ones: Faust's
// linear2db and db2linear are a log10 and a pow, half again as costly on the card (MESURES §409) -,
// the knee's terms computed once a block. The reduction is SAID to the scripts' bus: r("compressor.reduction"), in dB
// (MESURES §380). Part of the card's base (MESURES §409).
declare name "nidmi-compressor";
import("stdfaust.lib");

threshold = hslider("threshold[unit:dB]", -18, -60, 0, 0.1);
ratio     = hslider("ratio", 4, 1, 20, 0.1);
attack    = hslider("attack[unit:s][scale:log]", 0.01, 0.0005, 0.2, 0.0001);
release   = hslider("release[unit:s][scale:log]", 0.15, 0.01, 2, 0.001);
knee      = hslider("knee[unit:dB]", 6, 0, 18, 0.1);
makeup    = hslider("makeup[unit:dB]", 0, 0, 24, 0.1) : si.smoo;

slope = 1 - 1 / ratio;                         // how much of what is over goes
kn    = max(knee, 0.01);
half  = kn * 0.5;
quad  = slope / (2 * kn);

// The reduction (dB, positive) for a level x (dB).
reduce(x) = select2(over > -half, 0, select2(over < half, slope * over, quad * (over + half) * (over + half)))
with { over = x - threshold; };

process(l, r) = l * gain, r * gain
with {
  level = max(abs(l), abs(r)) : max(1e-6) : log : *(20 / log(10));
  red   = level : reduce : si.onePoleSwitching(attack, release) : hbargraph("reduction[unit:dB]", 0, 60);
  gain  = exp((makeup - red) * (log(10) / 20));
};
