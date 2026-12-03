// Echo (Faust) - light series, Delay family. A delay line read back into itself: time,
// feedback, the tone of the repeats (a one-pole low-pass in the loop), dry/wet, and ping-pong
// (each repeat crosses to the other side). The time glides: moved while it plays, the repeats
// bend in pitch like a tape echo, instead of clicking.
// Its two lines hold 0.75 s each: 260 KB, in PSRAM - one read a sample per side, in order.
import("stdfaust.lib");

time     = hslider("time[unit:s][scale:log]", 0.35, 0.01, 0.75, 0.001);
feedback = hslider("feedback", 0.4, 0, 0.95, 0.01) : si.smoo;
tone     = hslider("tone[unit:Hz][scale:log]", 4000, 200, 16000, 1);
mix      = hslider("mix", 0.35, 0, 1, 0.01) : si.smoo;
pingpong = nentry("pingpong", 0, 0, 1, 1);

// A fractional delay read at two taps split by a cast: de.fdelay calls floor() a sample (§390).
fdel(n, d, x) = (1 - f) * de.delay(n, i, x) + f * de.delay(n, i + 1, x) with { i = int(d); f = d - i; };
MAXD = 32767;                                    // a line of 32 768: 0.74 s at 44.1 kHz, 0.68 s at 48
d = time * ma.SR : min(MAXD - 2) : si.smooth(ba.tau2pole(0.08));
// The loop's low-pass: its coefficient once a block (exp of a slider), then glided.
a = 1 - exp(-2 * ma.PI * tone / ma.SR) : si.smoo;
// Its state flushed to zero under 1e-15: a tail that fades would end in denormals.
ftz(x) = x * (abs(x) > 1e-15);
lp = *(a) : + ~ (*(1 - a) : ftz);

// Both lines in one loop: what each one hears back is its own repeat, or the other's.
loop(fl, fr, xl, xr) = yl, yr
with {
  yl = xl + feedback * ba.if(pingpong > 0, fr, fl) : fdel(MAXD, d) : lp;
  yr = xr + feedback * ba.if(pingpong > 0, fl, fr) : fdel(MAXD, d) : lp;
};
wet = loop ~ (_, _);

process = _, _ <: (_, _), wet : ro.interleave(2, 2) : par(i, 2, mixer)
with { mixer(dry, w) = dry * (1 - mix) + w * mix; };
