#pragma once
/* THE ORDER ON CORE 1, said once (Gaël, 13/12: "the highest priority is the audio; then the MIDI over USB, as
 * stable as possible, the least jitter and latency; then everything else").
 *
 * Above the audio, only ESP-IDF's ipc1 (24): flash writes and cross-core calls need it.
 * usbd carried the USB MIDI and the cable's network at 24, above the audio: each tab open over the cable cut the
 * render ~1 ms per block (MESURES §474). It now waits for the audio's block, at most one render.
 * Core 0 keeps its own order (sensors 20, MIDI 19, TCP/IP 18): see MESURES §149, §172. */
#include <freertos/FreeRTOS.h>

namespace TaskPriority {
constexpr UBaseType_t CUE_SWITCH   = 24;   // loopTask, for the 2-3 ms after a cue's switch (§505): at the audio's own level
                                           // it was not elected again once a lock had made it wait
constexpr UBaseType_t AUDIO        = 23;   // the audio task (AudioEngine)
constexpr UBaseType_t USBD         = 22;   // TinyUSB's task: USB MIDI in, the cable's network (pinned by nidmi-core)
constexpr UBaseType_t USB_MIDI_OUT = 21;   // usbmidi_tx, the USB MIDI output pump (UsbMidiManager)
constexpr UBaseType_t USB_EVENTS   = 20;   // Arduino's arduino_usb_events loop, unpinned (was 24)
constexpr UBaseType_t LOOP         = 10;   // loopTask: the cue sequencer, RTP-MIDI and OSC in (§172)
constexpr UBaseType_t WEB          = 9;    // async_tcp
constexpr UBaseType_t ELECTION     = 5;    // the election guard (AudioEngine, §161)
}  // namespace TaskPriority
