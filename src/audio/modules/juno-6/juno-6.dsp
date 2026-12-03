// Juno-6 (Faust) - Subtractive family. One voice of the Roland Juno-6, its whole front panel:
// LFO (rate, delay), DCO (range, LFO, PWM and its source, saw, pulse, sub, noise), HPF, VCF
// (frequency, resonance, envelope and its polarity, LFO, keyboard), VCA (envelope or gate, level),
// ENV (A D S R), and the chorus (off, I, II, I+II) - in mono, after the voice, as the voice is
// what the card plays `voices` times.
// freq, gate, gain are the note (the Faust convention, MESURES §378).
import("stdfaust.lib");

freq    = hslider("freq", 440, 20, 20000, 0.01);
gate    = button("gate");
gain    = hslider("gain", 0.5, 0, 1, 0.01);

// LFO
lfo_rate  = hslider("lfo_rate[unit:Hz][scale:log]", 3, 0.1, 20, 0.01);
lfo_delay = hslider("lfo_delay[unit:s]", 0, 0, 3, 0.01);
// DCO
range     = nentry("range", 1, 0, 2, 1);                       // 16' 8' 4'
dco_lfo   = hslider("dco_lfo", 0, 0, 1, 0.01) : si.smoo;      // vibrato, up to 2 semitones
pwm       = hslider("pwm", 0, 0, 1, 0.01) : si.smoo;
pwm_mode  = nentry("pwm_mode", 0, 0, 1, 1);                    // LFO, manual
saw_on    = nentry("saw", 1, 0, 1, 1);
pulse_on  = nentry("pulse", 0, 0, 1, 1);
sub       = hslider("sub", 0, 0, 1, 0.01) : si.smoo;
noise     = hslider("noise", 0, 0, 1, 0.01) : si.smoo;
// HPF
hpf       = hslider("hpf[unit:Hz][scale:log]", 20, 20, 2000, 0.1) : si.smoo;
// VCF
cutoff    = hslider("cutoff[unit:Hz][scale:log]", 3000, 50, 12000, 0.1) : si.smoo;
q         = hslider("resonance", 1, 0.5, 10, 0.01) : si.smoo;
vcf_env   = hslider("vcf_env", 0, 0, 1, 0.01) : si.smoo;      // up to 7 octaves
vcf_pol   = nentry("vcf_pol", 0, 0, 1, 1);                // positive, inverted
vcf_lfo   = hslider("vcf_lfo", 0, 0, 1, 0.01) : si.smoo;      // up to 3 octaves
vcf_kybd  = hslider("vcf_kybd", 0, 0, 1, 0.01);
// VCA
vca_mode  = nentry("vca_mode", 0, 0, 1, 1);                    // envelope, gate
level     = hslider("level", 0.4, 0, 1, 0.01) : si.smoo;
// ENV
attack    = hslider("attack[unit:s][scale:log]", 0.005, 0.001, 3, 0.001);
decay     = hslider("decay[unit:s][scale:log]", 0.3, 0.001, 10, 0.001);
sustain   = hslider("sustain", 0.7, 0, 1, 0.01);
release   = hslider("release[unit:s][scale:log]", 0.3, 0.005, 10, 0.001);
// Chorus
chorus    = nentry("chorus", 0, 0, 3, 1);                      // off, I, II, I+II

// The LFO: a triangle, faded in after its delay at each note.
lfo = os.lf_triangle(lfo_rate) * en.asr(lfo_delay, 1, 0.05, gate);
env = en.adsr(attack, decay, sustain, release, gate);

// The DCO: saws from a phasor, their steps smoothed by a polyBLEP; the pulse is the difference of
// two saws, its width set by the LFO or by hand; the sub is a square an octave below.
blep(t, dt) = ba.if(t < dt, 2 * (t / dt) - (t / dt) * (t / dt) - 1,
              ba.if(t > 1 - dt, ((t - 1) / dt) * ((t - 1) / dt) + 2 * (t - 1) / dt + 1, 0));
sawAt(t, dt) = 2 * t - 1 - blep(t, dt);
pulseOf(t, dt, w) = 0.5 * (sawAt(t, dt) - sawAt(ma.frac(t + w), dt));

f      = freq * ba.selectn(3, range, 0.5, 1, 2) * pow(2, dco_lfo * lfo * 2 / 12);
dt     = f / ma.SR;
ph     = os.phasor(1, f);
width  = 0.5 - 0.45 * ba.if(pwm_mode > 0, pwm, pwm * (0.5 + 0.5 * lfo));
phSub  = os.phasor(1, f / 2);
dco    = saw_on * sawAt(ph, dt) + pulse_on * pulseOf(ph, dt, width)
       + sub * pulseOf(phSub, dt / 2, 0.5) + noise * no.noise;

// The VCF: its frequency moved by the envelope (either way), the LFO and the keyboard.
fc  = cutoff * pow(2, vcf_env * 7 * ba.if(vcf_pol > 0, 0 - env, env) + vcf_lfo * 3 * lfo
                    + vcf_kybd * log(freq / 261.63) / log(2))
      : max(20) : min(0.45 * ma.SR);
amp = ba.if(vca_mode > 0, gate : si.smooth(ba.tau2pole(0.002)), env);

// The chorus: one modulated delay (the Juno's triangles; I+II, the fast shallow one), dry + wet.
crate  = ba.selectn(4, chorus, 0, 0.513, 0.863, 9.75);
cdepth = ba.selectn(4, chorus, 0, 0.00185, 0.00185, 0.0002);
ccentre = ba.selectn(4, chorus, 0.0035, 0.0035, 0.0035, 0.0035);
cho(x) = ba.if(chorus > 0, 0.7 * (x + de.fdelay(512, (ccentre + cdepth * os.lf_triangle(crate)) * ma.SR, x)), x);

process = dco * 0.5 : fi.highpass(1, hpf) : fi.resonlp(fc, q, 1) : *(amp * gain * level) : cho;
