#include "usb.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

int usb_state(void) {
    FILE *f = fopen("/sys/class/extcon/extcon0/state", "r");
    if (!f) return USB_NONE;
    char line[64];
    int state = USB_NONE;
    while (fgets(line, sizeof line, f)) {
        if (!strcmp(line, "USB=1\n")) state = USB_PC;
        if (!strcmp(line, "USB_HOST=1\n")) state = USB_KEY;
    }
    fclose(f);
    return state;
}

int usb_data_ready(void) {
    return access("/tmp/kobo-os-usb-ready", F_OK) == 0;
}

void usb_request_data(void) {
    FILE *f = fopen(USB_REQUEST, "w");
    if (f) fclose(f);
}

int usb_requested(void) {
    if (access(USB_REQUEST, F_OK) != 0) return 0;
    if (usb_data_ready()) return 1;
    unlink(USB_REQUEST); // personne pour s'en occuper
    return 0;
}

int usb_key_mounted(void) {
    FILE *f = fopen("/proc/mounts", "r");
    if (!f) return 0;
    char line[512];
    int found = 0;
    while (!found && fgets(line, sizeof line, f)) found = strstr(line, " " USB_KEY_DIR " ") != NULL;
    fclose(f);
    return found;
}
