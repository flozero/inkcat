// La liseuse endormie : éclairage, wifi, processeur, et la mise en veille du noyau (suspend to RAM).
// Ce que lib/sleep.c (l'écran de veille) utilise ; rien à dessiner ici.
//
// Sur la liseuse, comme KOReader et Nickel sur la Libra Colour (MediaTek) : « 1 » dans /sys/power/state-extended,
// 3 s, sync, puis « mem » dans /sys/power/state ; au réveil, « 0 » dans state-extended. Le réveil de chaque minute :
// une alarme du RTC (/sys/class/rtc/rtc0/wakealarm), toujours armée avant d'endormir. Branchée sur le chargeur,
// pas de suspend (sur MediaTek, le noyau peut s'y bloquer) : on attend éveillé, écran figé, éclairage coupé.
// Ailleurs (l'émulateur, POWER_FAKE=1 ou le drapeau no-suspend) : rien n'est endormi, on attend un bouton ou la minute suivante.
// Chaque étape est écrite dans le journal de l'app (stderr), avec l'heure.
#pragma once

// Écrit une ligne dans le journal, précédée de l'heure (« 21:04:07.123 sleep: ... »).
void power_log(const char *format, ...) __attribute__((format(printf, 1, 2)));

// 1 si quelqu'un est connecté par ssh (une session « sshd: root@pts/0 », ou plus d'un dropbear) :
// pas de veille automatique pendant qu'on travaille sur la liseuse à distance.
int power_ssh_active(void);

// 1 si un processus de ce nom tourne (/proc/<pid>/comm).
int power_running(const char *name);

// Avant la veille : l'éclairage coupé (sa valeur gardée), le wifi coupé (s'il était là), le processeur au plus bas.
void power_sleep_begin(void);

// Ce qui a réveillé power_wait.
enum { POWER_BUTTON, POWER_MINUTE, POWER_FAILED };

// Endort la liseuse jusqu'à un appui sur un bouton ou jusqu'à la minute suivante (ou la fin de la minuterie,
// lib/countdown.h, si elle vient avant). Rend POWER_BUTTON,
// POWER_MINUTE (l'heure est à redessiner, puis rappeler power_wait), ou POWER_FAILED (le noyau refuse
// depuis plusieurs minutes : rester éveillé). L'écran doit avoir fini de s'afficher avant (display_wait).
int power_wait(void);

// Après la veille : tout remis comme avant (le wifi revient en fond, en quelques secondes).
void power_sleep_end(void);
