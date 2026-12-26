// Juno-6 (Faust) - Subtractive family. One voice of the Roland Juno-6, its whole front panel:
// LFO (rate, delay), DCO (range, LFO, PWM and its source, saw, pulse, sub, noise), HPF, VCF
// (frequency, resonance, envelope and its polarity, LFO, keyboard), VCA (envelope or gate, level),
// ENV (A D S R), and the chorus (off, I, II, I+II) - in mono, after the voice, as the voice is
// what the card plays `voices` times.
// freq, gate, gain are the note (the Faust convention, MESURES §378).
import("stdfaust.lib");
// A free voice does not run: its smoothed settings stay where the last note left them. The card raises `snap` for the
// first block of a note on such a voice: they start where they are asked, and glide from there (Instruments.h).
snap    = nentry("snap[nidmi:hidden]", 0, 0, 1, 1);
glide   = si.smooth((1 - snap) * (1 - 44.1 / ma.SR));

freq    = hslider("freq", 440, 20, 20000, 0.01);
gate    = button("gate");
gain    = hslider("gain", 0.5, 0, 1, 0.01);

// LFO
lfo_rate  = hslider("lfo_rate[unit:Hz][scale:log]", 3, 0.1, 20, 0.01);
lfo_delay = hslider("lfo_delay[unit:s]", 0, 0, 3, 0.01);
// DCO
range     = nentry("range", 1, 0, 2, 1);                       // 16' 8' 4'
dco_lfo   = hslider("dco_lfo", 0, 0, 1, 0.01) : glide;      // vibrato, up to 2 semitones
pwm       = hslider("pwm", 0, 0, 1, 0.01) : glide;
pwm_mode  = nentry("pwm_mode", 0, 0, 1, 1);                    // LFO, manual
saw_on    = nentry("saw", 1, 0, 1, 1);
pulse_on  = nentry("pulse", 0, 0, 1, 1);
sub       = hslider("sub", 0, 0, 1, 0.01) : glide;
noise     = hslider("noise", 0, 0, 1, 0.01) : glide;
// HPF
hpf       = hslider("hpf[unit:Hz][scale:log]", 20, 20, 2000, 0.1);   // no smoothing: its coefficients once a block
// VCF
cutoff    = hslider("cutoff[unit:Hz][scale:log]", 3000, 50, 12000, 0.1) : glide;
q         = hslider("resonance", 1, 0.5, 10, 0.01) : glide;
vcf_env   = hslider("vcf_env", 0, 0, 1, 0.01) : glide;      // up to 7 octaves
vcf_pol   = nentry("vcf_pol", 0, 0, 1, 1);                // positive, inverted
vcf_lfo   = hslider("vcf_lfo", 0, 0, 1, 0.01) : glide;      // up to 3 octaves
vcf_kybd  = hslider("vcf_kybd", 0, 0, 1, 0.01);
// VCA
vca_mode  = nentry("vca_mode", 0, 0, 1, 1);                    // envelope, gate
level     = hslider("level", 0.4, 0, 1, 0.01) : glide;
// ENV
attack    = hslider("attack[unit:s][scale:log]", 0.005, 0.001, 3, 0.001);
decay     = hslider("decay[unit:s][scale:log]", 0.3, 0.001, 10, 0.001);
sustain   = hslider("sustain", 0.7, 0, 1, 0.01);
release   = hslider("release[unit:s][scale:log]", 0.3, 0.005, 10, 0.001);
// Chorus
chorus    = nentry("chorus", 0, 0, 3, 1);                      // off, I, II, I+II

// No floor() a sample either (a library call under -Os): phases wrap by a subtraction, the
// chorus delay splits by a cast (MESURES §390).
wrap(x) = x - (x >= 1);
phase(f) = (+(f / ma.SR) : wrap) ~ _;
tri(f) = 4 * abs(phase(f) - 0.5) - 1;
// The LFO: a triangle, faded in after its delay at each note.
lfo = tri(lfo_rate) * en.asr(lfo_delay, 1, 0.05, gate);
env = en.adsr(attack, decay, sustain, release, gate);

// What costs on the card is a transcendental A SAMPLE (powf, tanf: hundreds of cycles each): none
// here. 2^x by a cubic on x/16, squared four times (3 cents at worst over +-10 octaves); the
// filter's tan by a Pade fraction; one division for the oscillators' step (MESURES §390).
exp2(x) = y : sq : sq : sq : sq
// max(0) between the squarings: Faust would fold them into a powf(y, 16).
with { sq = _ <: * : max(0); u = x / 16 * 0.6931472; y = 1 + u * (1 + u * (0.5 + u * 0.1666667)); };
tanP(x) = x * (945 - 105 * x2 + x2 * x2) / (945 - 420 * x2 + 15 * x2 * x2) with { x2 = x * x; };

// The DCO: saws from a phasor, their steps smoothed by a polyBLEP; the pulse is the difference of
// two saws, its width set by the LFO or by hand; the sub is a square an octave below.
blep(t, n) = ba.if(t * n < 1, 2 * t * n - (t * n) * (t * n) - 1,
             ba.if((1 - t) * n < 1, ((t - 1) * n) * ((t - 1) * n) + 2 * (t - 1) * n + 1, 0));
sawAt(t, n) = 2 * t - 1 - blep(t, n);
pulseOf(t, n, w) = 0.5 * (sawAt(t, n) - sawAt(wrap(t + w), n));

vib    = dco_lfo * lfo * 2 / 12 * 0.6931472;                    // a sixth of an octave at most: 2^x ~ 1 + x + x2/2
f      = freq * ba.selectn(3, range, 0.5, 1, 2) * (1 + vib + vib * vib * 0.5);
n      = ma.SR / f : max(1);                                   // samples a period, computed once (max: kept as such)
ph     = phase(f);
width  = 0.5 - 0.45 * ba.if(pwm_mode > 0, pwm, pwm * (0.5 + 0.5 * lfo));
phSub  = phase(f / 2);
dco    = saw_on * sawAt(ph, n) + pulse_on * pulseOf(ph, n, width)
       + sub * pulseOf(phSub, n * 2, 0.5) + noise * no.noise;

// The VCF: its frequency moved by the envelope (either way), the LFO and the keyboard; a TPT
// state-variable low-pass (one division a sample), resonance as its Q.
kybd = vcf_kybd * log(freq / 261.63) / log(2);                 // freq is a slider: once a block
fc   = cutoff * exp2(vcf_env * 7 * ba.if(vcf_pol > 0, 0 - env, env) + vcf_lfo * 3 * lfo + kybd)
       : max(20) : min(0.45 * ma.SR);
svflp(fc, q) = loop ~ (_, _) : (!, !, _)
with {
  g = tanP(ma.PI * fc / ma.SR) : max(0); k = 1 / q;   // max: g kept, not spread into each division
  loop(ic1, ic2, x) = 2 * v1 - ic1, 2 * v2 - ic2, v2
  with { a1 = 1 / (1 + g * (g + k)); a2 = g * a1; a3 = g * a2;
         v3 = x - ic2; v1 = a1 * ic1 + a2 * v3; v2 = ic2 + a2 * ic1 + a3 * v3; };
};
amp = ba.if(vca_mode > 0, gate : si.smooth(ba.tau2pole(0.002)), env);

// The chorus: one modulated delay (the Juno's triangles; I+II, the fast shallow one), dry + wet.
crate  = ba.selectn(4, chorus, 0, 0.513, 0.863, 9.75);
cdepth = ba.selectn(4, chorus, 0, 0.00185, 0.00185, 0.0002);
ccentre = ba.selectn(4, chorus, 0.0035, 0.0035, 0.0035, 0.0035);
cdel   = (ccentre + cdepth * tri(crate)) * ma.SR;              // 9 to 236 samples
ci     = int(cdel); cf = cdel - ci;
cho(x) = ba.if(chorus > 0, 0.7 * (x + (1 - cf) * (x : de.delay(512, ci)) + cf * (x : de.delay(512, ci + 1))), x);

process = dco * 0.5 : fi.highpass(1, hpf) : svflp(fc, q) : *(amp * gain * level) : cho;
