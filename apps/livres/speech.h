// Lire à voix haute : le livre, phrase par phrase, depuis le début d'une page, sur le casque ou l'enceinte
// Bluetooth. La voix vient du serveur (POST /api/tts : du son brut, 24 kHz mono), quelques phrases d'avance ;
// un seul flux Bluetooth reste ouvert (en ouvrir un prend une seconde), du silence comble l'attente.
//
// Le fil principal découpe les phrases (MuPDF n'est pas fait pour plusieurs fils) : speech_feed, souvent.
// Un fil va chercher les voix, un autre écrit le son. speech_current dit la phrase entendue (pour la
// surligner et tourner la page).
#pragma once
#include "doc.h"

// Commence à la page l, au caractère d'ancre from (-1 : au début de la page). 0 si ok, -1 (speech_error).
int speech_start(fz_location l, int from);
// Arrête tout (une demande de voix en cours finit d'abord).
void speech_stop(void);
int speech_active(void); // 1 entre start et stop (ou la fin du livre)

// Le travail du fil principal : découper les phrases d'avance. Rend 0 (ça lit), 1 (le livre est lu jusqu'au
// bout) ou -1 (arrêté : la voix ou le son ont lâché, speech_error).
int speech_feed(void);

// La phrase entendue : son chapitre, ses ancres [from, to), la page où elle commence. 0 s'il n'y en a pas.
struct spoken {
    int unit, from, to;
    fz_location page;
    long seq; // son numéro (change à chaque phrase)
};
int speech_current(struct spoken *s);

// La dernière erreur (« No server », « Voice: HTTP 502 »…), vide s'il n'y en a pas.
const char *speech_error(void);
