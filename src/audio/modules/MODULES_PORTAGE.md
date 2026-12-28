# Porter un module pour la carte NiDMI

> Pour une IA comme pour quiconque (MESURES §284). Un module est un EFFET stéréo (rôle `fx`) ou un
> INSTRUMENT (rôle `inst`, §378 : une voix, jouée N fois) que la carte fait tourner sur son cœur audio. Ce guide dit quoi écrire ; le **banc de conformité** dit si
> c'est juste. Un module n'est fini que lorsque le banc est VERT.

> **Tout module neuf est un EXTERNAL** (règle de Gaël, 04/12, MESURES §418) : `"external": true` dans son `module.json`
> (`import-faust.py` le pose d'office pour un module neuf), construit à part par `bash scripts/externals/build.sh <id>
> <sortie>.external`, envoyé à la carte, qui le range sur sa SD — jamais en mémoire
> interne si elle a une SD (MESURES §529), jamais dans une recette ni dans l'image. Un external n'appelle que les
> fonctions d'`Imports.cpp`. `"every_card": true` (MESURES §515, Talk) : posé sur chaque carte après son image ; à réserver à un
> outil de la carte elle-même. Ce qui est déjà dans le firmware y reste jusqu'à décision.

## 1. Le plus court chemin : Faust

Écrire un `.dsp` dont le `process` a **deux entrées et deux sorties**, puis :

```bash
python3 scripts/modules/import-faust.py mon-effet.dsp mon-effet --prefix me --label "Mon effet" \
        --family filter --license mit --author "Qui l'a écrit"
python3 scripts/modules/check-module.py mon-effet
```

L'importeur écrit `src/audio/modules/mon-effet/` : le `.dsp`, la classe C++ (`FaustMonEffet.h`, jamais
éditée à la main) et `module.json`.

**Le geste unique** (dépôt app, MESURES §377) fait tout d'un coup, d'UNE source : le module de la carte, le
banc, le même module compilé pour le navigateur (`engines/card-modules/`), ce que déclare la maquette — rouge
au banc, rien d'autre n'est écrit :

```bash
python3 scripts/modules/faust.py mon-effet.dsp mon-effet --prefix me --label "Mon effet" --family filter …
python3 scripts/modules/faust.py --again mon-effet      # après avoir modifié le .dsp du module
```

Le `.dsp` du module EST la source : aucun paquet `engines/core/<id>` à côté (le vérificateur du catalogue le
refuse). Les paramètres viennent des curseurs : `hslider("cutoff[unit:Hz][scale:log]",
1200, 20, 20000, 1)`. Rien d'autre à écrire.

Règles pour un `.dsp` qui tient sur la carte :

- **un effet mono se double** : `process = fx, fx;` (ou `par(i, 2, fx)`) ;
- **pas de table statique** : `os.osc` lit une table de sinus de 256 Ko, STATIQUE — hors de l'état, dans la
  RAM interne de la carte, qui n'a que quelques dizaines de Ko libres. `os.oscs` (sans table) pour un LFO ou une
  sinusoïde ; le banc refuse plus de 1 Ko de tableaux statiques, et tout ce que `create()` prendrait au tas ;
- **pas de `tan`, `exp`, `pow` par échantillon** quand on peut les calculer une fois par bloc puis lisser
  (`: si.smoo`) — sur la carte, une division coûte un appel de fonction (`__divsf3`) : l'inverse d'un nombre
  passe par `ffunction(float nidmi_inverse(float), "FaustArch.h", "")` (voir `low-pass/lowpass.dsp`) ;
- **l'état tient dans le cache** : au-delà de 32 Ko de lignes à retard, chaque lecture va chercher la PSRAM
  (la freeverb de 149 Ko prenait 75 % d'un cœur, §209) ; des longueurs premières et courtes ;
- **un filtre récursif doit rester stable à toutes ses bornes** : le biquad lissé coefficient par coefficient
  divergeait près de 20 Hz, et un NaN ne quitte jamais une récursion (§229) — préférer un filtre à variables
  d'état (Simper / Zavalishin) ;
- les défauts des curseurs sont ceux que l'app proposera.

**Le `.dsp` de l'usager** (`import-faust.py --user --dir`, le moteur « Faust… » de l'app) n'a pas à connaître ces
règles : l'import l'adapte, sans toucher au fichier. Une entrée ou une sortie mono est doublée (deux au plus de
chaque) ; un programme sans entrée s'ajoute à ce qui entre (`"generator": true`) ; sans aucun curseur, il reçoit un
`level` ; `os.osc` lit une table de 2 048 points interpolée, dans l'état du module (`nidmi-lib/`) ;
`declare options "[nvoices:N]"` donne le nombre de voix. Ce qu'il ajoute est dans `nidmi-module.dsp`. Il refuse en
le disant : plus de 1 Mo d'état, plus de 32 réglages, deux curseurs du même nom, un import hors du dossier du fichier.

**Son MIDI se dit comme dans les scripts `.nms`**, sans parenthèses ni canal (celui de la piste), dans les mêmes unités :
`note.in`, `vel.in`, `touch.in`, `polytouch.in`, `pgm.in` (0 à 127), `bend.in` (−8192 à 8191), `ctl.in(n)` ; et
`note.freq` (Hz), `note.gate`. `touch.in` et `polytouch.in` sont tous deux la pression de la note ; le CC 74 est celui de
la voix (MPE). Un instrument : aucune entrée audio, et `note.gate` (`note.freq` si on veut) ; un effet n'entend que
`ctl.in(n)`. Ce sont des valeurs, pas des événements. Pas de `note.out`. Un nom que le programme définit lui-même reste
le sien. L'import ajoute ces définitions à la suite du texte (`nidmi-source.dsp`), en réglages `midi`, hors du rack ; un
`ctl.in(n)` prend une des 12 lignes de la table CC. La convention de Faust (`freq`, `gate`, `gain`) marche toujours : dans
un instrument, un curseur `gain` est donc la vélocité.
Un réglage dont le saut fait une pointe est dit, pas refusé (`fi.lowpass` sans `si.smoo` en est là) ; un NaN, un infini, une
sortie au-delà de +36 dB au balayage restent refusés.

## 2. Le C++ à la main (`"kind": "cpp"`)

Pour du code qui n'est pas du Faust (Airwindows, STK, une réécriture d'après une spécification) : une classe
qui offre, en **statique**, ce que `FaustModule<T>` offre (voir `FaustModule.h`) :

```cpp
struct MonEffet {
  static void* create(void* mem, int sampleRate, const Modules::Module& self); // placement new dans mem
  static void  compute(void* h, int frames, float** in, float** out);          // in[0..1] -> out[0..1]
  static void  clear(void* h);                                                 // repartir du silence
  static void  set(void* h, uint8_t i, float v);                               // paramètre i, déjà borné
  static constexpr uint32_t bytes();                                           // sizeof de l'état
};
```

et dans `module.json` : `"kind": "cpp"`, `"class": "MonEffet"`, `"header": "MonEffet.h"`, des paramètres sans
`zone`. Sur le chemin audio (`compute`) : **aucune allocation, aucun verrou, aucune entrée-sortie, aucun
`double`** (le S3 n'a d'unité flottante que simple précision), `sinf`/`expf` plutôt que leurs versions
`double`. Tout l'état dans la mémoire que `create` reçoit (la carte la prend en PSRAM).

**Un moteur existant, avec ses sources** (MESURES §384, exemple : `rings/`) : ses fichiers copiés dans un
sous-dossier sans rien changer que les includes (aplatis, en-têtes préfixés — un `string.h` local masquerait
celui du système), ses `.cc` renommés `.inc` et inclus par UN `.cpp` qui commence par
`#pragma GCC optimize ("O3")` (Arduino compile en -Os : Rings y prenait 107 % du cœur, 47 % en -O3). Dans
`module.json` : `"sources": ["RingsSources.cpp"]` (ce que le banc et le navigateur compilent avec lui) et
`"stmlib": true` pour la stmlib de Mutable Instruments (celle du firmware, `src/stmlib/`, `-DTEST`). Un instrument ajoute
`static void note(void* h, float freq, float gate, float gain)`. Le navigateur le compile avec emscripten
(`build-web.py`, derrière un shim qui lui donne l'interface d'un module Faust). Un paramètre à valeurs
nommées : `"options": ["Modal", …]`, un nom par entier de `min` à `max`, `step` 1 — l'app en fait un menu.
Un paramètre dont le NOM change avec ce menu : `"labels": {"by": "algo", "names": ["Carré", …]}`, un nom par option (`distortion`).
**Deux modules, les mêmes sources** (§385, `rings-fx/`) : le second dit `"needs": ["rings"]` et
`"sources": ["../rings/RingsSources.cpp"]`, et inclut `../rings/mi/…` ; `construire.sh` garde alors le
dossier `rings/` (compilé une fois) même si la recette ne prend pas Rings, sans l'enregistrer.
**Un portage expose TOUS ses réglages** (Gaël, 03/12, §390) : la façade entière de l'original, jamais un
extrait — un Juno-6 a ses 24 réglages (LFO, DCO, HPF, VCF, VCA, ENV, chorus). Un module, Faust ou C++, a
jusqu'à **32 paramètres** (40 pour un module C++ interne : le Mold et ses couches, §468 ; un external reste à 32) ; la carte dimensionne ses tables sur le plus grand (`Modules::PARAMS_MAX`,
généré). Les choix et les interrupteurs sont des `"options"` (un menu). Ce qui ne se porte pas (le
chorus stéréo d'un Juno, joué ici par voix et en mono) se dit dans la source. §386, §390.
**Un travail de fond** (§387, Clouds) : ce qu'un module Eurorack fait dans sa boucle principale pendant que
l'interruption rend le son (les FFT du Spectral de Clouds, son corrélateur) se met dans
`static void idle(void* h)`, avec `"background": true`. La carte l'appelle depuis une tâche du cœur 0
(priorité 1, `Effects.cpp`), chaque milliseconde, pour chaque DSP construit du module — effets et instruments ; le banc, le navigateur et l'ordinateur l'appellent
après `compute()`, à tour de rôle. Sur la carte il tourne EN MÊME TEMPS que `compute()` et `clear()` : le
module garde lui-même ce qui ne peut pas se chevaucher (atomiques : voir `clouds/CloudsModule.h`).
Un état de plus de ~100 Ko s'efface là aussi (Elements, Clouds : 180 Ko remis à zéro coûtaient 10 à 25 ms à la
tâche audio, un bloc en retard à chaque STOP) : `clear()` ne remet que ce que la tâche audio possède et reste
muet jusqu'à ce que `idle()` ait fait le reste.

## 3. Le `module.json`

```json
{
  "id": "mon-effet", "label": "Mon effet", "role": "fx", "family": "filter",
  "kind": "faust", "source": "mon-effet.dsp", "class": "FaustMonEffet", "header": "FaustMonEffet.h",
  "prefix": "me", "inputs": 2, "outputs": 2,
  "params": [
    { "id": "cutoff", "zone": "cutoff", "label": "Coupure (Hz)", "min": 20, "max": 20000, "def": 1200,
      "step": 1, "unit": "Hz", "scale": "log" }
  ],
  "ui": { "sections": [ { "label": "Filtre", "params": ["cutoff"] }, { "label": "Sortie", "params": ["volume"] } ] },
  "picture": { "type": "lowpass", "f": "cutoff", "q": "q" },
  "provenance": { "tool": "faust", "origin": "own", "license": "mit", "author": "…", "notes": "…" },
  "upstream": "aw-…"
}
```

- `id` en tirets (la clé de cue, le `procFile` de l'app) ; le dossier porte l'id ;
- `prefix` : 1 à 6 caractères ; `<prefix>_<param>` est le nom de carte d'un paramètre (un CC appris, une
  automation) et tient en **15 caractères** ; unique parmi les modules ;
- **l'ordre des `params` est celui de la ligne de cue** (`fx=mon-effet:<bloc>:<groupe>:<v1>:<v2>…`) : ne pas
  le changer après coup ; au plus 32 paramètres, et TOUS ceux de l'original ; `volume` est le gain du bloc, jamais un paramètre de module ;
- `family` : une famille FX du catalogue de l'app (`app/shared/catalogue.json`, `fxFamilies`) ;
- `ui` : la façade, au Rack ; facultatif. **Ses règles : §3 bis** ;
- `picture` : l'image de la grille, `lowpass` (f, q) ou `decay` (decay, damp, wet) ; sans elle, les
  paramètres en barres ;
- **une voix écrite à la main** (C++) prend ses outils à `VoiceKit.h` (enveloppe, filtre, BLEP, sinus et exponentielle sans libm,
  demi-bande, messages MIDI) ; `python3 scripts/modules/render.py <id> [réglage=valeur,…]` la rend sur l'ordinateur et dit, note
  par note, sa crête, sa justesse, son centre de gravité et ce qui reste après le relâché ;
- **licence** : permissive (MIT, BSD, ISC, zlib, Boost, STK, Apache-2.0, CC0, domaine public) ou `proprietary` (le nôtre) ;
  `lgpl-2.1` / `lgpl-3.0` dans un external seulement, qui porte ses sources ; jamais de GPL — on réécrit d'après la
  spécification (règle du 27/12, `CATALOGUE_SYNTHESES.md` §6 du dépôt app) ;
- `upstream` : l'entrée du catalogue d'où il vient (`aw-*`, `stk-*`, `cdp-*`), le cas échéant.

## 3 bis. La façade : les règles graphiques (Gaël, 27/12, MESURES §520)

1. **L'ordre du panneau d'origine**, lu de gauche à droite, dans nos rangées compactes. On ne redessine pas le panneau
   sur plusieurs étages : une unité par rangée, les sections à la file.
2. **Les mots d'origine.** Un module de Mutable Instruments garde l'anglais de son manuel, à l'identique, dans les deux langues.
3. **Aucun réglage ne se perd.** Ceux que NOUS avons ajoutés (la sortie de Plaits, Velocity, Resolution d'Elements, la quantité
   de voix…) restent, dans la section la plus proche ou à la fin, nommés dans la langue du module.
4. **Un terme une seule fois** : un réglage ne redit pas sa section. On abrège, ou `"label": ""` quand la section dit tout.
5. **Ce qui peut se voir se dessine** : enveloppe, filtre, onde, LFO, grains, résonances, courbe, répétitions. L'écran suit la
   formule du moteur, et sa poignée règle les deux réglages qu'il montre ; leurs boutons restent à côté (CC, automation).
6. **Les couleurs du panneau** : sur le nom du réglage quand l'original colore ses noms (Mutable), sur le bandeau de la section
   quand il colore ses sections (Juno, Prophet VS, CZ). Pas de couleur inventée : Rings et Plaits n'en ont pas.
7. **Des curseurs** (`faders`) quand l'appareil en a, comme le Juno ; des boutons sinon. C'est un choix par moteur, ou par section
   (`"faders": true` dans une section : les tirettes de l'orgue).
8. **La fiche** : un lien « Documentation » vers le manuel quand il existe ; le crédit à part, en texte.

Comment on l'écrit, dans `ui` (la forme de `PROC_UI`, js/constants.js de l'app) :

```json
"ui": { "faders": true, "sections": [
  { "label": "LFO", "tag": "blue", "view": { "type": "lfo", "f": "lfo_rate", "q": "lfo_delay" },
    "params": [ { "id": "lfo_rate", "label": "Vitesse" }, "lfo_delay" ] } ] }
```

- section : `label`, `tag` (la couleur de son bandeau), `view`, `params` ;
- contrôle : son id, ou `{ id, label, tag, w, as }` — `tag` le nom sur fond coloré, `w` sa largeur, `as` sa forme (`toggle`…) ;
- couleurs : `pink`, `green`, `amber`, `red`, `blue`, `cobalt`, `steel` (`TAG`, js/ui/faceplate.js) ;
- écrans : `contour`, `partials`, `vactrol`, `clouds`, `beads`, `juno`, `cz`, `fall`, `lfo`, `compressor`, `echo`, `tail`
  (js/ui/engine-screens.js, où l'on ajoute le sien) ; `filter`, `adsr`, `eq`, `vector` (faceplate.js). `f` et `q` sont les
  réglages de la poignée ; les autres clés, celles que l'écran lit ;
- l'enveloppe d'un instrument (`attack`, `release`) se dessine sans qu'on la demande ; volume et pan se placent seuls.

Une section propre à un algorithme porte `"when": { "chip": [3] }` : elle ne se montre que pour ces valeurs du menu, ses réglages
gardent les leurs.

Une largeur utile de façade fait 532 : bouton 42, curseur 32, interrupteur 32, voyants 50, écran de choix 84, 8 par section, 6 entre
deux. Le banc `hardware/bench/chemins/faceplate.mjs` de l'app vérifie les règles 3, 4 et 5.

## 4. Le banc

```bash
python3 scripts/modules/check-module.py mon-effet                    # sur l'ordinateur
python3 scripts/modules/check-module.py mon-effet --carte <adresse>  # + le coût mesuré par la carte
```

Il vérifie le `module.json`, **sa version pour le navigateur** (ci-dessous), compile le module avec son adaptateur sur l'ordinateur, puis l'exécute :
aucune allocation dans `compute` ni dans `create` — à qui la mémoire arrive SALE, comme la PSRAM de la carte —, pas plus de 1 Ko de tableaux statiques, chaque paramètre balayé (par octaves s'il en a) et sauté de borne à borne
sur du bruit et des impulsions — ni NaN, ni infini, rien au-delà de +36 dB —, le silence qui suit (fini, sans
dénormaux), `clear()`. **Rouge : corriger et relancer, ne pas livrer.** Les avertissements (`!`) se lisent :
un état de plus de 32 Ko, des dénormaux.

**Sa version pour le navigateur** (MESURES §388) : le navigateur est le son d'une carte simulée et du relais
sans carte ; il joue le module par `engines/card-modules/<id>.wasm` du dépôt de l'app, construit depuis LA
MÊME source par `scripts/modules/build-web.py <id>` (dépôt app ; Faust, ou emscripten pour un C++). Il l'y joue en **plugin WAM 2.0**
(`engines/card-modules/wam/index.js?id=<id>`, MESURES §393) : son nom, ses réglages et ses menus viennent du
`module.json` — rien à écrire pour qu'un module neuf soit un WAM, utilisable aussi par tout autre hôte WAM. Ce
script grave dans `<id>.json` l'empreinte de la source — tous les fichiers du dossier du module et de ceux
qu'il `needs`, plus `Module.h` pour un C++ (stmlib, hors du firmware, n'y est pas). Le banc est ROUGE si le
wasm manque, si l'empreinte ne correspond plus au module tel qu'il est, ou si `modules.json` ne le déclare
pas : relancer `build-web.py <id>`, puis commiter `engines/card-modules/` dans le dépôt de l'app. Le dépôt
app : `NIDMI_APP`, sinon `~/Documents/OSC CRReaM/nidmi`. Le geste unique (`faust.py`) le fait de lui-même
(le banc en `--skip-web`, la construction, puis `--web-only`). Un module qu'aucun outil ne sait encore
construire pour le navigateur (RNBO) reste donc rouge : c'est voulu, il ne serait pas simulé.

Vert, le module entre dans une recette (`recettes/*.json` du dépôt app, ou le panneau FIRMWARE) ; la carte le
mesure en le jouant, et le banc avec `--carte` dit ce qu'il coûte réellement (part du cœur 1 : au-delà de
~15 %, une cue ne peut en porter que peu).

## 4 bis. Un instrument : une voix Faust (MESURES §378)

Un `.dsp` **sans entrée**, à une ou deux sorties, qui a les curseurs de la convention Faust `freq`, `gate` et
`gain` : c'est UNE voix ; la carte (et le navigateur) en jouent `voices` par bloc et posent ces trois curseurs à
chaque note — `gain` vaut la vélocité (0..1). L'importeur le reconnaît seul, écarte ces trois curseurs des
paramètres et écrit `"role": "inst"`, `"voices": {"def": 4, "max": 8}` (`--voices 4:8`) :

```faust
freq = hslider("freq", 440, 20, 20000, 0.01);  gate = button("gate");  gain = hslider("gain", 0.5, 0, 1, 0.01);
process = os.oscs(freq) * en.asr(attack, 1, release, gate) * gain;
```

La voix doit **retomber au silence** après `gate` 0 : une voix fermée sous −100 dB 40 blocs de suite est libérée
(et ne coûte plus rien) ; le banc avertit si elle sonne encore 10 s après. Une note qui vole une voix la ferme un
bloc puis la rouvre : l'enveloppe doit repartir sur un front de `gate`. Ligne de cue :
`inst=<id>:<bloc>:<groupe>:<canal>:<voix>:<gain>:<réglages…>` (`Instruments.h`).

**Le champ de captures** (MESURES §508) : `"snapshotField"` du module.json, trois listes d'ids, toutes facultatives — `still` (lu à la frappe
seulement : une enveloppe, une longueur), `out` (jamais une affaire de captures), `keep` (ce que « Semer » laisse). Sans elle,
l'app se fie aux noms (attack, decay, sustain, release, level). Un réglage LISSÉ en Faust fait partir la note du timbre d'avant :
déclarer `snap` (`"hidden": true`), qui saute les lissages quand la voix s'ouvre — modèle : `juno-6.dsp`.
**Pour un effet**, `still` veut dire que le champ ne bouge pas ce réglage : à poser sur ceux qui sautent quand on les tourne.
Le banc les trouve, dans le dépôt de l'app : `node hardware/bench/snapshot-field/effects.mjs <id>`.

**La pression d'une note** (MESURES §459) : un instrument qui a un réglage d'id **`pressure`** (0..1) la reçoit VOIX
PAR VOIX. La pression polyphonique d'une note (aftertouch par touche) est posée sur la voix qui la joue ; celle du
canal, sur toutes ses voix. Elle passe d'abord par les scripts de son groupe, comme une note. La voix reçoit la plus
grande de deux valeurs : celle de sa note et celle du bloc, qu'un CC appris fait bouger pour toutes. Une note
(note-on ou note-off) remet la sienne à zéro. En Faust : `pressure = hslider("pressure", 0, 0, 1, 0.01);`. Le
navigateur fait de même (`wam/processor.js`). Rien ne change pour un module qui ne la déclare pas.

**La courbure et le glissé** (MESURES §462, le MPE) suivent le même chemin. Un réglage d'id **`bend`** (−1..1) reçoit
le pitch bend du canal de la note, ajouté à la valeur du bloc ; un réglage d'id **`slide`** (0..1) reçoit le CC 74
du canal de la note, à la place de la valeur du bloc une fois entendu. Chaque voix garde le canal de sa note : en MPE,
chaque note a le sien, et ne bouge qu'avec lui. Un canal garde sa courbure et son glissé pour la note frappée ensuite.
Le module dit lui-même ce qu'est une courbure de 1 (le Mold : son réglage `bendrange`, en demi-tons).

## 4 ter. Ce qu'un module dit aux scripts (MESURES §380)

Un **bargraph** Faust est une sortie vers le bus des scripts : `x : hbargraph("env", 0, 1)` (attaché au signal
par `attach`) devient `r("<id>.env")` dans un `.nms`, sur la carte comme dans le navigateur. L'importeur les
déclare (`"bus"`, quatre au plus) ; la tâche audio dépose leurs valeurs après chaque bloc, la boucle les publie
toutes les 10 ms, seulement ce qui a bougé. Jamais un NaN (le banc le compte). Exemple : `follower`.

## 4 quater. Le bloc de l'hôte n'est jamais supposé ; ce que coûte un module (MESURES §382)

`compute` reçoit **n'importe quel nombre de trames** (120 aujourd'hui, 2,5 ms à 48 kHz ; la taille du bloc
pourra devenir un réglage de la carte). Un moteur qui a son propre bloc fixe — Plaits 12, Rings 24, Elements 16,
Clouds 32 (`kMaxBlockSize` de leur source) — **découpe en interne** : un petit tampon dans son état, qui rend
exactement les `frames` demandées, quel que soit leur nombre. Jamais un `static_assert` sur 120, jamais un
tableau dimensionné par le bloc de l'hôte.

Ce que coûtent les gestes, mesuré sur l'AMYboard (cycles par échantillon, budget 5 442 à 44,1 kHz) : le cadre
d'une voix ~80 ; **`sin()` ~300 par appel** — ring-mod et fm-2op, deux sinus chacun, coûtent six fois sine
(`os.oscs`). Un sinus par sa phase reste à remplacer par une approximation bon marché. Mesurer un module joué :
`python3 hardware/bench/dsp/modules-costs.py <id>` (dépôt de l'app, CARTE requise).

## 4 quinquies. Un patch Pure Data, par Heavy (hvcc)

Un patch devient un external et le même module pour le navigateur, en une commande (dépôt app) :

```bash
python3 scripts/modules/heavy.py mon-patch.pd mon-effet --prefix me --label "Mon effet" --family filter --external mon-effet.external
python3 scripts/modules/heavy.py --again mon-effet     # après une retouche du .pd du module
```

`hvcc` est attendu dans `~/Applications/hvcc` (`HVCC=<son python>` sinon). C'est un outil GPL à côté de NiDMI, jamais
livré avec lui ; le code qu'il tire du patch repose sur un runtime ISC. Ce que le patch doit dire :

- **le son** : `[adc~ 1 2]` et `[dac~ 1 2]`. Un patch à une entrée et une sortie est joué deux fois, une par côté ;
- **les réglages du rack** : `[r cutoff @hv_param 20 20000 1200]` — minimum, maximum, défaut ; 32 au plus, contrôleurs MIDI compris ;
- **un instrument** : aucun `[adc~]`, un `[notein]`, UNE voix, qui retombe au silence (vélocité 0). La carte en joue plusieurs ;
- **le jeu**, par les objets MIDI de Pure Data, TOUTE la liste de Heavy : `[notein]`, `[ctlin]`, `[bendin]` (0 à 16383, 8192 au repos),
  `[pgmin]` (1 à 128), `[touchin]`, `[polytouchin]`, `[midiin]`, `[midirealtimein]`, et `[noteout]`, `[ctlout]`, `[bendout]` (−8192 à 8191),
  `[pgmout]`, `[touchout]`, `[polytouchout]`, `[midiout]`. Deux façons d'être joué, déduites du patch :
  - **par voix** : un instrument qui n'emploie que `[notein]`, `[bendin]`, `[touchin]`, `[polytouchin]`, `[pgmin]` et `[ctlin N]`, sans numéro
    de canal. La carte en joue une instance par note ; pression, bend et CC 74 sont ceux de SA note. Dans `module.json`, ces entrées sont des
    paramètres marqués `midi` (et `cc`) : sur la ligne de cue, jamais dans le rack. Un `[ctlin N]` prend une des 12 lignes de la table CC ;
  - **en une instance**, comme dans Pure Data : tout effet qui a un objet MIDI, et tout instrument qui emploie une sortie, `[midiin]`,
    `[midirealtimein]`, `[ctlin]` sans numéro, ou un canal (`[notein 3]`). Il tourne toujours et reçoit les MESSAGES EUX-MÊMES (ci-dessous) :
    ceux de son groupe, après les scripts ; un instrument, ceux du canal de sa piste. Un accord est alors l'affaire du patch ;
- **ce qu'il envoie** sort par les sorties MIDI de la carte (USB, TRS, RTP, Bluetooth), jamais vers ses propres instruments. Une note ou une
  pédale laissée est relâchée par la carte quand le bloc s'en va ou au STOP. Pas de SysEx ;
- **ce qu'il dit aux scripts** : `[s niveau @hv_param 0 1 0]` → `r("<id>.niveau")`, sur la carte seulement (le navigateur ne le
  dit pas encore) ;
- **ses abstractions** : à côté du patch, ou dans les dossiers de `--paths`. Elles voyagent avec lui.

Heavy ne connaît pas tout Pure Data (ni `[vline~]`, ni `[fiddle~]`, ni les bibliothèques) : la commande nomme l'objet et sa
place dans le patch. Autres limites : 1 Mo par module, donc environ 5 s de `[delwrite~]` en tout ; huit messages en
attente au plus par `[delay]` ou `[pipe]`, le neuvième est perdu.

Unités, échelles (`"scale": "log"`), libellés et façade s'écrivent à la main dans `module.json` ; un réimport les garde.
**Un patch qu'on essaie, on ne le range pas ici** : le moteur « Pure Data » de l'app le compile, le joue et le met à jour à chaque sauvegarde
(`--dir <dossier>` : le module, son banc et son external, hors de ce dépôt). Un tel patch peut sonner sans rien recevoir : averti, pas refusé.

**Un bang ne refait pas un calcul** (`[+]`, `[*]`…) dans Heavy : lui redonner le nombre par un `[f]`.

**Pour tout module C++ : le MIDI lui-même.** Un paramètre d'id `midi` (`Modules::MIDI_PARAM`, `"midi": true`, 0 à 16777215) reçoit par
`set()` chaque message que son bloc entend, un par appel, tassé (`status << 16 | a << 8 | b`, `Modules::midiPacked`) ; un instrument qui l'a
est joué en une instance (`"voices": {"def": 1, "max": 1}`), sans `note()`. `program` est, comme `pressure`, donné à qui le déclare (1 à 128, 0 :
aucun). `extern "C" void nidmi_midi_out(int status, int a, int b)` (`Imports.cpp`) envoie un message, depuis `compute()` ou `clear()`. Ni
l'ABI ni la structure du contrat ne changent : les externals déjà construits restent bons ; un external qui ENVOIE du MIDI exige ce firmware.

L'adaptateur est dans `scripts/modules/heavy/` (`HeavyAdapter.h` dit ce qu'il remplace et pourquoi). Son banc, dans le
dépôt app, le compare au moteur d'origine de Heavy : `bash hardware/bench/heavy/heavy_test.sh` ; dans le navigateur :
`node hardware/bench/heavy/web.mjs`, et `midi.mjs` pour les objets MIDI ; sur une carte : `python3 hardware/bench/heavy/card.py`, et `midi-card.mjs`. Exemples : `pd-echo`, `pd-reed`.

## 5. Ce qui n'est pas encore un module

Les instruments d'avant (play-sf, play-list, play-sfz — Plaits est un module, external seulement, §414), les effets à entrée latérale, les modules mono, les
adaptateurs RNBO et Cmajor : à venir (CONSTRUCTEUR_FIRMWARE.md, §8).
