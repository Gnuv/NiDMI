// Bitcrush (Faust) - light series, Lo-fi family. Fewer bits: quantize and
// listen to the staircase. The step is computed once per block (a slider).
import("stdfaust.lib");
bits  = hslider("bits", 8, 1, 16, 1);
level = hslider("level", 0.8, 0, 1, 0.01) : si.smoo;
steps = 2 ^ (bits - 1);
quant(x) = int(x * steps) * (1.0 / steps);
process = par(i, 2, quant : *(level));
