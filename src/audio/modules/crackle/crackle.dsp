// Crackle (Faust) - light series, Noise family. Sparse noise: random clicks, Density times a
// second on average, each of a random height (no.sparse_noise). A one-pole low-pass softens them
// from vinyl dust into rain. One voice: gate holds it, gain is its level; freq is attached
// and says nothing of the noise, like white/ and pink/.
import("stdfaust.lib");

freq    = hslider("freq", 440, 20, 20000, 0.01);
gate    = button("gate");
gain    = hslider("gain", 0.5, 0, 1, 0.01);
density = hslider("density[unit:Hz][scale:log]", 30, 1, 2000, 0.1);
tone    = hslider("tone[unit:Hz][scale:log]", 6000, 100, 18000, 1);
attack  = hslider("attack[unit:s][scale:log]", 0.005, 0.001, 2, 0.001);
release = hslider("release[unit:s][scale:log]", 0.3, 0.005, 5, 0.001);
level   = hslider("level", 0.7, 0, 1, 0.01) : si.smoo;

a = 1 - exp(-2 * ma.PI * tone / ma.SR) : si.smoo;
// Its state flushed to zero under 1e-15: a tail that fades would end in denormals.
ftz(x) = x * (abs(x) > 1e-15);
lp = *(a) : + ~ (*(1 - a) : ftz);
env = en.asr(attack, 1, release, gate);
// no.sparse_noise, its phase wrapped by a subtraction: os.lf_sawpos calls floor() a sample.
wrap(x) = x - (x >= 1);
sparse(f0) = e' * float(crossed)
with {
  saw = (+(f0 / ma.SR) : wrap) ~ _;
  e = float(no.noise);
  held = e : ba.latch(saw - saw');
  pos = 0.5 + 0.5 * held;
  crossed = (saw >= pos) * (saw' < pos);
};
process = attach(sparse(density) : lp : *(env * gain * level), freq);
