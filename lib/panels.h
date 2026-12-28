// Les fenêtres qui s'ouvrent sous la barre d'état (lib/status_bar.h), dans toutes les apps, comme sur un téléphone.
// Chacune attend qu'on la ferme (un toucher à côté), puis remet l'écran comme avant.
#pragma once

// Le centre de contrôle : la luminosité et la chaleur, qui changent la lumière tout de suite ; l'affichage
// de tous les écrans (Display : Fast, Best ; Colour : Auto, Black & white, Colour, voir lib/display.h) ;
// « Swap page buttons ».
void control_center(int top);

// Le wifi : un interrupteur (couper, rallumer : lib/wifi.h), le réseau où l'on est, et « Other networks »
// (seulement wifi allumé). Rend 1 si ce bouton est choisi
// (l'écran n'est alors pas remis : wifi_page va tout recouvrir).
int wifi_popup(int top);

// L'heure : la date en entier (« Sunday, December 20 »), « Calendar » et « Timer » (sauf éteints dans Settings).
// Rend l'app choisie (« timer » ; l'écran n'est alors pas remis : elle va tout recouvrir), ou NULL.
const char *clock_popup(int top);

// Une page avec les réseaux visibles, celui où l'on est coché, page par page (Previous, Next,
// les boutons de page). Toucher un autre réseau demande son mot de passe (s'il en faut un)
// et s'y connecte. Revient avec la flèche (0) ou la maison (1) ; l'appelant redessine son écran.
int wifi_page(void);

// L'USB, branchée à un PC : « Charge only » (le choix actuel) ou « Data » (le PC voit la mémoire : lib/usb.h).
// Rend 1 si « Data » est choisi : la demande est faite, l'appelant ramène à l'accueil (ui_go_home).
int usb_popup(int top);

// Les téléchargements en fond : le chapitre en cours, la barre et les pour cent de tout ce qui a été demandé, ce qui
// reste. Suit l'avancée tant qu'elle est ouverte.
void download_popup(int top);

// Le Bluetooth (lib/bt_panels.c) : la petite fenêtre (l'interrupteur, l'appareil connecté, « Devices » : rend 1),
// puis la page des appareils (toucher : connecter ou déconnecter ; appui long : oublier).
int bt_popup(int top);
int bt_page(void);
