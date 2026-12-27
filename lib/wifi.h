// Le wifi, par wpa_cli (wpa_supplicant tourne sur la liseuse, lancé par le système) :
// le réseau actuel, les réseaux visibles, se connecter à un autre.
#pragma once

struct wifi_network {
    char ssid[64];
    int dbm;     // la force du signal (-40 : fort, -80 : faible)
    int secured; // 1 : il faut un mot de passe (WPA)
};

// La force du signal en barres, de 1 à 3.
int wifi_bars(int dbm);
// Le réseau où l'on est (ssid, vide sinon). 1 si connecté, 0 sinon, -1 si wpa_cli manque.
int wifi_current(char *ssid, int size);
// 1 si connecté (ou si wpa_cli manque : on ne sait pas, on le croit).
int wifi_connected(void);
// Demande une recherche des réseaux ; les résultats arrivent en 2 à 4 secondes.
void wifi_scan(void);
// Les réseaux trouvés (les derniers résultats), un par nom, du plus fort au plus faible.
int wifi_list(struct wifi_network *out, int max);
// Se connecte au réseau ssid (password : NULL pour un réseau connu ou ouvert) et attend.
// 1 si connecté. Sinon, tout redevient comme avant (le réseau ajouté est retiré).
// Un réseau ajouté qui marche est gardé (save_config) pour les prochaines fois.
int wifi_connect(const char *ssid, const char *password);
// 1 si ce réseau est déjà enregistré (pas besoin du mot de passe).
int wifi_known(const char *ssid);

// Le wifi coupé à la main (Settings, la fenêtre du wifi) : un drapeau dans /tmp, que start.sh (il ne le relance
// pas) et la veille (elle ne le rallume pas) respectent. Dans /tmp : un redémarrage rallume le wifi, ssh reste
// la porte de secours. 1 : allumé.
int wifi_enabled(void);
// 1 si on sait qu'il n'y a pas de réseau : wifi coupé à la main, ou pas d'adresse (sur la liseuse seulement).
int wifi_offline(void);
// Coupe (0) ou rallume (1) le wifi, par wifi.sh (à côté de start.sh). Couper attend la fin (~1 s) ; rallumer
// rend tout de suite, la connexion arrive en quelques secondes.
void wifi_enable(int on);
// La pause pendant la lecture (apps/mangas/reader.c) : 1 coupe le wifi, 0 le rallume. Rend tout de suite. Le wifi
// allumé à la main pendant la lecture (wifi_enable) le reste ; à la sortie de l'app, il revient.
void wifi_pause(int on);
int wifi_paused(void);
// Lance wifi.sh up (en fond, dans sa propre session) ou down (attend la fin). Rend le code de system(),
// -1 si wifi.sh manque (l'émulateur).
int wifi_script(const char *action);
// L'adresse IPv4 de wlan0 (« 192.168.1.20 »), vide sans réseau. Rend out.
char *wifi_address(char *out, int size);
