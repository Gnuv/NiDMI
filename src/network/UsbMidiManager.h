#pragma once

#include <Arduino.h>

// USB MIDI seulement pour ESP32-S3 avec USB-OTG activé
#if defined(CONFIG_IDF_TARGET_ESP32S3) || defined(ARDUINO_ESP32S3_DEV) || defined(ARDUINO_ESP32S3)
#define NIDMI_USB_MIDI_SUPPORTED
#endif

#ifdef NIDMI_USB_MIDI_SUPPORTED
#ifndef NIDMI_USB_MIDI_ENABLED_AT_COMPILE_TIME
/** 1 = USB-MIDI initialisé au boot ; 0 = désactivé (série USB plus simple pour le dev). */
#define NIDMI_USB_MIDI_ENABLED_AT_COMPILE_TIME 1
#endif
#endif

/** Vrai si le firmware a été compilé avec USB-MIDI activé au boot (S3 uniquement). */
inline bool nidmi_usb_midi_enabled_at_compile_time() {
#if defined(NIDMI_USB_MIDI_SUPPORTED) && (NIDMI_USB_MIDI_ENABLED_AT_COMPILE_TIME)
    return true;
#else
    return false;
#endif
}

#ifdef NIDMI_USB_MIDI_SUPPORTED
#include <USB.h>
#if NIDMI_USB_MIDI_ENABLED_AT_COMPILE_TIME
#include <USBMIDI.h>
#endif
#endif

/**
 * @brief Gestionnaire USB MIDI
 * 
 * Cette classe gère la communication MIDI via USB.
 * Disponible uniquement sur ESP32-S3 avec USB-OTG activé (CONFIG_SOC_USB_OTG_SUPPORTED=y).
 */
class UsbMidiManager {
public:
    // (canal 1..16, note/controleur, velocite/valeur)
    typedef void (*HookNote)(uint8_t, uint8_t, uint8_t);
    typedef void (*HookCC)(uint8_t, uint8_t, uint8_t);
    typedef void (*HookBend)(uint8_t, int16_t);       // (channel, bend -8192..8191)
    typedef void (*HookByte)(uint8_t);                // a real-time byte: 0xF8 the clock, 0xFA start…
    typedef void (*HookValue)(uint8_t, uint8_t);      // (channel, pressure | program)

private:
#if defined(NIDMI_USB_MIDI_SUPPORTED) && NIDMI_USB_MIDI_ENABLED_AT_COMPILE_TIME
    USBMIDI* usbMidi;
    bool usbInitialized;
#endif
    bool isStarted;
    bool available; // USB disponible

    // Hooks d'ENTREE. Le MIDI USB etait jusqu'ici uniquement SORTANT : update()
    // portait le commentaire « peut etre ajoute plus tard pour la reception ».
    // Meme forme que les hooks RTP-MIDI de NiDMIServer, pour que le cablage se
    // lise pareil des deux cotes.
    HookNote onNoteOn = nullptr;
    HookNote onNoteOff = nullptr;
    HookCC   onControlChange = nullptr;
    HookCC   onPolyTouch = nullptr;      // (channel, note, pressure): the pressure of a pad (§210)
    HookBend  onPitchBend = nullptr;     // the other messages of a controller (§222)
    HookValue onChannelPressure = nullptr;
    HookValue onProgramChange = nullptr;
    HookByte  onRealtime = nullptr;
    
public:
    UsbMidiManager();
    ~UsbMidiManager();
    
    // Initialisation
    bool begin();
    void stop();

    /* L'ENTREE, traitee par MidiTask des qu'elle arrive (MESURES §170) :
     * attend au plus `attente` le premier message, traite tout ce qui est la,
     * rend vrai si elle a traite quelque chose. Voir « L'ENTREE MIDI USB,
     * TRAITEE DES QU'ELLE ARRIVE » dans le .cpp.
     * `budgetUs`: past it, what is left stays in the queue, in its order, for the next call — messages that
     * keep coming must not hold the task's turn, the sensors' and the scripts' clock. One message at least. */
    bool traiterEntree(TickType_t attente, uint32_t budgetUs = UINT32_MAX);
    /* The TRS input (DinMidi, §348): a USB-MIDI packet of cable 1 into the same queue, from its
     * own task. False while only the USB's reserve is left: the caller waits, it drops nothing. */
    static bool injectFromDin(uint32_t paquet);
    
    // Envoi MIDI
    void sendNoteOn(uint8_t channel, uint8_t note, uint8_t velocity);
    void sendNoteOff(uint8_t channel, uint8_t note, uint8_t velocity);
    void sendControlChange(uint8_t channel, uint8_t control, uint8_t value);
    void sendProgramChange(uint8_t channel, uint8_t program);
    void sendPitchBend(uint8_t channel, int bend);
    void sendAftertouch(uint8_t channel, uint8_t pressure);
    void sendKeyPressure(uint8_t channel, uint8_t note, uint8_t pressure);
    void sendClock();
    void sendStart();
    void sendStop();
    void sendContinue();
    
    // Reception : brancher ce que devient une note entrante. Sans ces hooks,
    // traiterEntree() lit les paquets et les jette.
    void setMidiInputHooks(HookNote noteOn, HookNote noteOff, HookCC cc) {
        onNoteOn = noteOn; onNoteOff = noteOff; onControlChange = cc;
    }
    /* Polyphonic aftertouch — a pad's pressure (§210). It was read and dropped. */
    void setPolyTouchHook(HookCC polyTouch) { onPolyTouch = polyTouch; }
    /* Pitch bend, channel pressure, program change (§222): read and dropped until then. */
    void setOtherInputHooks(HookBend bend, HookValue pressure, HookValue program) {
        onPitchBend = bend; onChannelPressure = pressure; onProgramChange = program;
    }

    void setRealtimeHook(HookByte realtime) { onRealtime = realtime; }

    // État de connexion
    bool isConnected() const;
    bool isInitialized() const { return isStarted; }
    bool isSupported() const;

    /** La sortie USB ne perd rien (voir « LA SORTIE MIDI USB NE PERD RIEN »
     *  dans le .cpp) : ce qu'elle a fait, pour /api/diag/reservoirs. */
    struct StatsSortie {
        uint32_t envoyes;     // paquets remis a TinyUSB
        uint32_t attentes;    // tours ou la file de TinyUSB (16 messages) etait pleine
        uint32_t debordes;    // refuses par NOTRE file pleine (rattrapes par la reconciliation)
        uint32_t sansHote;    // non remis : USB non monte, ou en veille
        uint32_t relaches;    // note-off emis par la reconciliation
        uint16_t fileMax;     // remplissage maximal vu de notre file
        uint16_t capacite;
    };
    static void statsSortie(StatsSortie& s);
    static void reinitStatsSortie();

    /** L'entree (§170) : ce que chaque message a attendu, de son arrivee par
     *  l'USB a son traitement. Pour /api/diag/gigue. */
    struct StatsEntree {
        uint32_t messages;     // messages traites
        uint32_t attenteMax;   // pire attente, en µs
        uint32_t attenteMoy;   // attente moyenne, en µs
        uint32_t retards1ms;   // messages qui ont attendu plus d'1 ms
        uint32_t retards5ms;   // ... plus de 5 ms
        uint32_t retenues;     // fois ou notre file pleine a laisse l'hote attendre
        uint16_t fileMax;      // remplissage maximal vu de notre file
        uint16_t capacite;
    };
    static void statsEntree(StatsEntree& s);
    static void reinitStatsEntree();

    /** Un geste TENU est-il passe par l'USB, dans un sens ou dans l'autre,
     *  depuis le demarrage ? Jamais remis a zero. Tenu : ce dont la perte
     *  laisse un etat bloque — une note (son note-off perdu, la note sonne
     *  pour toujours), le pitch bend (son retour au centre), une pedale
     *  (CC 64 a 69 : maintien, sostenuto...). Un CC continu, un program
     *  change, une pression n'y comptent pas : le suivant corrige le perdu —
     *  un potentiometre qui gresille en envoie dix par seconde, et bloquait
     *  la relance pour rien. C'est ce qui autorise la relance du cable au
     *  demarrage (MESURES §183), qui coupe le MIDI USB une a deux secondes. */
    static bool tenuDepuisDemarrage();

    /** Banc (POST /api/diag/midi-rafale) : un accord de `notes` notes, toutes
     *  les note-on puis toutes les note-off, d'un seul coup. `direct` rejoue
     *  l'ANCIEN chemin — ecriture directe dans la file de TinyUSB, retour
     *  ignore — pour mesurer ce qu'il perdait, dans le meme demarrage. */
    void rafaleBanc(uint16_t notes, uint8_t canal, uint8_t velocite, bool direct);

private:
    bool isUsbOtgEnabled() const;
};
