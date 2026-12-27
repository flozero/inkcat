// L'USB : la liseuse branchée à un PC (charge seule, ou données : le PC voit sa mémoire comme une clé),
// ou une clé USB branchée sur la liseuse (un adaptateur OTG). Le noyau le dit dans extcon : USB=1 (un PC),
// USB_HOST=1 (une clé).
//
// Le mode données : l'app le demande (usb_request_data), l'accueil se ferme, et start.sh fait le reste
// (tools/boot/start.sh, usb_data) : il démonte /mnt/onboard, le donne au PC, attend que le PC l'éjecte ou que
// le câble parte, vérifie la partition, la remonte, relance l'accueil. Sans ça, on est en charge seule.
// La clé : start.sh la monte dans /mnt/usb (vfat, sans rien pouvoir y exécuter : noexec, nosuid, nodev).
#pragma once

enum { USB_NONE, USB_PC, USB_KEY };
int usb_state(void);

#define USB_REQUEST "/tmp/kobo-os-usb-request" // aussi dans tools/boot/start.sh
// 1 si start.sh sait faire le mode données (il crée /tmp/kobo-os-usb-ready en démarrant) : un start.sh plus
// ancien relancerait l'accueil en boucle.
int usb_data_ready(void);
void usb_request_data(void);
int usb_requested(void);

#define USB_KEY_DIR "/mnt/usb" // aussi dans tools/boot/start.sh
int usb_key_mounted(void);
