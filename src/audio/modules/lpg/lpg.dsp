// Low-pass gate - a vactrol simulation, after Buchla's 292: one control opens at once the volume
// and a low-pass, through a model of the vactrol (a lamp and a photoresistor). It opens fast (a few
// ms) and closes slowly, slower and slower as it closes: the release time grows as the cell darkens -
// the long tail of the "plock". The filter darkens before the volume falls (the cutoff follows the
// cube of the cell, the volume the cell itself).
// Driven by Level: a CC, an automation, a script (s("lpg_level", …)), or the follower of another block.
// The filter: two one-pole TPT stages (12 dB/oct), g = pi*fc/SR - no tan a sample (an approximation
// that stays stable; it only brightens the top) - and one division a sample (nidmi_inverse).
// Mode: both (the 292's "combi"), the low-pass only, the gate (VCA) only. Part of the card's base (MESURES §409).
declare name "nidmi-lpg";
import("stdfaust.lib");

level = hslider("level", 0, 0, 1, 0.001);
decay = hslider("decay[unit:s][scale:log]", 0.4, 0.02, 4, 0.001);
open  = hslider("open[unit:Hz][scale:log]", 12000, 200, 20000, 1);
mode  = nentry("mode", 0, 0, 2, 1);                       // both, low-pass, gate

inverse = ffunction(float nidmi_inverse(float), "FaustArch.h", "");
ca = 1 - exp(-1 / (0.004 * ma.SR));                       // the lamp: ~4 ms to light
cr = 1 - exp(-1 / (decay * 0.25 * ma.SR));                // the cell's fastest fall (when bright)

// The cell (0..1): towards Level, falling slower as it darkens; under 1e-6 it is dark (0), never a
// denormal that would cost the card for minutes.
cell = tick ~ _
with { tick(v) = nv * (nv > 1e-6) with { nv = v + (level - v) * select2(level > v, cr * (0.15 + 0.85 * v), ca); }; };

fc   = 20 + (min(open, 0.45 * ma.SR) - 20) * c * c * c with { c = cell; };
g    = ma.PI * fc / ma.SR;
G    = g * inverse(1 + g);
vol  = select2(mode == 1, cell, 1);
filt = mode != 2;

onepole(x) = (tick ~ _) : !, _
with { tick(s) = 2 * v + s, v + s with { v = (x - s) * G; }; };
stage(x) = select2(filt, x, x : onepole : onepole) * vol;

process = stage, stage;
