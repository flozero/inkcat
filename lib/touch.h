// Le doigt ou le stylet sur l'écran (/dev/input/event1), en pixels de l'écran.
// Appelle screen_open() avant : il faut la taille de l'écran pour remettre les axes à l'endroit.
// Pour attendre le doigt : input_wait() (lib/input.h).
//
// Un seul contact est rendu à la fois. Le stylet passe avant les doigts : dès qu'il est à portée
// (posé ou en survol), c'est lui ; un doigt en cours est d'abord rendu levé. Sinon, le premier
// doigt posé, jusqu'à ce qu'il se lève (un deuxième doigt est ignoré).
//
// Le stylet (MPP, comme le Metapen M1 ou le Kobo Stylus 2) : la dalle Elan le voit sans
// Bluetooth. Les deux façons de le signaler sont lues : ABS_MT_TOOL_TYPE = MT_TOOL_PEN sur un
// contact multi-touch (la Libra Colour), ou BTN_TOOL_PEN / BTN_TOOL_RUBBER avec ABS_X, ABS_Y,
// ABS_PRESSURE. La pression est ramenée à 0..1 avec le maximum que donne la dalle (EVIOCGABS).
//
// Le bouton latéral (le Metapen M1 : une bascule, une moitié haute et une moitié basse) envoie
// BTN_STYLUS et BTN_STYLUS2. Laquelle est en haut : PEN_UPPER_BUTTON, ici seulement (ou, pour
// essayer sans recompiler, PEN_UPPER=stylus ou stylus2 dans l'environnement). Chaque appui et
// chaque lâcher est écrit dans le journal : « pen button BTN_STYLUS2 down (upper) ».
#define PEN_UPPER_BUTTON BTN_STYLUS2
#pragma once
#include <stdint.h>

struct finger {
    int down;        // 1 si le doigt est posé, ou le stylet appuyé (pression > 0)
    int x, y;        // sa position, en pixels de l'écran
    int64_t time_ms; // quand la dalle l'a vu, en millisecondes, la même horloge que now_ms()
    int pen;         // 1 : c'est le stylet, pas un doigt
    float pressure;  // la pression du stylet, de 0 à 1 (1 pour un doigt)
    int hover;       // 1 : le stylet est à portée mais ne touche pas (down vaut 0)
    int eraser;      // 1 : c'est le bout gomme du stylet (BTN_TOOL_RUBBER)
    int upper;       // 1 : la moitié haute du bouton latéral est tenue (voir PEN_UPPER_BUTTON)
    int lower;       // 1 : la moitié basse est tenue
    int palm;        // 1 : un doigt ou la paume pendant que le stylet est près : ne pas écrire avec
};

// Ouvre le tactile. 0 si ok, -1 si erreur (message affiché).
int touch_open(void);


// Lit l'état suivant du doigt. 1 si un nouvel état est lu, 0 s'il n'y a plus rien à lire (ne bloque pas).
int touch_read(struct finger *finger);

// Jette tout ce qui attend d'être lu (par exemple les touchers faits dans une autre app),
// et considère le doigt levé.
void touch_flush(void);

// Pour lib/input : le fichier ouvert, -1 s'il ne l'est pas.
int touch_fd(void);
