#pragma once
#include <math.h>   // NAN
#include <Arduino.h>

// Forward declaration
class MidiSender;

// 1. The registry: every name a script publishes by s() and reads by r(), with its value.
/* 256 names of up to 31 characters (MESURES §349). It was 32 names of 15, in internal RAM: the
 * card's sys.* names took up to 21 of them, a longer name was cut to 15 (« potentiometre_1 » and
 * « potentiometre_2 » became ONE entry), and a 33rd name was dropped without a word. Now in PSRAM
 * (9 Ko of names, 1 Ko of index), found by a hash, never by walking the list. A name too long,
 * or one more than the registry holds, is REFUSED and SAID: the console names it once, and
 * /api/diag/registre counts the refusals. Names are never removed: a slot once taken stays.
 *
 * update() writes under the scripts' lock (MappingEngine::Verrou); get() and has() read without
 * it — an entry is written whole before the index points at it. */
class FluxRegistry {
public:
    static constexpr int CAPACITY = 256;
    static constexpr int NAME_LENGTH = 31;          // characters, the terminating zero not counted

    static void update(const char* name, float val);
    static float get(const char* name);
    static bool has(const char* name);

    /* For the diagnostics: the entries in the order they came. */
    static int count();
    static const char* nameAt(int i);
    static float valueAt(int i);
    static uint32_t refusedFull();
    static uint32_t refusedLong();
    /* For the loop: true once per NEW refused name (the same name refused again is counted, not
     * said again); `out` gets it (cut to n - 1), `full` says why. */
    static bool takeRefusal(char* out, size_t n, bool& full);
};

// 2. Le Moteur : Découpe et exécute le script segment par segment
class MappingEngine {
public:
    /* ── LE VERROU DES SCRIPTS (MESURES §170) ─────────────────────────────
     * Un script s'executait dans quatre taches, sur deux coeurs : MidiTask
     * (horloge, broches, differes, MIDI USB), async_tcp (notes de l'app,
     * scripts remplaces, essais), loopTask (OSC, cues). Rien ne les separait.
     * Or elles partagent la file des reprises — seize places qui pointent le
     * TEXTE des scripts — et, pour les maillons map, ce texte lui-meme : un
     * script remplace par l'app pendant qu'une note le traversait sur l'autre
     * coeur rendait la memoire qu'elle lisait.
     *
     * Un seul verrou, RECURSIF : pris ici (executer, les differes, le bus) et
     * par MidiRouter autour de sa chaine — on ne remplace un maillon que quand
     * personne ne l'execute. Un mutex FreeRTOS, a HERITAGE de priorite : si
     * MidiTask (19) attend le serveur web (10) qui remplace un script, celui-ci
     * passe au rang du MIDI le temps de finir, une affectation de chaine. On
     * n'y fait aucune entree-sortie : un fichier se lit AVANT de le prendre, et
     * les sorties d'un script s'emettent APRES l'avoir rendu.
     * Sur le poste (banc de conformite, un seul fil), il ne fait rien. */
    class Verrou {
    public:
        Verrou();
        ~Verrou();
        Verrou(const Verrou&) = delete;
        Verrou& operator=(const Verrou&) = delete;
    };

    // Etat d'UN pipeline, d'un evenement au suivant : toggle, counter, seq,
    // l'index retenu par sel pour map, lp, drunk, hysteresis, change.
    //
    // Il est PUBLIC et fourni par l'appelant parce qu'il n'y a pas un seul
    // script sur la carte : le script MIDI d'un cote, celui de chaque composant
    // de l'autre. Un tableau interne unique les ferait se marcher dessus — le
    // compteur d'un bouton avancerait quand une note arrive.
    struct Etat {
        int16_t selIdx   = -1;
        int8_t  toggle   = 0;
        int8_t  hyst     = 0;
        int16_t seq      = -1;
        float   compteur = NAN;    // NAN = jamais initialise
        float   drunk    = NAN;
        float   lp       = NAN;
        float   change   = NAN;
        uint32_t metroProchain = 0;      // date du prochain bang
        bool     metroArme     = false;  // faux tant que le premier tick n'a pas planifie
        uint32_t debounceDernier = 0;    // date du dernier passage de debounce()
        /* La position COURANTE du glissando de lag(). Elle survit au glissando
         * lui-meme — c'est d'elle que repart le suivant. Les parametres du
         * glissando en cours (depart, cible, duree) vivent dans la reprise :
         * un glissando est une tache qui passe, pas une propriete du pipeline,
         * et 256 etats n'ont pas a payer pour seize taches. */
        float    lagCur = NAN;           // NAN = jamais glisse
        int8_t   mnNote = -1;            // note tenue par makenote() en bascule
                                         // (-1 = aucune)
        void reinitialiser() { *this = Etat(); }
    };

    // ── Capteurs ────────────────────────────────────────────────────────────
    // Un potentiometre, un bouton, un joystick. Le script n'y est PAS declenche
    // par un message MIDI : on execute avec un evenement SANS famille, si bien
    // que seules les sources qui repondent a tout — r("nom"), f(x), i(x), un
    // litteral — tirent. C'est exactement le modele du moteur web, ou un
    // capteur publie dans le registre et le script le lit.
    //
    // La valeur est publiee sous le nom du composant ET sous « in », pour qu'un
    // composant sans nom reste scriptable :  r("in") : *(2) : ctl.out(1,74) ;
    //
    // Ici, contrairement au MIDI entrant, un verbe .out EMET vraiment : un
    // capteur produit du MIDI, il n'en transforme pas.
    // `brut` : la lecture du capteur dans sa RESOLUTION NATIVE, celle que lit
    // raw.in(). NAN (le defaut) signifie « rien de plus fin que `valeur` » —
    // le cas d'un contact, qui n'a que 0/1.
    static void executerCapteur(const char* script, const float* valeurs,
                                int nValeurs, MidiSender* midi_sender,
                                Etat* etats = nullptr, int nEtats = 0,
                                const float* bruts = nullptr,
                                const char* origine = nullptr);
    // Commodite pour les composants a UNE valeur — la plupart.
    static void executerCapteur(const char* script, float valeur,
                                MidiSender* midi_sender,
                                Etat* etats = nullptr, int nEtats = 0,
                                float brut = NAN, const char* origine = nullptr);



    // ── Traitement d'un EVENEMENT MIDI ENTRANT ──────────────────────────────
    // execute() ci-dessus prend une seule valeur flottante : c'est le modele des
    // CAPTEURS (un potentiometre, un bouton). Un message MIDI porte plusieurs
    // champs, et un script peut en EMETTRE PLUSIEURS — deux pipelines qui
    // repondent au meme evenement, un sel() qui eclate un accord. La sortie est
    // donc une LISTE, comme dans le moteur web (outEvents) : n'en garder qu'une
    // seule etait une simplification qui se voyait des le premier script a deux
    // pipelines.
    /* Les ENTRÉES d'un composant, portées PAR VALEUR dans l'événement.
     * Par valeur et non par pointeur : une reprise différée (del, makenote)
     * garde une copie de l'événement et la rejoue plus tard — des pointeurs
     * vers la pile de l'appelant seraient alors pendants. Quatre suffisent aux
     * composants d'aujourd'hui (un joystick trois axes en use trois) ; la
     * constante bougera le jour où l'un en demandera davantage. */
    static const int MAX_INLETS = 4;

    static const int MAX_ADRESSE_OSC = 40;
    static const int MAX_ARGS_OSC_SUP = 3;   // en plus de `reel`, la valeur courante

    struct Evenement {
        /* `Tick` : le battement d'horloge. C'est lui qui fait tourner les
         * pipelines dont la source n'attend aucun MIDI — metro(), loadbang().
         * Sans lui, un script sans note.in() ne s'executait jamais sur la
         * carte, et deux scripts ne pouvaient pas se parler par le registre
         * (MESURES.md §57). */
        enum Type { Aucun, NoteOn, NoteOff, Cc, Bend, Touch, PolyTouch, Pgm,
                    Tick,    // battement d'horloge : fait tourner metro()
                    Init,    // une fois apres un chargement : fait tourner loadbang()
                    Osc,     // un message OSC entrant : fait tourner osc.in()
                    Capteur };  // un composant : fait tourner in() / inlet()
        Type    type     = Aucun;
        uint8_t canal    = 0;    // 1..16 (0 = inconnu)
        uint8_t a        = 0;    // note | numero de CC | note (polytouch) | programme
        uint8_t b        = 0;    // velocite | valeur de CC | pression
        int16_t valeur14 = 0;    // pitch bend, -8192..8191
        /* OSC entrant : l'adresse, et le PREMIER argument. Le moteur de
         * reference ne donne au pipeline que celui-la ; les suivants ne sont
         * pas adressables, faute de syntaxe pour les nommer. */
        char    adresse[MAX_ADRESSE_OSC] = {0};
        float   reel     = 0;
        /* Ce que le composant donne à ce tour. `inlets` à l'échelle MIDI,
         * `raws` dans la résolution native du capteur. in(n) et raw.in(n) les
         * lisent ; ils ne passent PAS par le registre, qui est un bus PARTAGÉ
         * et ne doit contenir que ce qu'on y a mis expressément. */
        /* QUI execute ce script. « pin:5 », « map:2 », « essai ». Portee par
         * l'evenement plutot que passee en parametre : elle suit ainsi les
         * REPRISES DIFFEREES, si bien qu'un print() derriere un del() reste
         * attribue a la broche qui l'a declenche. Sans elle, la carte disait ce
         * qu'elle imprimait sans jamais dire qui — et l'app attribuait tout au
         * bloc map, y compris les print() des broches. */
        char    origine[12] = {0};
        float   inlets[MAX_INLETS] = {0, 0, 0, 0};
        float   raws[MAX_INLETS]   = {0, 0, 0, 0};
        uint8_t nInlets  = 0;
        uint32_t instant = 0;    // millis() — n'a de sens que pour Tick
        /* What the clock source that fired says to a sequencer after it: how long a step lasts (0: it does not know),
         * and, behind clock() and grid(), WHICH step this is. Kept through a del(). */
        uint32_t step = 0;
        float    stepMs = 0;
        bool     stepGiven = false;
    };

    /* Longueur d'une adresse OSC. Choisie sur MESURE :
     * la tache MIDI garde 6204 octets de pile libres, et un tableau de seize
     * sorties elargi lui en coute environ 750. « /composition/piste/3/volume »
     * tient dans 40. Au-dela, le message est REFUSE — jamais tronque, sans quoi
     * il partirait vers une autre adresse que celle qu'on a ecrite. */
    struct Sortie {
        enum Type { Note, NoteOff, Cc, Bend, Touch, PolyTouch, Pgm, Print, Osc };
        Type    type     = Note;
        uint8_t canal    = 1;
        uint8_t a        = 0;    // note | numero de CC | note
        uint8_t b        = 0;    // velocite | valeur
        int16_t valeur14 = 0;    // pitch bend
        float   reel     = 0;    // print() et osc : la valeur telle quelle
        /* osc.out : l'adresse, les arguments FROIDS qui suivent la valeur
         * courante, et l'octet d'hote optionnel (0 = la cible configuree). */
        char    adresse[MAX_ADRESSE_OSC] = {0};
        float   argsSup[MAX_ARGS_OSC_SUP] = {0, 0, 0};
        uint8_t nArgsSup = 0;
        uint8_t hote     = 0;
        uint8_t tag      = 0xFF; // who a deferred emission is for (setTag, §221); 0xFF: nobody said
    };

    // Seize : deux pipelines qui emettent chacun un accord de quatre notes, et
    // il reste de la marge. Au-dela on ecrete plutot que de deborder — un
    // script qui emet seize evenements sur une seule note entrante est une
    // erreur d'ecriture, pas un cas a servir.
    static const int MAX_SORTIES = 16;
    /* Pipelines qu'un script map peut porter avec un etat PROPRE. C'etait une
     * constante privee du moteur (le tableau global) ; elle devient publique
     * parce que chaque emplacement de script doit dimensionner le sien. */
    static const int MAX_PIPELINES_SCRIPT = 12;


    // Execute le script sur un evenement.
    //   sorties/max : la liste a remplir ; renvoie le NOMBRE d'evenements emis.
    //   traite      : vrai si au moins un pipeline dont la SOURCE correspond au
    //                 genre de l'evenement s'est DECLENCHE. C'est ce qui permet
    //                 a l'appelant de distinguer « le script a pris cet
    //                 evenement en charge et a choisi de le taire » de « le
    //                 script ne parle pas de ce genre-la, laisse-le passer ».
    //                 Meme regle que le moteur web (noteHandled/ccHandled) : un
    //                 filtre qui ne correspond PAS (ctl.in(5) sur le canal 1) ne
    //                 prend rien en charge, l'evenement passe.
    // etats/nEtats : l'etat par pipeline. nullptr = le tableau interne, celui du
    // script MIDI. Un composant passe le sien.
    // horsLigne : cet appel SIMULE, il ne pilote pas la carte. Ses verbes de
    //              temps tiennent leur propre file et leur propre horloge, que
    //              la boucle MIDI ne vide jamais. Sans ca, la route d'essai
    //              deposait ses differes dans la file VIVANTE : ils partaient
    //              en MIDI reel et ne revenaient jamais a l'essai.
    // prochainUtile (battement seulement) : l'instant avant lequel un
    //              battement ne fera RIEN pour ce script et ces etats — le plus
    //              proche metro() du (MESURES §170). Loin dans le futur s'il n'a
    //              pas de metro() actif. Voir « A QUOI UN SCRIPT REPOND ».
    static int executer(const char* script, const Evenement& evt,
                        Sortie* sorties, int max, bool& traite,
                        Etat* etats = nullptr, int nEtats = 0,
                        bool horsLigne = false, uint32_t* prochainUtile = nullptr);

    /* ── A QUOI UN SCRIPT REPOND (MESURES §170) ────────────────────────────
     * L'interpreteur relit le TEXTE du script a chaque execution — 300 a
     * 400 µs sur la carte, quel que soit l'evenement. Et il etait appele pour
     * TOUT : transpose.nms (note.in) a chaque battement d'horloge et a chaque
     * CC, un script a metro() a chaque note et a chaque battement, meme
     * quand son metro n'etait pas du. Une note entrante traversait ainsi
     * deux scripts pour rien : 900 µs.
     *
     * Un script ne peut repondre qu'aux evenements que ses SOURCES (le
     * premier segment de chaque pipeline) acceptent. evenementsDuScript() rend
     * ce masque — un bit par Evenement::Type, masqueDe() — calcule une fois,
     * quand le script change. Il est CALQUE sur evaluerSource() : le banc de
     * conformite (hardware/bench/nms) verifie sur tout son corpus qu'un
     * evenement ecarte par le masque ne produit rien, et qu'un battement
     * anterieur a prochainUtile non plus. Toucher a l'un sans l'autre fait
     * echouer le banc. */
    static uint16_t evenementsDuScript(const char* script);
    static uint16_t masqueDe(Evenement::Type t) { return (uint16_t)(1u << (unsigned)t); }

    /* Le BATTEMENT D'HORLOGE : fait tourner les pipelines qui n'attendent aucun
     * MIDI. `Tick` (avec l'instant en millis) tire metro() ; `Init`, envoye une
     * fois apres un chargement, tire loadbang(). C'est la reponse du langage a
     * « que se passe-t-il quand il n'y a pas de note.in() ? » — heritage assume
     * d'un DSL passe de script MIDI a script generaliste (DMX, OSC...). */
    static void battre(const char* script, Evenement::Type type, uint32_t instant,
                       MidiSender* sender, Etat* etats = nullptr, int nEtats = 0,
                       const char* origine = nullptr, uint32_t* prochainUtile = nullptr);

    /* Un message OSC ENTRANT : fait tourner osc.in(). Meme office que battre()
     * pour l'horloge — le moteur fabrique l'evenement, execute et emet. Un
     * evenement OSC n'a pas de PASSAGE : rien ne ressort si aucun pipeline ne
     * l'ecoute, contrairement a un message MIDI qu'un script ne doit pas
     * avaler. C'est le moteur de reference qui en decide ainsi. */
    static void battreOsc(const char* script, const char* adresse, float valeur,
                          MidiSender* sender, Etat* etats = nullptr, int nEtats = 0,
                          const char* origine = nullptr);

    /* Les VERBES DE TEMPS — del(), et bientot makenote(), lag(), ramp() — ne
     * rendent pas leur valeur tout de suite : ils la mettent de cote et l'aval
     * du pipeline est rejoue plus tard. C'est ici qu'on vide cette file, une
     * fois par battement, pour TOUS les scripts a la fois.
     * `viderDifferes(script)` oublie les reprises d'un script donne — a appeler
     * quand son texte est libere, sinon on rejouerait sur de la memoire rendue.
     * Sans argument : tout oublier. */
    static void battreDifferes(uint32_t maintenant, MidiSender* sender);
    /* When the next del() or makenote() falls due, ms; false: none waits. A lag() or a ramp() has no date: it moves at
     * each turn of the caller. */
    static bool prochainDiffere(uint32_t maintenant, uint32_t& echeance);
    /* Variante qui REMPLIT une liste au lieu d'emettre : le banc de conformite
     * n'a pas de MidiSender, et c'est lui qui prouve ces verbes. */
    static int  battreDifferes(uint32_t maintenant, Sortie* sorties, int max,
                               bool horsLigne = false);
    /* The notes a script held are closed, said by the next turn; `silent`: forgotten (a bench starts again). */
    static void viderDifferes(const char* script = nullptr, bool silent = false);

    /* THE SEQUENCERS OF A SCRIPT (ScriptSequencers.h). Their settings: the texts of SequencerCore.h one after the other, given to
     * the place the script runs in — `etats`, the states it is run with (nullptr: the engine's own). Copied. They may come before
     * the script or while it plays, and are kept when the script changes; "" or nullptr takes them away. */
    static void setSequencers(const Etat* etats, const char* texts);
    static void forgetSequencers(const Etat* etats);        // the place itself goes
    /* THE SAME, FOR THE ONES NAMED ONLY, while they play (a hand on the faceplate): read aside, then swapped between two steps. The
     * others keep what a script turned in them. `where` is asked under the scripts' lock. A text of its first line alone gives the settings of a new one. False, with the line
     * and the reason: nothing has changed. */
    static bool changeSequencers(const std::function<const Etat*()>& where, const char* texts, String& why);
    static void sequencerTexts(const Etat* etats, String& out);
    static bool namesSequencer(const char* script) { return script && strstr(script, ".seq("); }
    static void holdSequencers();                           // STOP, PAUSE: what had not begun does not; what sounds ends in its time

    /* L'OCCUPATION de cette file, qui est le SEUL reservoir qu'on ne puisse pas
     * dimensionner a la configuration : le nombre de del() et de lag()
     * simultanes depend de ce qui se joue, pas de ce qu'on a pousse. Elle est
     * de plus GLOBALE — broches, emplacements de scripts map et cues y puisent
     * ensemble. La saturation ne laissait qu'une ligne sur le port serie ;
     * elle se compte maintenant. */
    static void statsReprises(uint16_t& enCours, uint16_t& maxVu,
                              uint32_t& refus, uint16_t& capacite);
    static void reinitStatsReprises();

    // Efface l'etat par pipeline (toggle, counter, seq, sel/map, lp, drunk...).
    // A appeler quand le SCRIPT change : sinon un compteur repart d'ou en etait
    // le script precedent, a une position qui n'a plus de sens.
    static void reinitialiser();

    // ── print() ─────────────────────────────────────────────────────────────
    // Le pipeline ne connait ni Serial ni WebSocket : c'est du calcul pur, et
    // c'est ce qui le rend eprouvable hors carte. print() delegue donc a un
    // rappel que l'appelant installe. Sur la carte il ecrit au journal et
    // pousse une trame vers l'app ; au banc, il n'y a rien a installer.
    /* TROIS FACONS DE MONTRER UNE VALEUR, et c'est le SCRIPT qui choisit —
     * jamais l'hote qui devine :
     *   Texte  print()  — une ligne au journal, gardee et rejouable ;
     *   Courbe graph()  — un point de courbe. Un flux continu ne se lit pas en
     *                     chiffres : vingt lignes par seconde pour un potard
     *                     qui tremble noient le journal ;
     *   Nombre num()    — un afficheur VIVANT, a sa place dans le script. Ni
     *                     historique ni courbe : la valeur du moment, la ou le
     *                     segment se trouve. C'est pour ca que `pipe` et `seg`
     *                     voyagent — l'editeur retrouve la boite a annoter,
     *                     comme le fait `${pi}:${si}` du moteur de reference.
     * num() ne disait RIEN sur la carte : il rendait `true` sans emettre. Le
     * verbe existait, son affichage n'existait pas — donc « num() ne marche
     * pas », et rien pour dire pourquoi. */
    enum Montre : uint8_t { MontreTexte = 0, MontreCourbe = 1, MontreNombre = 2 };
    /* `assoc` (§225): what print() shows beside the value, as the browser does — the other
     * field of the event (a note's velocity, or its note when the value is the velocity; a
     * CC's number; a pad's note), then its channel. nullptr for graph() and num(). */
    typedef void (*Impression)(const char* origine, const char* etiquette,
                               float valeur, uint8_t montre,
                               uint8_t pipe, uint8_t seg,
                               const int16_t* assoc, uint8_t nAssoc);
    static void surImpression(Impression fn);

    /* L'EMETTEUR OSC, pose de l'exterieur — comme l'impression. Le moteur ne
     * connait aucun transport : il recoit un MidiSender pour le MIDI et cette
     * fonction pour l'OSC. Non posee (le banc de conformite), rien ne part :
     * une epreuve ne doit pas arroser le reseau de l'usager.
     * `hote` : 0 = la cible configuree ; sinon le DERNIER OCTET a substituer
     * dans cette cible — la lecture embarquee de osc.out(N, "/x"), qui vaut
     * 127.0.0.N sur un poste de travail. */
    typedef void (*EmetteurOsc)(const char* adresse, const float* args, int n,
                                uint8_t hote);
    static void surOsc(EmetteurOsc fn);

    /* WHO A DEFERRED EMISSION IS FOR (MESURES §221). A byte the caller puts down before it runs
     * a script — the card: the cue branch and the group of the link — kept by every del(),
     * makenote(), lag() and ramp() the run sets aside, and handed to `onTag` before their
     * emission (battreDifferes with a sender), then TAG_NONE after. Set and read under the lock:
     * one run at a time. */
    static constexpr uint8_t TAG_NONE = 0xFF;
    static void    setTag(uint8_t tag);
    static uint8_t tag();
    typedef void (*TagHandler)(uint8_t tag);
    static void onTag(TagHandler fn);

    // ── Enveloppes historiques ──────────────────────────────────────────────
    // executeMidiNote / executeMidiCc restent l'interface de MidiRouter : elles
    // appellent executer() et n'en gardent que le PREMIER evenement de leur
    // genre. Les conserver evite de reecrire les appelants dans le meme
    // mouvement que le moteur.
    //
    // Le pipeline reste le meme (segments separes par ':'), avec deux mots de
    // plus, ceux qu'emploient les .nms de mapping :
    //   note.in()      la valeur courante devient la NOTE entrante
    //   note.out(ch)   emet la valeur courante COMME note, sur le canal ch,
    //                  en gardant la velocite d'entree
    // (La forme a deux arguments note.out(note, ch) reste celle des capteurs :
    //  la note y est litterale et la valeur courante sert de velocite.)
    //
    // Retour : true si le script a emis une note — l'appelant ne doit alors PAS
    // jouer la note brute.
    //
    // `traite` distingue deux silences, et la distinction n'est pas theorique :
    //   - le script PARLE de notes (un note.in ou un note.out) mais n'a rien
    //     emis pour celle-ci : c'est un FILTRE, la note est bloquee ;
    //   - le script ne parle pas de notes du tout (il ne mappe que des CC) :
    //     la note passe telle quelle. Sans cette distinction, charger un
    //     script de CC rendait le clavier muet.
    // Meme regle que pour les CC, dans l'autre sens.
    struct SortieNote {
        bool   emise   = false;
        bool   traite  = false;
        uint8_t note   = 0;
        uint8_t velo   = 0;
        uint8_t canal  = 1;
        /* A CC the note made (`note.in() : ctl.out(…)`, §225): the first one. It drives its
         * group's learnt CCs, as in the browser — where it was lost on the card. */
        bool    ccEmise  = false;
        uint8_t cc = 0, ccValeur = 0, ccCanal = 1;
    };
    /* `etats` : l'etat par pipeline de CE script. Sans lui, on retombe sur le
     * tableau GLOBAL — ce qui allait tant qu'il n'y avait qu'un script map, et
     * qui ferait se marcher dessus les emplacements multiples (meme piege que
     * le §59 pour les broches). */
    static bool executeMidiNote(const char* script,
                                uint8_t noteIn, uint8_t veloIn, uint8_t canalIn,
                                bool estNoteOff, SortieNote& sortie,
                                Etat* etats = nullptr, int nEtats = 0,
                                const char* origine = nullptr);

    // ── Traitement d'un CONTROLEUR CONTINU entrant ──────────────────────────
    // Pendant du precedent pour les CC. Les verbes sont ceux que la langue
    // .nms definit deja et que sert le moteur web — on n'en invente aucun :
    //   ctl.in()          la valeur courante devient la VALEUR du CC (0..127)
    //   ctl.in(ch)        ... et le pipeline ne s'execute que sur ce canal
    //   ctl.in(ch,cc)     ... et seulement pour ce numero de CC
    //   ctl.out()         emet : numero et canal d'ORIGINE, valeur courante
    //   ctl.out(ch)       ... sur le canal donne
    //   ctl.out(ch,cc)    ... sur le canal et le numero donnes
    // (ccnum.in / ctlchan.in restent a faire.)
    //
    // ASYMETRIE VOULUE avec les notes. Pour une note, « script present mais
    // muet » BLOQUE la note. Appliquer la meme regle aux CC rendrait muet tout
    // controleur des qu'un transpose.nms est charge — il ne parle que de notes.
    // On distingue donc deux choses :
    //   emise  : un ctl.out() a produit un CC — l'appelant prend celui-la ;
    //   traite : le script DECLARE s'occuper des CC (il contient un ctl.in) —
    //            s'il n'a rien emis, il a choisi de taire ce CC.
    // Script sans aucun ctl.in : les CC passent tels quels, comme avant.
    //
    // Comme note.out, ctl.out n'emet PAS vers les sorties MIDI : il dit ce que
    // le CC DEVIENT pour la carte (table CcMap, composants). ccEntrant est un
    // chemin d'entree.
    struct SortieCc {
        bool    emise  = false;
        bool    traite = false;
        uint8_t cc     = 0;
        uint8_t valeur = 0;
        uint8_t canal  = 1;
    };
    /* A pad's PRESSURE (polyphonic aftertouch) entering the card (§210): the
     * event `polytouch.in(ch, note)` answers. What a script makes of it — a
     * ctl.out() — is its own; `sortie` is
     * the first CC it emitted, which the caller applies as an incoming CC. */
    static bool executeMidiTouch(const char* script,
                                 uint8_t noteIn, uint8_t pressionIn, uint8_t canalIn,
                                 SortieCc& sortie, Etat* etats = nullptr, int nEtats = 0,
                                 const char* origine = nullptr);
    static bool executeMidiCc(const char* script,
                              uint8_t ccIn, uint8_t valeurIn, uint8_t canalIn,
                              SortieCc& sortie, Etat* etats = nullptr, int nEtats = 0,
                              /* QUI execute — « map:2 ». Le battement le passait
                               * deja ; ces deux chemins-ci, non, si bien qu'un
                               * print() ou un graph() declenche par une NOTE ou
                               * un CC arrivait a l'app sans origine (« ? »),
                               * indistinguable d'un autre maillon. */
                              const char* origine = nullptr);
};