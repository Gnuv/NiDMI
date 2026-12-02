/* RINGS' SOURCES, COMPILED -O3 (MESURES §384): mi/*.inc are Rings' own .cc files, untouched but for the
 * includes (RingsModule.h). Arduino compiles a library -Os, measured 1.8 times slower on the S3 (the DSP
 * bench, banc-dsp-s3); at -Os Rings took 107 % of core 1. One translation unit, the pragma first, like
 * every DSP kernel of the card (sfz16.c, Effects.cpp). */
#pragma GCC optimize ("O3")
#include "mi/rings_resources.inc"
#include "mi/rings_fm_voice.inc"
#include "mi/rings_resonator.inc"
#include "mi/rings_string.inc"
#include "mi/rings_part.inc"
