// Follower (Faust) - Utility family: the audio becomes control (MESURES §296, §380). Transparent: what
// comes in goes out untouched. On the way, the sum of both sides is measured and SAID to the scripts'
// bus - r("follower.env"), r("follower.peak") - for retroactive mapping (a CC, a parameter of
// another block). Its bargraphs are its outputs: the card reads them after each block and the loop
// publishes them; the browser does the same from its worklet.
import("stdfaust.lib");
attack  = hslider("attack[unit:s][scale:log]", 0.01, 0.001, 1, 0.001);
release = hslider("release[unit:s][scale:log]", 0.2, 0.005, 5, 0.001);
// The envelope: the RMS (the square averaged over 10 ms - smoothed with attack and release, it
// followed the square's peaks and read 0.47 for a sine of 0.5), then its attack and release (0..1).
rms(x)  = x * x : si.smooth(ba.tau2pole(0.01)) : max(0) : sqrt;
env(x)  = rms(x) : si.onePoleSwitching(attack, release) : min(1) : hbargraph("env", 0, 1);
// The peak: instant attack, the same release (0..1).
peak(x) = abs(x) : an.amp_follower(release) : min(1) : hbargraph("peak", 0, 1);
process(l, r) = attach(l, env(m)), attach(r, peak(m)) with { m = (l + r) * 0.5; };
