#!/bin/sh
# Met la liseuse à l'heure par Internet (NTP), et son horloge matérielle avec. start.sh au démarrage, et Settings → Date
# and time. Rend 0 si c'est fait ; /tmp/kobo-os-clock le dit à start.sh, qui essaie sinon de nouveau.
timeout 30 ntpd -n -q -p pool.ntp.org > /dev/null 2>&1 || exit 1
hwclock -w -u
touch /tmp/kobo-os-clock
