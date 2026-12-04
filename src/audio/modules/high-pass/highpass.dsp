// A stereo resonant high-pass: the twin of low-pass/ (MESURES §229) - the same state-variable
// filter (Simper, Zavalishin's TPT), stable whatever its two numbers g = tan(w0/2) and k = 1/Q,
// both computed once a block and glided; its high output, x - k*band - low. One division a sample
// (nidmi_inverse, FaustArch.h). Part of the card's base: the mixing desk's filters (MESURES §409).
declare name "nidmi-highpass";
import("stdfaust.lib");

cutoff = hslider("cutoff[unit:Hz][scale:log]", 120, 20, 20000, 1);
q      = hslider("q", 0.707, 0.5, 20, 0.01);

g = tan(ma.PI * min(cutoff, 0.45 * ma.SR) / ma.SR) : si.smoo;
k = 1 / q : si.smoo;
inverse = ffunction(float nidmi_inverse(float), "FaustArch.h", "");

highpass(x) = (tick ~ si.bus(2)) : (!, !, _, _) : out
with {
  a1 = inverse(1 + g * (g + k));
  a2 = g * a1;
  a3 = g * a2;
  tick(ic1, ic2) = 2 * v1 - ic1, 2 * v2 - ic2, v1, v2
  with {
    v3 = x - ic2;
    v1 = a1 * ic1 + a2 * v3;
    v2 = ic2 + a2 * ic1 + a3 * v3;
  };
  out(bp, lp) = x - k * bp - lp;
};

process = highpass, highpass;
