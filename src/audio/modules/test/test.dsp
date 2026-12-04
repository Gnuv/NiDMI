// Test - the card's test signal: a sine, white or pink noise, on the left, the right, both, or
// each side in turn (a second each: which speaker is which). It plays as soon as its cue plays,
// no note needed: an effect, that ADDS its signal to what comes in (it can sit anywhere in a
// chain). Its level in dBFS. The spoken number comes next (MESURES §409). Part of the card's base.
declare name "nidmi-test";
import("stdfaust.lib");

signal = nentry("signal", 0, 0, 2, 1);                       // sine, white, pink
freq   = hslider("freq[unit:Hz][scale:log]", 1000, 20, 11000, 1);    // the sine is stable to SR/4
level  = hslider("level[unit:dB]", -18, -80, 0, 0.1) : ba.db2linear : si.smoo;
side   = nentry("side", 0, 0, 3, 1);                         // both, left, right, alternate

sig = ba.selectn(3, signal, os.oscs(min(freq, 0.25 * ma.SR)), no.noise, no.pink_noise) * level;
// Alternate: one second left, one second right.
tick = (+(1) : %(int(2 * ma.SR))) ~ _;
first = tick < ma.SR;
onL = ba.selectn(4, side, 1, 1, 0, first) : si.smoo;
onR = ba.selectn(4, side, 1, 0, 1, 1 - first) : si.smoo;

process(l, r) = l + s * onL, r + s * onR with { s = sig; };
