#include "input.h"

#include <poll.h>

#include "buttons.h"
#include "touch.h"

int input_wait(int timeout_ms) {
    struct pollfd wait[3] = {
        {touch_fd(), POLLIN, 0},   // -1 : poll l'ignore
        {buttons_fd(), POLLIN, 0},
        {buttons_power_fd(), POLLIN, 0}, // le bouton de marche, s'il est à part
    };
    return poll(wait, 3, timeout_ms) > 0;
}
