#!/bin/sh
# La fin de l'installation, sur la liseuse. L'app (installer/) copie Inkcat par USB et dépose KoboRoot.tgz, que le rcS
# de Kobo déballe au démarrage : ce fichier, patch-rcs.sh et la règle udev qui nous lance au démarrage d'après.
# Ici on change rcS (patch-rcs.sh), une seule fois, puis on redémarre sur Inkcat. Au moindre doute on ne change rien :
# la liseuse reste sur l'interface de Kobo, et install.log dit pourquoi (l'app le montre).
#
# $1 : la racine du système, pour les essais (installer/reader/test.sh).
SYSTEM=${1:-}
ROOT=$SYSTEM/mnt/onboard/.adds/kobo-os
RCS=$SYSTEM/etc/init.d/rcS
HERE=$SYSTEM/usr/local/inkcat

# udev attend la fin de ce qu'il lance, et peut le tuer : on se détache. Il peut aussi nous lancer deux fois.
if [ "$2" != detached ]; then
    setsid sh "$0" "$SYSTEM" detached > /dev/null 2>&1 < /dev/null &
    exit 0
fi
mkdir "$SYSTEM/tmp/inkcat-install" 2> /dev/null || exit 0

log() {
    echo "$(date '+%F %T') $*" >> "$ROOT/install.log"
}

finish() { # ne plus jamais être relancé
    rm -f "$SYSTEM/etc/udev/rules.d/99-inkcat.rules" "$ROOT/installing"
    rm -rf "$HERE"
    sync
}

stop() {
    log "stopped: $*"
    rm -f "$RCS.new"
    finish
    exit 1
}

# La mémoire est montée avant nous par rcS ; au cas où, on l'attend.
i=0
while [ ! -d "$ROOT" ] && [ $i -lt 30 ]; do sleep 1; i=$((i + 1)); done
[ -d "$ROOT" ] || exit 1 # au prochain démarrage
[ -s "$ROOT/boot.sh" ] && [ -s "$ROOT/start.sh" ] && [ -s "$ROOT/bin/home" ] || stop "Inkcat is not complete"
# Débranchée trop tôt : des fichiers vides ou coupés. La liste vient avec la version (tools/release package).
if [ -e "$ROOT/sums" ] && ! (cd "$ROOT" && md5sum -c sums > /dev/null 2>&1); then stop "the copy was cut, install again"; fi

if grep -q KOBO_OS_BOOT "$RCS"; then
    log "startup script: already changed"
else
    sh "$HERE/patch-rcs.sh" < "$RCS" > "$RCS.new" 2>> "$ROOT/install.log" || stop "unknown startup script"
    [ -s "$RCS.new" ] && sh -n "$RCS.new" || stop "the new startup script is not valid"
    cp -p "$RCS" "$RCS.orig" || stop "cannot keep the startup script"
    chmod 755 "$RCS.new"
    sync
    mv "$RCS.new" "$RCS" || stop "cannot change the startup script"
fi
log "installed: $(cat "$ROOT/version")"
finish
[ -n "$SYSTEM" ] || reboot
