#include "cpu.h"

#include <fcntl.h>
#include <unistd.h>

// Le gouverneur « interactive » de la liseuse : boost à 1 le tient à sa vitesse haute (2 GHz).
#define BOOST "/sys/devices/system/cpu/cpu0/cpufreq/interactive/boost"

void cpu_boost(int on) {
    static int fd = -2; // -2 : pas encore ouvert ; -1 : absent (l'émulateur)
    if (fd == -2) fd = open(BOOST, O_WRONLY);
    if (fd >= 0 && write(fd, on ? "1" : "0", 1) < 0) {} // un échec : on va juste moins vite
}
