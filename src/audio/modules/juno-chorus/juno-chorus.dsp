// Juno Chorus (Faust) - light series, Modulation family. The Juno-60's stereo chorus, after the
// voices as on the synth (the Juno-6 module plays its own, mono, per voice): one bucket-brigade
// line per side, swept by a triangle, the right one in opposite phase. Its three buttons: I (slow
// and deep), II (faster), I+II (fast and shallow, the vibrato-like one). Mono in, stereo out:
// the left and right inputs are summed first, as on the Juno.
// No library call a sample: the triangle from a phase wrapped by a subtraction, the delay read
// at two taps split by a cast (MESURES §390).
import("stdfaust.lib");

mode  = nentry("mode", 1, 0, 3, 1);                      // off, I, II, I+II
mix   = hslider("mix", 0.5, 0, 1, 0.01) : si.smoo;
width = hslider("width", 1, 0, 1, 0.01) : si.smoo;

rate  = ba.selectn(4, mode, 0, 0.513, 0.863, 9.75);
depth = ba.selectn(4, mode, 0, 0.00185, 0.00185, 0.0002) : si.smoo;     // seconds, either side
centre = 0.0035;
wrap(x) = x - (x >= 1);
phase = (+(rate / ma.SR) : wrap) ~ _;
tri = 4 * abs(phase - 0.5) - 1;
fdel(n, d, x) = (1 - f) * de.delay(n, i, x) + f * de.delay(n, i + 1, x) with { i = int(d); f = d - i; };
// The BBD's own darkening: a fixed one-pole low-pass on the wet line, ~ 10 kHz.
lpk = 1 - exp(-2 * ma.PI * 10000 / ma.SR);
lp = *(lpk) : + ~ *(1 - lpk);
line(s, x) = x : fdel(512, (centre + s * depth * tri) * ma.SR) : lp;
on = mode > 0 : si.smoo;

process = + : *(0.5) <: (_ <: _, line(1)), (_ <: _, line(-1)) : out
with {
  // Each side: dry, and its wet blended towards the other side's by Width (0: both the same, mono).
  out(dl, wl, dr, wr) = dl * (1 - mix * on) + (wl * (0.5 + 0.5 * width) + wr * (0.5 - 0.5 * width)) * mix * on,
                        dr * (1 - mix * on) + (wr * (0.5 + 0.5 * width) + wl * (0.5 - 0.5 * width)) * mix * on;
};
