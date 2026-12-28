#!/bin/sh
# Le démarrage de kobo-os, lancé par boot.sh, que rcS lance à la place de Nickel (voir le README, « Boot »).
# Copié sur la liseuse dans /mnt/onboard/.adds/kobo-os/start.sh par tools/kobo push, ou par une mise à jour.
#
#   1. le wifi d'abord : ssh est la seule porte de secours, il ne doit dépendre d'aucune de nos apps ;
#   2. l'heure par NTP, quand le réseau est là (rcS a déjà lu l'horloge matérielle) ;
#   3. l'accueil (bin/home) en boucle : relancé s'il s'arrête ; s'il plante 3 fois de suite,
#      un écran d'erreur et un nouvel essai toutes les 30 s (une version tout juste installée : celle d'avant revient).
#
# rcS nous donne son environnement : PLATFORM, INTERFACE (wlan0), WIFI_MODULE (wlan_drv_gen4m)...
# Le secours (bin/rescue) : deux appuis rapides sur le bouton de marche arrêtent l'app en cours, l'accueil revient.
# tools/kobo run crée /tmp/kobo-os-manual : la boucle attend qu'il disparaisse (tools/kobo stop), ou que l'app
# lancée se ferme (l'écran ne reste pas figé sur sa dernière image) ;
# pour relancer l'accueil, il crée /tmp/kobo-os-restart : l'arrêt n'est pas compté comme un plantage.
# Le journal : boot.log (celui du démarrage d'avant : boot.log.1).

ROOT=${KOBO_OS_ROOT:-/mnt/onboard/.adds/kobo-os}
MANUAL=/tmp/kobo-os-manual
RESTART=/tmp/kobo-os-restart
WIFI_PAUSE=/tmp/kobo-os-wifi-pause # le lecteur de mangas a coupé le wifi (lib/wifi.h)
HOME_UP=/tmp/kobo-os-home-up # créé par l'accueil, une fois à l'écran (apps/home/version.c)
WIFI_OFF=/tmp/kobo-os-wifi-off # le wifi coupé à la main (lib/wifi.h) ; un redémarrage le rallume
USB_REQUEST=/tmp/kobo-os-usb-request # « Data » choisi dans la barre d'état (lib/usb.h) : usb_data
USB_KEY_DIR=/mnt/usb # une clé USB branchée sur la liseuse (key_watch)
USB_LEAVE=/tmp/kobo-os-usb-leave # « Disconnect » touché pendant le mode données (bin/usbscreen)
ONBOARD=/dev/mmcblk0p12 # la mémoire de la liseuse, /mnt/onboard
GADGET=/sys/kernel/config/usb_gadget/g1
INTERFACE=${INTERFACE:-wlan0}
WIFI_MODULE=${WIFI_MODULE:-wlan_drv_gen4m}
PLATFORM=${PLATFORM:-mt8113t-ntx}

cd $ROOT || exit 1
[ -e boot.log ] && mv -f boot.log boot.log.1
exec > boot.log 2>&1 < /dev/null
echo $$ > /tmp/kobo-os-boot.pid

log() {
    echo "$(date '+%F %T') $*"
}

# Un écran simple (titre, lignes), dessiné par bin/bootscreen ; jamais bloquant.
screen() {
    [ -x bin/bootscreen ] && timeout 10 bin/bootscreen "$@"
}

# L'adresse de la liseuse sur le réseau (vide sans réseau).
address() {
    ip -4 addr show $INTERFACE 2>/dev/null | awk '/inet / { sub("/.*", "", $2); print $2; exit }'
}

# Le wifi : wifi_up et wifi_down, dans wifi.sh (la veille s'en sert aussi : lib/power.c).
[ -f ./wifi.sh ] && . ./wifi.sh || { log "wifi.sh manque : pas de wifi"; wifi_up() { :; }; }

# Surveille le wifi toutes les minutes : un démon arrêté est relancé.
wifi_watch() {
    while :; do
        sleep 60
        # La veille a coupé le wifi : il revient au réveil (sauf si l'app qui dort n'est plus là).
        [ -e /tmp/kobo-os-asleep ] && kill -0 "$(cat /tmp/kobo-os-asleep)" 2>/dev/null && continue
        rm -f /tmp/kobo-os-asleep
        [ -e $WIFI_OFF ] && continue # coupé à la main (Settings) : il reste coupé
        # En pause pendant la lecture (lib/wifi.h) : pareil, tant que l'app qui lit est là.
        [ -e $WIFI_PAUSE ] && kill -0 "$(cat $WIFI_PAUSE)" 2>/dev/null && continue
        rm -f $WIFI_PAUSE
        if ! pidof wpa_supplicant > /dev/null || ! pidof dhcpcd > /dev/null; then
            log "wifi: un démon manque, on relance"
            wifi_up
        fi
    done
}

# La LED du bouton de marche : elle clignote au démarrage et pendant une session ssh, éteinte sinon. Le noyau la
# met à clignoter (timer) au démarrage et rien ne l'arrêtait : c'est Nickel qui l'éteint d'habitude.
LED=/sys/class/leds/LED
led() { # led on | off
    [ -w $LED/trigger ] || return 0
    if [ "$1" = on ]; then
        grep -q '\[timer\]' $LED/trigger || echo timer > $LED/trigger
    else
        grep -q '\[none\]' $LED/trigger || { echo none > $LED/trigger; echo 0 > $LED/brightness; }
    fi
}

# Toutes les 3 s : une session ssh ouverte (« sshd: root@… », comme power_ssh_active) fait clignoter la LED.
led_watch() {
    while :; do
        if ps | grep -q '[s]shd: .*@'; then led on; else led off; fi
        sleep 3
    done
}

# ---------------------------------------------------------------------------
# L'USB (lib/usb.h). extcon dit ce qui est branché : USB=1 un PC, USB_HOST=1 une clé (adaptateur OTG).
# ---------------------------------------------------------------------------

usb_pc() {
    grep -q '^USB=1$' /sys/class/extcon/extcon0/state 2>/dev/null
}

usb_port() {
    cat /sys/class/udc/11211000.usb/state 2>/dev/null
}

# Une clé USB : montée dans /mnt/usb sans rien pouvoir y exécuter (noexec, nosuid, nodev), flush pour écrire
# tout de suite (elle peut partir à tout moment) ; démontée quand elle part. FAT32 seulement (pas d'exFAT
# dans ce noyau).
key_watch() {
    failed=
    while :; do
        dev=$(ls /dev/sd[a-z][0-9] 2>/dev/null | head -n 1)
        [ -z "$dev" ] && dev=$(ls /dev/sd[a-z] 2>/dev/null | head -n 1)
        if grep -q " $USB_KEY_DIR " /proc/mounts; then
            [ -n "$dev" ] || { umount -l $USB_KEY_DIR; log "clé USB retirée"; }
        elif [ -n "$dev" ] && [ "$dev" != "$failed" ]; then
            mkdir -p $USB_KEY_DIR
            if mount -t vfat -o rw,noexec,nosuid,nodev,flush,noatime,utf8,shortname=mixed $dev $USB_KEY_DIR; then
                log "clé USB : $dev dans $USB_KEY_DIR"
                failed=
            else
                log "clé USB : $dev ne se monte pas (FAT32 seulement)"
                failed=$dev
            fi
        fi
        [ -z "$dev" ] && failed=
        sleep 3
    done
}

# Une version tout juste installée est à l'essai (update/trial, first-boot, voir boot.sh) : gardée quand l'accueil s'est
# affiché et que le même tient encore une minute après.
trial_watch() {
    while [ -e update/trial ] || [ -e first-boot ]; do
        pid=$(cat app.pid 2>/dev/null)
        sleep 60
        [ -e $HOME_UP ] && [ "$(cat app.pid 2>/dev/null)" = "$pid" ] && kill -0 "$pid" 2>/dev/null || continue
        rm -f first-boot
        [ -e update/trial ] || continue
        rm -f update/trial
        sync
        rm -rf update/previous && mv update/outgoing update/previous # coupé ici : boot.sh finit
        sync
        log "mise à jour gardée : $(cat version)"
    done
}

# Les boucles de fond. Elles écrivent dans boot.log, sur /mnt/onboard : arrêtées pendant le mode données
# (la mémoire est au PC), relancées après (sur la partition remontée).
watches_start() {
    wifi_watch &
    WIFI_WATCH=$!
    led_watch &
    LED_WATCH=$!
    key_watch &
    KEY_WATCH=$!
    bin/rescue >> /tmp/kobo-os-rescue.log 2>&1 &
    RESCUE=$!
    trial_watch &
    TRIAL_WATCH=$!
    clock_watch &
    CLOCK_WATCH=$!
}

watches_stop() {
    kill $WIFI_WATCH $LED_WATCH $KEY_WATCH $RESCUE $TRIAL_WATCH $CLOCK_WATCH 2>/dev/null
    killall -q update backup mangas media # en fond, ils écrivent peut-être sur la mémoire (mangas, media : les téléchargements)
}

# Le mode données, comme Nickel (/usr/local/Kobo/udev/usb, mtk_usb) : /mnt/onboard démonté et donné au PC
# (un gadget mass_storage), jusqu'à ce que le PC l'éjecte, que le câble parte ou que « Disconnect » soit touché ;
# puis vérifiée (dosfsck), remontée. L'écran : bin/usbscreen, copié dans /tmp (un programme lancé depuis
# /mnt/onboard l'empêcherait d'être vraiment démonté) ; sans lui, celui de bootscreen, sans bouton.
usb_screen() {
    rm -rf /tmp/usbscreen $USB_LEAVE
    mkdir -p /tmp/usbscreen/bin /tmp/usbscreen/fonts
    if cp bin/usbscreen /tmp/usbscreen/bin/ && cp fonts/NotoSans-Regular.ttf fonts/NotoSans-Bold.ttf /tmp/usbscreen/fonts/; then
        (cd / && exec /tmp/usbscreen/bin/usbscreen $USB_LEAVE > /tmp/usbscreen/log 2>&1) &
        USB_SCREEN=$!
    else
        USB_SCREEN=
        screen "Connected to a computer" "The eReader is a USB drive on the computer." "Eject it there, or unplug the cable, to come back."
    fi
}

# Démonte /mnt/onboard pour de vrai : ce qui la tient encore (un fichier ouvert, un dossier courant) est arrêté, sauf
# nous et boot.sh. Rend 1 si elle est toujours tenue : détachée seulement (umount -l), l'ancienne resterait dans le
# noyau pendant que le PC écrit, et la remonter la rendrait telle quelle, périmée. Il faudra alors redémarrer.
onboard_release() {
    i=0
    while ! umount /mnt/onboard; do
        for p in /proc/[0-9]*; do
            pid=${p#/proc/}
            [ $pid = $$ ] || [ $pid = $PPID ] && continue
            ls -l $p/cwd $p/exe $p/fd 2>/dev/null | grep -q '> /mnt/onboard' || continue
            log "usb : $pid tient la mémoire, arrêté : $(tr '\0' ' ' < $p/cmdline)"
            kill $pid
        done
        [ $i -ge 5 ] && umount -l /mnt/onboard && return 1
        i=$((i + 1))
        sleep 1
    done
}

# Depuis combien de secondes le PC n'écrit plus (quiet) : les compteurs d'écriture du noyau ne bougent plus (onboard est
# la seule mémoire où l'on écrit ici). Appelé chaque seconde.
usb_count() {
    now=$(grep -E '^nr_(dirtied|written) ' /proc/vmstat)
    if [ "$now" = "$before" ]; then quiet=$((quiet + 1)); else quiet=0; fi
    before=$now
}

# « Disconnect » sans avoir éjecté : un PC garde jusqu'à 45 s ce qu'il a à écrire (Linux : 30 s, plus 15 s entre deux
# passages). Reprendre la mémoire avant, c'est perdre des fichiers (vu le 27 décembre : boot.sh vide). 2 min au plus.
usb_quiet() {
    i=0
    while usb_pc && [ $quiet -lt 45 ] && [ $i -lt 120 ]; do sleep 1; usb_count; i=$((i + 1)); done
}

# La version copiée par le PC est entière ? Sa liste (sums) vient avec elle. Sans « md5sum -c » ici, on ne sait pas : oui.
next_complete() {
    md5sum /dev/null > /tmp/kobo-os-sums && md5sum -c /tmp/kobo-os-sums > /dev/null 2>&1 || return 0
    [ -s update/next/sums ] && (cd update/next && md5sum -c sums > /dev/null 2>&1)
}

usb_data() {
    rm -f $USB_REQUEST
    usb_pc || { log "usb : pas de PC branché, rien à faire"; return; }
    log "usb : la mémoire va au PC"
    usb_screen
    watches_stop
    cd /
    exec >> /tmp/kobo-os-usb.log 2>&1
    sync
    released=yes
    onboard_release || { released=no; log "usb : la mémoire est encore tenue, on redémarrera"; }
    mkdir -p $GADGET/strings/0x409 $GADGET/configs/c.1/strings/0x409 $GADGET/functions/mass_storage.0/lun.0
    echo 0x2237 > $GADGET/idVendor
    echo 0x4237 > $GADGET/idProduct
    echo Kobo > $GADGET/strings/0x409/manufacturer
    echo eReader > $GADGET/strings/0x409/product
    echo kobo-os > $GADGET/configs/c.1/strings/0x409/configuration
    echo 1 > $GADGET/functions/mass_storage.0/lun.0/removable
    echo $ONBOARD > $GADGET/functions/mass_storage.0/lun.0/file
    [ -e $GADGET/configs/c.1/mass_storage.0 ] || ln -s $GADGET/functions/mass_storage.0 $GADGET/configs/c.1/
    echo 11211000.usb > $GADGET/UDC
    log "usb : données"
    # Le PC la prend (le port passe à « configured », 30 s au plus), puis la rend : éjectée (lun.0/file se vide,
    # Windows, macOS), le port éteint (« addressed » : udisksctl power-off sous Linux), le câble parti, ou « Disconnect ».
    quiet=0
    before=
    i=0
    while usb_pc && [ ! -e $USB_LEAVE ] && [ "$(usb_port)" != configured ] && [ $i -lt 30 ]; do sleep 1; i=$((i + 1)); done
    while usb_pc && [ ! -e $USB_LEAVE ] && [ "$(usb_port)" = configured ] && [ -n "$(cat $GADGET/functions/mass_storage.0/lun.0/file 2>/dev/null)" ]; do
        sleep 1
        usb_count
    done
    [ -e $USB_LEAVE ] && log "usb : « Disconnect »" && usb_quiet
    log "usb : rendue (port $(usb_port))"
    echo "" > $GADGET/UDC
    [ -n "$USB_SCREEN" ] && kill $USB_SCREEN 2>/dev/null
    rm -rf /tmp/usbscreen $USB_LEAVE
    sync
    [ $released = yes ] || { sync; reboot; sleep 60; }
    log "usb : fini, vérification de la partition"
    if ! { dosfsck -a -w $ONBOARD || dosfsck -a -w $ONBOARD || dosfsck -a -w $ONBOARD; }; then
        log "usb : partition abîmée, redémarrage"
        reboot
    fi
    mount -t vfat -o noatime,nodiratime,fmask=0022,dmask=0022,shortname=mixed,utf8,errors=remount-ro $ONBOARD /mnt/onboard
    cd $ROOT
    exec >> boot.log 2>&1
    cat /tmp/kobo-os-usb.log && rm -f /tmp/kobo-os-usb.log
    rm -rf /mnt/onboard/fsck* /mnt/onboard/FSCK*
    watches_start
    log "usb : retour à l'accueil"
}

# L'éclairage d'avant (luminosité, chaleur), gardé par le centre de contrôle dans data/system/settings.json.
# La chaleur y va de 0 (froid) à max_color ; le fichier color du driver va à l'envers.
light_restore() {
    light=/sys/class/backlight/lm3630a_led
    settings=data/system/settings.json
    [ -e $settings ] || return
    brightness=$(sed -n 's/.*"brightness":[^0-9]*\([0-9]*\).*/\1/p' $settings)
    warmth=$(sed -n 's/.*"warmth":[^0-9]*\([0-9]*\).*/\1/p' $settings)
    [ -n "$warmth" ] && echo $(($(cat $light/max_color) - warmth)) > $light/color
    [ -n "$brightness" ] && echo $brightness > $light/brightness
    log "éclairage : luminosité ${brightness:-?}, chaleur ${warmth:-?}"
}

# L'heure par NTP, une fois le réseau là (au plus 3 minutes d'attente), puis dans l'horloge matérielle.
clock_sync() {
    i=0
    while [ -z "$(address)" ] && [ $i -lt 180 ]; do sleep 1; i=$((i + 1)); done
    log "réseau : $(address) (après ${i} s)"
    # Le drapeau boot-trial (créé à la main, pour essayer un nouveau start.sh) : sans réseau, Nickel au
    # prochain démarrage, une seule fois. Il est retiré au début de chaque démarrage.
    if [ -z "$(address)" ] && [ $trial = 1 ]; then
        log "boot-trial : pas de réseau, on redémarre sur Nickel"
        touch use-nickel
        sync
        reboot
    fi
    if sh clock.sh; then log "heure réglée par NTP"; else log "NTP : pas de réponse"; fi
}

# Le wifi est venu plus tard (choisi à la main, la première fois) : on essaie chaque minute, jusqu'à être à l'heure.
clock_watch() {
    while [ ! -e /tmp/kobo-os-clock ]; do
        sleep 60
        [ -n "$(address)" ] && [ ! -e /tmp/kobo-os-clock ] && sh clock.sh && log "heure réglée par NTP"
    done
}

# Les scripts udev de Kobo (/usr/local/Kobo/udev/bat, ac, usb…) écrivent chaque événement matériel
# dans le tube /tmp/nickel-hardware-status, que Nickel lisait. Sans lecteur, chacun reste bloqué :
# des centaines de shells en 2 h. On le vide ; les derniers événements vont dans /tmp/kobo-os-hardware.
hardware_drain() {
    cd / # elle continue pendant le mode données : rien d'ouvert sur /mnt/onboard
    exec > /dev/null 2>&1
    while true; do
        cat /tmp/nickel-hardware-status 2>/dev/null | while read -r line; do
            echo "$(date '+%H:%M:%S') $line" >> /tmp/kobo-os-hardware
            [ $(wc -l < /tmp/kobo-os-hardware) -gt 200 ] && tail -n 100 /tmp/kobo-os-hardware > /tmp/kobo-os-hardware.new \
                && mv /tmp/kobo-os-hardware.new /tmp/kobo-os-hardware
        done
        [ -p /tmp/nickel-hardware-status ] || mkfifo /tmp/nickel-hardware-status
    done
}

log "démarrage de kobo-os"
led on # elle clignote jusqu'à l'accueil
hardware_drain &
# rcS n'affiche plus l'écran de remise à zéro : ses raisons, s'il y en a, vont dans le journal.
if [ -s /tmp/kobo-os-reset-reasons ]; then
    while read -r line; do log "ATTENTION, rcS aurait proposé la remise à zéro : $line"; done < /tmp/kobo-os-reset-reasons
fi
# L'app d'installation dépose toujours KoboRoot.tgz ; rcS déjà changé, il n'a pas servi.
[ -e installing ] && rm -f /mnt/onboard/.kobo/KoboRoot.tgz installing
# Le SSH de Kobo ouvre toujours un terminal et oublie la commande demandée (ssh kobo ls) : tools/kobo en a besoin.
# Toujours après le choix du mot de passe, que ce script de Kobo demande la première fois.
SSH_LOGIN=${SSH_LOGIN:-/etc/ssh/initial_ssh_setup.sh}
if [ -f $SSH_LOGIN ] && ! grep -q SSH_ORIGINAL_COMMAND $SSH_LOGIN; then
    sed -i 's,^exec /bin/sh$,[ -n "$SSH_ORIGINAL_COMMAND" ] \&\& exec /bin/sh -c "$SSH_ORIGINAL_COMMAND"\n&,' $SSH_LOGIN
    log "ssh : les commandes sont permises"
fi
# Le mot de passe choisi dans l'installateur : mis une fois, puis effacé.
if [ -e /mnt/onboard/.kobo/ssh-password ]; then
    sh ssh.sh password < /mnt/onboard/.kobo/ssh-password && log "ssh : le mot de passe est choisi"
    rm -f /mnt/onboard/.kobo/ssh-password
    sync
fi
trial=0
if [ -e boot-trial ]; then trial=1; rm -f boot-trial; sync; fi
light_restore
screen "Inkcat" "Starting..." &
killall -q on-animator.sh # l'animation de Kobo, si rcS l'a lancée

wifi_up
log "wifi lancé"
clock_sync &

touch /tmp/kobo-os-usb-ready # l'accueil peut proposer le mode données (lib/usb.h)
watches_start # le wifi, la LED (l'accueil arrive : elle s'éteint, sauf session ssh), la clé USB

# L'accueil, en boucle.
fails=0
while :; do
    if [ -e $MANUAL ]; then # une app lancée à la main (tools/kobo run)
        fails=0
        sleep 1
        # Elle s'est fermée : l'accueil revient.
        kill -0 "$(cat app.pid 2>/dev/null)" 2>/dev/null || { rm -f $MANUAL; log "l'app lancée à la main s'est fermée"; }
        continue
    fi
    # L'accueil s'est arrêté pendant la veille : l'éclairage et le wifi reviennent.
    if [ -e /tmp/kobo-os-asleep ]; then
        rm -f /tmp/kobo-os-asleep
        log "arrêté pendant la veille : éclairage et wifi remis"
        light_restore
        [ -e $WIFI_OFF ] || wifi_up &
    fi
    start=$(date +%s)
    # Le journal de la fois d'avant reste dans app.log.prev (après un plantage ou un redémarrage forcé).
    [ -s app.log ] && mv -f app.log app.log.prev
    rm -f $HOME_UP
    # setsid : l'accueil a son propre groupe, que tools/kobo run arrête d'un coup (kill -- -pid).
    setsid bin/home > app.log 2>&1 &
    pid=$!
    echo $pid > app.pid
    wait $pid
    status=$?
    [ "$(cat app.pid 2>/dev/null)" = $pid ] && rm -f app.pid
    [ -e $MANUAL ] && continue
    if [ -e $USB_REQUEST ]; then # « Data » : l'accueil s'est fermé pour ça
        usb_data
        fails=0
        # Débranchée pendant que le PC écrivait : boot.sh n'est plus entier ? rcS en a gardé une copie au démarrage.
        if [ -e boot.sh ] && ! tail -n 1 boot.sh | grep -q '^# fin de boot.sh' && [ -s /tmp/kobo-os-boot.sh ]; then
            cp /tmp/kobo-os-boot.sh boot.sh
            log "usb : boot.sh n'était pas entier, remis"
        fi
        if [ -e update/install-next ] && ! next_complete; then
            rm -rf update/install-next update/next installing /mnt/onboard/.kobo/KoboRoot.tgz
            sync
            log "usb : la nouvelle version n'est pas entière, abandonnée"
            screen "The copy was cut" "Nothing has changed on the eReader." "Install again, and eject it on the computer before you unplug it."
            sleep 15
        fi
        # L'app d'installation est passée par là : Inkcat enlevé, ou l'interface de Kobo demandée ; une version à
        # installer, elle, continue plus bas.
        if [ ! -e boot.sh ] || [ -e use-nickel ]; then sync; reboot; sleep 60; fi
        [ -e update/install-next ] || continue
    fi
    if [ -e $RESTART ]; then # relancé par tools/kobo run
        rm -f $RESTART
        fails=0
        continue
    fi
    if [ -e update/install-next ] || [ -e update/install-previous ]; then # demandé dans Settings : boot.sh le fait au démarrage
        log "mise à jour : redémarrage"
        screen "Updating" "The eReader restarts."
        sync
        reboot
        sleep 60
        continue
    fi
    if [ $(($(date +%s) - start)) -ge 60 ]; then fails=0; fi
    fails=$((fails + 1))
    log "bin/home s'est arrêté (code $status), $fails fois de suite"
    # Une version à l'essai qui plante : boot.sh remet celle d'avant.
    [ $fails -ge 3 ] && [ -e first-boot ] && exit 1 # boot.sh : l'interface de Kobo
    [ $fails -ge 3 ] && [ -e update/trial ] && [ -e update/outgoing/start.sh ] && exit 1
    if [ $fails -ge 3 ]; then
        screen "Home keeps crashing" "Retrying in 30 s" "ssh root@$(address)" "Log: .adds/kobo-os/boot.log"
        sleep 30
    else
        sleep 1
    fi
done
