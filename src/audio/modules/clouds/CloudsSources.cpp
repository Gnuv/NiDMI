// Clouds (MESURES §387): the sources of mi/, compiled as ONE unit at -O3 — Arduino builds a library at
// -Os, about 1.8 times slower (§384). The .inc are Clouds' .cc, unchanged but for their includes.
#pragma GCC optimize ("O3")
#include "mi/clouds_resources.inc"
#include "mi/clouds_correlator.inc"
#include "mi/clouds_mu_law.inc"
#include "mi/clouds_pvoc_stft.inc"
#include "mi/clouds_pvoc_frame_transformation.inc"
#include "mi/clouds_pvoc_phase_vocoder.inc"
#include "mi/clouds_granular_processor.inc"
