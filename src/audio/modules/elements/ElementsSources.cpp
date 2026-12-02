// Elements (MESURES §386): the sources of mi/, compiled as ONE unit at -O3 — Arduino builds a library
// at -Os, about 1.8 times slower (§384). The .inc are Elements' .cc, unchanged but for their includes.
#pragma GCC optimize ("O3")
#include "mi/elements_resources.inc"
#include "mi/elements_exciter.inc"
#include "mi/elements_multistage_envelope.inc"
#include "mi/elements_ominous_voice.inc"
#include "mi/elements_resonator.inc"
#include "mi/elements_string.inc"
#include "mi/elements_tube.inc"
#include "mi/elements_voice.inc"
#include "mi/elements_part.inc"
