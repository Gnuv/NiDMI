// SVF (Faust) - light series, Filter family. The state-variable filter of low-pass/, with all
// its outputs: low-pass, high-pass, band-pass, notch - one filter, four answers, picked by Mode.
// Zavalishin's TPT: stable whatever its two numbers, g = tan(w0/2) and k = 1/Q (MESURES §229),
// both computed once a block and glided; one division a sample (nidmi_inverse).
import("stdfaust.lib");

mode   = nentry("mode", 0, 0, 3, 1);                     // low, high, band, notch
cutoff = hslider("cutoff[unit:Hz][scale:log]", 1200, 20, 20000, 1);
q      = hslider("q", 0.707, 0.5, 20, 0.01);

g = tan(ma.PI * min(cutoff, 0.45 * ma.SR) / ma.SR) : si.smoo;
k = 1 / q : si.smoo;
inverse = ffunction(float nidmi_inverse(float), "FaustArch.h", "");

svf(x) = (tick ~ si.bus(2)) : (!, !, _, _) : out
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
  // v1 the band, v2 the low; the high and the notch follow from them.
  out(bp, lp) = ba.selectn(4, mode, lp, x - k * bp - lp, bp, x - k * bp);
};

process = svf, svf;
