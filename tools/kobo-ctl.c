// Sur la liseuse : capturer l'écran, et toucher ou appuyer comme un doigt.
// Lancé depuis le PC par tools/kobo (par ssh). Compilé par « make kobo » (pour la liseuse).
//
//   kobo-ctl info                      la taille et le format de l'écran
//   kobo-ctl screenshot > ecran.ppm    ce que l'app a dessiné (image PPM)
//   kobo-ctl tap X Y                   un toucher, en pixels de l'écran
//   kobo-ctl swipe X1 Y1 X2 Y2 [MS]    un glissé (300 ms par défaut)
//   kobo-ctl press forward|back|power [MS]   un bouton (page ou marche), tenu MS ms (50 par défaut)
//
// La capture lit la mémoire de l'écran : ce que l'app a dessiné, pas ce que l'encre affiche
// (les traces et les couleurs ternes n'y sont pas).
// Toucher et appuyer écrivent dans /dev/input/event1 et event0 : Linux donne ces événements
// à tous ceux qui lisent, comme s'ils venaient de la dalle ou des boutons.

#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#define STEP_MS 16 // un point du glissé toutes les 16 ms, comme une vraie dalle

// Comme lib/buttons.c : KEY_F23 recule, KEY_F24 avance (à vérifier sur la liseuse).
#define KEY_BACK_PAGE KEY_F23
#define KEY_FORWARD_PAGE KEY_F24

static struct fb_var_screeninfo var;
static struct fb_fix_screeninfo fix;

static int open_screen(void) {
    int fd = open("/dev/fb0", O_RDONLY);
    if (fd < 0 || ioctl(fd, FBIOGET_VSCREENINFO, &var) < 0 || ioctl(fd, FBIOGET_FSCREENINFO, &fix) < 0) {
        perror("/dev/fb0");
        return -1;
    }
    return fd;
}

static int info(void) {
    if (open_screen() < 0) return 1;
    printf("écran %ux%u (virtuel %ux%u, décalage %u,%u), %u bits par pixel, rotation %u\n",
           var.xres, var.yres, var.xres_virtual, var.yres_virtual, var.xoffset, var.yoffset,
           var.bits_per_pixel, var.rotate);
    printf("rouge %u/%u, vert %u/%u, bleu %u/%u, transparence %u/%u (décalage/bits)\n",
           var.red.offset, var.red.length, var.green.offset, var.green.length,
           var.blue.offset, var.blue.length, var.transp.offset, var.transp.length);
    printf("ligne %u octets, mémoire %u octets, pilote %s\n", fix.line_length, fix.smem_len, fix.id);
    return 0;
}

static int screenshot(void) {
    if (isatty(1)) {
        fprintf(stderr, "redirige la sortie : kobo-ctl screenshot > ecran.ppm\n");
        return 1;
    }
    int fd = open_screen();
    if (fd < 0) return 1;
    if (var.bits_per_pixel != 32) {
        fprintf(stderr, "%u bits par pixel : seul 32 est prévu\n", var.bits_per_pixel);
        return 1;
    }
    uint8_t *memory = mmap(NULL, fix.smem_len, PROT_READ, MAP_SHARED, fd, 0);
    if (memory == MAP_FAILED) {
        perror("mmap /dev/fb0");
        return 1;
    }
    printf("P6 %u %u 255\n", var.xres, var.yres);
    uint8_t *line = malloc(var.xres * 3);
    for (unsigned y = 0; y < var.yres; y++) {
        const uint32_t *pixel = (const uint32_t *)(memory + (y + var.yoffset) * fix.line_length) + var.xoffset;
        for (unsigned x = 0; x < var.xres; x++) {
            line[x * 3] = pixel[x] >> var.red.offset;
            line[x * 3 + 1] = pixel[x] >> var.green.offset;
            line[x * 3 + 2] = pixel[x] >> var.blue.offset;
        }
        fwrite(line, 3, var.xres, stdout);
    }
    return 0;
}

static void emit(int fd, int type, int code, int value) {
    struct input_event event = {.type = type, .code = code, .value = value};
    if (write(fd, &event, sizeof event) != sizeof event) perror("write");
}

static void sleep_ms(int ms) {
    struct timespec t = {ms / 1000, (ms % 1000) * 1000000L};
    nanosleep(&t, NULL);
}

// Le doigt en (x, y), en pixels de l'écran. La dalle de la Libra Colour est tournée
// d'un quart de tour : on remet ses axes à elle (voir lib/touch.c).
static void finger(int fd, int x, int y, int first) {
    if (first) {
        emit(fd, EV_ABS, ABS_MT_TRACKING_ID, 1);
        emit(fd, EV_KEY, BTN_TOUCH, 1);
    }
    emit(fd, EV_ABS, ABS_MT_POSITION_X, (int)var.yres - 1 - y);
    emit(fd, EV_ABS, ABS_MT_POSITION_Y, x);
    emit(fd, EV_SYN, SYN_REPORT, 0);
}

static int swipe(int x0, int y0, int x1, int y1, int ms) {
    if (open_screen() < 0) return 1;
    int fd = open("/dev/input/event1", O_WRONLY);
    if (fd < 0) {
        perror("/dev/input/event1");
        return 1;
    }
    int steps = ms / STEP_MS > 1 ? ms / STEP_MS : 1;
    for (int i = 0; i <= steps; i++) {
        finger(fd, x0 + (x1 - x0) * i / steps, y0 + (y1 - y0) * i / steps, i == 0);
        sleep_ms(STEP_MS);
    }
    emit(fd, EV_ABS, ABS_MT_TRACKING_ID, -1);
    emit(fd, EV_KEY, BTN_TOUCH, 0);
    emit(fd, EV_SYN, SYN_REPORT, 0);
    return 0;
}

// Le périphérique qui a cette touche (event0 pour les pages ; la marche peut être ailleurs), ouvert en écriture.
static int open_key_device(int code) {
    for (int i = 0; i < 10; i++) {
        char path[32];
        snprintf(path, sizeof path, "/dev/input/event%d", i);
        int fd = open(path, O_WRONLY);
        if (fd < 0) continue;
        unsigned long keys[KEY_MAX / (8 * sizeof(long)) + 1] = {0};
        if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys) >= 0 &&
            (keys[code / (8 * sizeof(long))] >> (code % (8 * sizeof(long)))) & 1) return fd;
        close(fd);
    }
    return open("/dev/input/event0", O_WRONLY);
}

static int press(const char *which, int ms) {
    int code = !strcmp(which, "forward") ? KEY_FORWARD_PAGE : !strcmp(which, "back") ? KEY_BACK_PAGE
             : !strcmp(which, "power") ? KEY_POWER : 0;
    int fd = code ? open_key_device(code) : -1;
    if (!code || fd < 0) {
        if (fd < 0) perror("/dev/input/event0");
        return 1;
    }
    emit(fd, EV_KEY, code, 1);
    emit(fd, EV_SYN, SYN_REPORT, 0);
    sleep_ms(ms);
    emit(fd, EV_KEY, code, 0);
    emit(fd, EV_SYN, SYN_REPORT, 0);
    return 0;
}

int main(int argc, char **argv) {
    const char *command = argc > 1 ? argv[1] : "";
    if (!strcmp(command, "info")) return info();
    if (!strcmp(command, "screenshot")) return screenshot();
    if (!strcmp(command, "tap") && argc == 4) return swipe(atoi(argv[2]), atoi(argv[3]), atoi(argv[2]), atoi(argv[3]), 80);
    if (!strcmp(command, "swipe") && argc >= 6)
        return swipe(atoi(argv[2]), atoi(argv[3]), atoi(argv[4]), atoi(argv[5]), argc > 6 ? atoi(argv[6]) : 300);
    if (!strcmp(command, "press") && argc >= 3) return press(argv[2], argc > 3 ? atoi(argv[3]) : 50);
    fprintf(stderr, "usage : kobo-ctl info | screenshot > ecran.ppm | tap X Y | swipe X1 Y1 X2 Y2 [MS] | press forward|back|power [MS]\n");
    return 1;
}
