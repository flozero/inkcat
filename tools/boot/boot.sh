#!/bin/sh
# Lancé par rcS à la place de Nickel (voir le README, « Boot » et « Mises à jour »).
# Copié sur la liseuse dans /mnt/onboard/.adds/kobo-os/boot.sh par tools/kobo push, et seulement par lui :
# une mise à jour ne change jamais ce fichier. C'est lui qui la met en place, et qui revient à la version d'avant
# si elle ne marche pas. Le vrai démarrage (le wifi, l'accueil) est dans start.sh, qui fait partie de la version.
# Le garder petit : s'il casse, plus rien ne démarre. À essayer avec tools/boot/test-update.sh.
#
# Dans update/ (bin/update prépare tout, ici on ne fait que des renommages, avant que rien ne tourne) :
#   next/       la nouvelle version entière       install-next      le drapeau : la mettre en place
#   previous/   la version d'avant, entière       install-previous  le drapeau : y revenir
#   trial       la version en place est à l'essai, une ligne par démarrage ; start.sh l'enlève quand l'accueil tient
#   failed      l'essai a raté
#   outgoing/   pendant l'essai, la version quittée, entière ; elle ne remplace previous/ qu'une fois l'essai réussi
#   undo        le drapeau : remettre outgoing/     undone    c'est fait, l'accueil le dit
#   bad         les versions à ne plus proposer     log       le journal
# first-boot : tout juste installé par l'app (installer/), une ligne par démarrage ; start.sh l'enlève quand l'accueil
# tient. Sinon, au troisième, retour à l'interface de Kobo : sans ssh, elle seule redonne la mémoire au PC.
# Dans recovery/ (copié comme ce fichier, à part des versions) : bootmenu, le menu du démarrage, et wifi.sh pour ssh.

ROOT=${KOBO_OS_ROOT:-/mnt/onboard/.adds/kobo-os}
cd "$ROOT" || exit 1
mkdir -p update

log() {
    echo "$(date '+%F %T') $*" >> update/log
}

empty() { # un fichier ou un dossier vide
    if [ -d "$1" ]; then [ -z "$(ls -A "$1")" ]; else [ ! -s "$1" ]; fi
}

# Chaque élément de update/$1 (bin, fonts, start.sh…) prend sa place ; celui qui y était va dans update/$2.
# Coupé au milieu, il reprend au démarrage suivant avec ce qui reste dans update/$1. Une coupure pendant un renommage
# peut laisser le nom aux deux endroits : dosfsck (rcS, avant nous) en vide un, on garde l'autre.
swap() {
    mkdir -p "update/$2"
    for new in "update/$1"/*; do
        [ -e "$new" ] || continue # le dossier est vide : tout est fait
        name=${new##*/} old=update/$2/${new##*/}
        if empty "$new"; then # déjà en place
            rm -rf "$new"
            continue
        fi
        if [ -e "$old" ]; then
            if empty "$old"; then rm -rf "$old"; else rm -rf "$name"; fi
        fi
        if [ -e "$name" ]; then
            mv "$name" "$old" || return 1
            sync
        fi
        mv "$new" "$name" || return 1
        sync
    done
}

kobo_interface() { # jusqu'à ce que use-nickel soit enlevé (par l'app, ou tools/kobo os)
    log "$1 : retour à l'interface de Kobo"
    rm -f first-boot
    : > use-nickel
    sync
    reboot
    sleep 60
}

asked() { # un échange est demandé, ou à finir après une coupure
    [ -e update/install-next ] || [ -e update/install-previous ] || [ -e update/undo ]
}

# Le menu : la version en place, ou l'autre (update/$1) ? Rend 0 pour l'autre. Sans réponse, sans menu, ou s'il plante
# ou se bloque : celle en place, sauf si elle a raté son essai ($2 : failed). Le wifi (ssh) n'attend pas la réponse.
other_chosen() {
    sh recovery/wifi.sh up &
    wifi=$!
    timeout -s KILL 15 recovery/bootmenu "$(cat version)" "$(cat "update/$1/version")" $2
    choice=$?
    wait $wifi # start.sh rappelle wifi_up : pas les deux à la fois
    log "menu : $choice $2"
    [ $choice = 11 ] || { [ $choice != 10 ] && [ "$2" = failed ]; }
}

# Quelle version démarrer, s'il y en a une autre : celle quittée pendant un essai, sinon celle d'avant.
choose() {
    other=previous failed=
    [ -e update/trial ] && other=outgoing
    [ -e update/failed ] && failed=failed
    [ -e update/$other/start.sh ] || return
    if other_chosen $other $failed; then
        [ $other = previous ] && : > update/install-previous && return
        cat version >> update/bad # à ne plus proposer
        rm -rf update/release
        : > update/undo
    elif [ -n "$failed" ]; then # encore un essai
        : > update/trial
        rm -f update/failed
    fi
}

if [ -e first-boot ]; then
    echo boot >> first-boot
    sync
    [ "$(wc -l < first-boot)" -ge 3 ] && kobo_interface "l'accueil n'a jamais tenu"
fi

# Une coupure juste après un essai réussi (start.sh, trial_watch) : la version quittée devient previous/.
if ! asked && [ -e update/outgoing/start.sh ] && [ ! -e update/trial ]; then
    rm -rf update/previous
    mv update/outgoing update/previous
fi
if [ -e update/trial ]; then
    echo boot >> update/trial
    [ "$(wc -l < update/trial)" -ge 3 ] && : > update/failed # trois démarrages, et l'accueil n'a jamais tenu
fi
asked || choose
sync
for from in next previous; do
    [ -e update/install-$from ] && swap $from outgoing || continue
    : > update/trial
    rm -f update/failed
    sync
    [ $from = next ] && rm -f update/ready
    rm -rf update/install-$from update/$from
    log "à l'essai : $(cat version)"
done
if [ -e update/undo ] && swap outgoing trash; then
    : > update/undone
    rm -f update/trial update/failed
    sync
    rm -rf update/outgoing update/undo update/trash
    log "remise : $(cat version)"
fi
sync

# start.sh ne s'arrête jamais, sauf une version à l'essai qui ne marche pas.
while [ -f start.sh ]; do
    # Lancé depuis /tmp (nous aussi, par rcS), et nous hors du dossier : un script ouvert sur /mnt/onboard empêcherait
    # de la démonter pour la donner au PC (start.sh, usb_data).
    cp start.sh /tmp/kobo-os-start.sh
    sh /tmp/kobo-os-start.sh &
    cd /
    wait $!
    code=$?
    cd "$ROOT"
    log "start.sh s'est arrêté (code $code)"
    [ -e first-boot ] && kobo_interface "la première installation ne marche pas"
    # L'essai a raté : le menu le dit au démarrage suivant, et remet la version quittée.
    [ -e update/trial ] && [ -e update/outgoing/start.sh ] && : > update/failed && sync && reboot && sleep 60
    sleep 10
done
# Plus de start.sh (la mémoire abîmée ?) : Nickel, plutôt qu'un écran figé.
touch use-nickel && sync && reboot
# fin de boot.sh (rcS et les installateurs cherchent cette ligne : sans elle, le fichier n'est pas entier)
