// Le Bluetooth (un casque, une enceinte), par tools/boot/bt.sh, à côté de start.sh : le démon de Kobo (mtkbtd)
// imite l'API D-Bus de BlueZ. Éteint au démarrage ; allumé à la main (la barre d'état), il l'est jusqu'au
// prochain redémarrage : un drapeau dans /tmp, que la veille respecte (elle coupe la puce, le réveil le rallume).
#pragma once

#define BT_FLAG "/tmp/kobo-os-bt-on"

struct bt_device {
    char address[18]; // « C8:24:78:45:85:98 »
    char name[64];    // vide si l'appareil ne l'a pas donné
    int paired, connected, audio; // audio : il reçoit du son (A2DP)
};

int bt_enabled(void);
// Allume (en fond : ~8 s, les appareils appairés se reconnectent) ou éteint (attend la fin).
void bt_enable(int on);
// Les appareils connus et trouvés : rend leur nombre (au plus max).
int bt_list(struct bt_device *out, int max);
// L'appareil audio connecté (son nom dans name, ou son adresse) : 1, sinon 0.
int bt_connected(char *name, int size);
// Cherche des appareils pendant seconds secondes (attend la fin).
void bt_scan(int seconds);
// Appaire et connecte (jusqu'à ~15 s). 0 si connecté.
int bt_connect(const char *address);
void bt_disconnect(const char *address);
void bt_forget(const char *address);
