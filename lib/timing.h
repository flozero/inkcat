// Le temps, en millisecondes.
#pragma once

long now_ms(void);        // depuis un instant fixe : sert à mesurer des durées
void sleep_ms(long ms);
long long clock_ms(void); // l'heure, depuis 1970 : la même dans toutes les apps, et après la veille ou un redémarrage
