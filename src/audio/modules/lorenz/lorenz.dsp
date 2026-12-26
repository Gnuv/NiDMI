// Lorenz (Faust) - light series, Stochastic / chaos family. The Lorenz attractor heard: three
// equations (dx = s(y - x), dy = x(r - z) - y, dz = xy - bz) integrated each sample, one of the
// coordinates as the sound. The note sets the speed of the integration, not a pitch: higher notes
// run the butterfly faster. Under r = 24.74 it settles into a point (silence); past it, chaos.
// One voice: freq, gate, gain are the note. Euler's step, its size bounded and the state clamped:
// whatever the settings, nothing grows to infinity.
import("stdfaust.lib");
// A free voice does not run: its smoothed settings stay where the last note left them. The card raises `snap` for the
// first block of a note on such a voice: they start where they are asked, and glide from there (Instruments.h).
snap    = nentry("snap[nidmi:hidden]", 0, 0, 1, 1);
glide   = si.smooth((1 - snap) * (1 - 44.1 / ma.SR));

freq    = hslider("freq", 220, 20, 20000, 0.01);
gate    = button("gate");
gain    = hslider("gain", 0.5, 0, 1, 0.01);
sigma   = hslider("sigma", 10, 1, 30, 0.01) : glide;
rho     = hslider("rho", 28, 1, 100, 0.01) : glide;
beta    = hslider("beta", 2.667, 0.1, 8, 0.001) : glide;
speed   = hslider("speed[scale:log]", 1, 0.05, 8, 0.01);
out     = nentry("out", 0, 0, 2, 1);                       // x, y, z
attack  = hslider("attack[unit:s][scale:log]", 0.01, 0.001, 3, 0.001);
release = hslider("release[unit:s][scale:log]", 0.3, 0.005, 10, 0.001);
level   = hslider("level", 0.5, 0, 1, 0.01) : glide;

dt = freq * speed / ma.SR : min(0.012) : glide;
kick = 1 - 1';                                              // the first sample: off the fixed point
lim(v) = v : max(-300) : min(300);
step(x, y, z) = nx, ny, nz
with {
  nx = x + dt * sigma * (y - x) + kick : lim;
  ny = y + dt * (x * (rho - z) - y) : lim;
  nz = z + dt * (x * y - beta * z) : lim;
};
xyz = step ~ si.bus(3);
// Each coordinate brought near +-1 (z around its mean), then the DC taken away.
ftz(v) = v * (abs(v) > 1e-15);
dcblock = (_ <: _, mem : -) : + ~ (*(0.995) : ftz);
pick(x, y, z) = ba.selectn(3, out, x * 0.05, y * 0.037, (z - 25) * 0.04);
env = en.asr(attack, 1, release, gate);
process = xyz : pick : dcblock : max(-1.5) : min(1.5) : *(env * gain * level);
