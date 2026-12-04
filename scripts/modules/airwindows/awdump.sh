#!/bin/bash
# awdump <Plugin>: the essentials of an Airwindows plugin for a port
d=${AIRWINDOWS:-~/old/airwindows}/plugins/LinuxVST/src/$1   # a clone of github.com/airwindows/airwindows
echo "=== $1 state"; sed -n '/^private:/,/^};/p' $d/$1.h | grep -v "^\s*$\|_programName\|std::set\|fpd\|//default"
echo "=== init"; awk "/::$1\(audioMaster/,/_canDo/" $d/$1.cpp | grep -v "fpd\|_canDo\|^\s*//\|^\s*$\|AudioEffectX\|^{" 
echo "=== display"; grep -n "case kParam.*\(2string\|vst_strncpy\)" $d/$1.cpp | sed 's/^[0-9]*://;s/kVstMaxParamStrLen//'
echo "=== process"; sed -n '/processReplacing/,/^}/p' $d/${1}Proc.cpp | grep -v "^\s*$\|fpd[LR] ^= fpd\|5.5e-36\|1.18e-17\|frexpf\|^\s*//\|in1++\|in2++\|out1++\|out2++\|float\* \(in\|out\)[12]" 
