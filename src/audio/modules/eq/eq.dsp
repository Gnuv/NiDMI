// EQ - the mixing desk's four bands: a low shelf, two bells, a high shelf. Each band is the
// state-variable filter of low-pass/ (Simper's "SVF EQ"): its band and low outputs mixed back with
// the input - m0*x + m1*band + m2*low -, stable whatever its numbers (MESURES §229). g, k and the
// mix computed once a block from the sliders - the division too (nidmi_inverse): a band's three filter
// coefficients are glided, not g and k, so no division is left a sample (one a band and a sample cost
// the card 20 % of a core: MESURES §409). Part of the card's base (MESURES §409).
declare name "nidmi-eq";
import("stdfaust.lib");

lf = hslider("low_freq[unit:Hz][scale:log]", 100, 20, 1000, 1);
lg = hslider("low_gain[unit:dB]", 0, -18, 18, 0.1);
f1 = hslider("mid1_freq[unit:Hz][scale:log]", 400, 40, 8000, 1);
g1 = hslider("mid1_gain[unit:dB]", 0, -18, 18, 0.1);
q1 = hslider("mid1_q", 1, 0.3, 10, 0.01);
f2 = hslider("mid2_freq[unit:Hz][scale:log]", 2500, 200, 16000, 1);
g2 = hslider("mid2_gain[unit:dB]", 0, -18, 18, 0.1);
q2 = hslider("mid2_q", 1, 0.3, 10, 0.01);
hf = hslider("high_freq[unit:Hz][scale:log]", 8000, 1000, 20000, 1);
hg = hslider("high_gain[unit:dB]", 0, -18, 18, 0.1);

inverse = ffunction(float nidmi_inverse(float), "FaustArch.h", "");
w(f) = tan(ma.PI * min(f, 0.45 * ma.SR) / ma.SR);
amp(db) = pow(10, db / 40);                              // A, the square root of the gain

// The filter: g, k (block rate) and the three mixes, the input; its coefficients glided.
svf(g, k, m0, m1, m2, x) = (tick ~ si.bus(2)) : (!, !, _, _) : mix
with {
  b1 = inverse(1 + g * (g + k));
  a1 = b1 : si.smoo;
  a2 = g * b1 : si.smoo;
  a3 = g * g * b1 : si.smoo;
  tick(ic1, ic2) = 2 * v1 - ic1, 2 * v2 - ic2, v1, v2
  with {
    v3 = x - ic2;
    v1 = a1 * ic1 + a2 * v3;
    v2 = ic2 + a2 * ic1 + a3 * v3;
  };
  mix(bp, lp) = (m0 : si.smoo) * x + (m1 : si.smoo) * bp + (m2 : si.smoo) * lp;
};

shelfQ = 0.7071;
lowshelf(f, db)  = svf(w(f) / sqrt(A), 1 / shelfQ, 1, (1 / shelfQ) * (A - 1), A * A - 1) with { A = amp(db); };
bell(f, db, q)   = svf(w(f), 1 / (q * A), 1, (1 / (q * A)) * (A * A - 1), 0) with { A = amp(db); };
highshelf(f, db) = svf(w(f) * sqrt(A), 1 / shelfQ, A * A, (1 / shelfQ) * (1 - A) * A, 1 - A * A) with { A = amp(db); };

eq = lowshelf(lf, lg) : bell(f1, g1, q1) : bell(f2, g2, q2) : highshelf(hf, hg);
process = eq, eq;
