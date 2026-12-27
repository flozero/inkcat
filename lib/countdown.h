// La minuterie (l'app Timer) : elle continue quand on quitte l'app, pendant la veille et après un redémarrage. Son état
// est dans data/timer/timer.json, avec l'heure de fin : n'importe quelle app la voit finir.
//   ui_wait ouvre la fenêtre « Time's up » (countdown_ring), dans toutes les apps ;
//   lib/power réveille la liseuse à l'heure de fin ; lib/status_bar et l'écran de veille montrent ce qui reste.
// L'horloge : CLOCK_REALTIME (clock_ms), la seule que lib/power remet à l'heure depuis le RTC après un suspend. NTP ne la
// change qu'au démarrage, de quelques secondes.
#pragma once
#include <stddef.h>

struct countdown {
    long total;    // la durée choisie, en secondes (gardée après la fin : la prochaine proposée)
    long long end; // en marche : l'heure de fin (clock_ms), sinon 0
    long left;     // en pause : les millisecondes qui restent, sinon 0
};

// L'état, relu si le fichier a changé (une autre app). Absent ou abîmé : arrêtée, 10 minutes.
struct countdown countdown_read(void);
void countdown_start(long seconds);
void countdown_pause(void);
void countdown_resume(void);
void countdown_cancel(void);

// En marche : les millisecondes qui restent (0 : finie, elle doit sonner). Sinon -1.
long countdown_left_ms(void);

// Si elle est finie : la fenêtre « Time's up » jusqu'à Stop ou « +5 min », la lumière qui clignote doucement une minute
// au plus, des bips dans le casque Bluetooth si rien d'autre ne joue. Arrêtée dans le fichier avant de sonner : elle ne
// sonne qu'une fois. Rend 1 si elle a sonné, 0 si elle n'est pas finie.
int countdown_ring(void);

// « 12 min », « 1 h 05 ».
void minutes_text(char *out, size_t size, long minutes);
