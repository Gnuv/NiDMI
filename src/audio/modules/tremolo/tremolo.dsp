// Tremolo (Faust) - light series, Modulation family. A VCA plus an LFO:
// read the two families together. One LFO for both sides; os.oscs, not
// os.osc: no 256 KB sine table in the card's internal RAM.
import("stdfaust.lib");
rate  = hslider("rate[unit:Hz][scale:log]", 5, 0.1, 20, 0.01);
depth = hslider("depth", 0.7, 0, 1, 0.01) : si.smoo;
lfo = 1 - depth + depth * (0.5 + 0.5 * os.oscs(rate));
process = par(i, 2, *(lfo));
