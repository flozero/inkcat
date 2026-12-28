#!/bin/sh
# Essaie boot.sh (l'installation d'une mise à jour, le retour en arrière, le menu) dans une fausse racine, sur le PC,
# avec « busybox ash » comme sur la liseuse (sh sans busybox). La liseuse « s'éteint » avant chaque commande de boot.sh,
# l'une après l'autre, puis redémarre : à la fin, une version entière tourne toujours, et data/ n'a pas bougé.
#
#   tools/boot/test-update.sh
BOOT=$(cd "$(dirname "$0")" && pwd)/boot.sh
SHELL_COMMAND=$(command -v busybox > /dev/null && echo "busybox ash" || echo sh)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
export WORK KOBO_OS_ROOT="$WORK/root" CUT CUT_MODE
U=$KOBO_OS_ROOT/update
CUT=0 CUT_MODE=before failed=0

# boot.sh redémarre la liseuse : ici c'est le PC. La fonction reboot (plus bas) l'arrête ; si un script lancé à part ne
# la voit pas, ces faux programmes passent avant les vrais.
mkdir "$WORK/safe"
for name in reboot poweroff halt shutdown; do
    printf '#!/bin/sh\necho "%s" >> "$WORK/real-reboot"\n' $name > "$WORK/safe/$name"
    chmod +x "$WORK/safe/$name"
done
PATH=$WORK/safe:$PATH

# Une version entière dans le dossier $1, de nom $2 ; son start.sh : good (l'accueil tient), crash (3 plantages),
# frozen (il ne tient jamais, mais ne s'arrête pas : on éteint la liseuse à la main), broken (illisible).
version() {
    mkdir -p "$1/bin" "$1/fonts"
    for file in bin/home fonts/font version wifi.sh; do echo "$2" > "$1/$file"; done
    {
        # Tout doit être de la même version : jamais un mélange.
        echo '[ "$(cat bin/home fonts/font version wifi.sh | sort -u)" = '"$2 ] || { echo mixed > \$WORK/ran; kill -9 \$PPID; exit; }"
        echo "echo $2 > \$WORK/ran"
        case "$3" in
        good) # comme trial_watch, dans le vrai start.sh
            echo '[ -e update/trial ] && rm -f update/trial && rm -rf update/previous && mv update/outgoing update/previous'
            echo 'kill -9 $PPID' ;;
        crash) echo 'exit 1' ;;
        frozen) echo 'kill -9 $PPID' ;;
        broken) echo 'if then (' ;;
        esac
    } > "$1/start.sh"
}

# La racine de départ : v2 en place, v1 avant elle ; v3 (de la sorte $1) prête et demandée, comme « update install ».
prepare() {
    rm -rf "$KOBO_OS_ROOT"
    mkdir -p "$KOBO_OS_ROOT/data" "$KOBO_OS_ROOT/recovery" "$U"
    echo mine > "$KOBO_OS_ROOT/data/file"
    version "$KOBO_OS_ROOT" v2 good
    version "$U/previous" v1 good
    version "$U/next" v3 "$1"
    touch "$U/ready" "$U/install-next"
    echo 'echo wifi >> "$WORK/menu"' > "$KOBO_OS_ROOT/recovery/wifi.sh"
    printf '#!/bin/sh\necho "$*" >> "$WORK/menu"\nexit $(cat "$WORK/answer")\n' > "$KOBO_OS_ROOT/recovery/bootmenu"
    chmod +x "$KOBO_OS_ROOT/recovery/bootmenu"
    answer default
}

# Ce que répond le menu : 10 (la version en place), 11 (l'autre), ou « default » : il plante (boot.sh choisit).
answer() {
    if [ "$1" = default ]; then echo 139; else echo "$1"; fi > "$WORK/answer"
}

# Un démarrage. Les commandes qui touchent au disque sont comptées ; la CUT-ième coupe le courant : juste avant (CUT_MODE
# before), ou pour mv au milieu : le nom reste aux deux endroits et dosfsck en vide un, le nouveau (target) ou
# l'ancien (source).
boot() {
    echo 0 > "$WORK/steps"
    : > "$WORK/menu"
    ( $SHELL_COMMAND -c '
        step() {
            count=$(($(cat "$WORK/steps") + 1))
            echo $count > "$WORK/steps"
            [ $count = "$CUT" ] || return 0
            if [ "$CUT_MODE" != before ] && [ "$1" = mv ]; then
                cp -r "$2" "$3"
                [ $CUT_MODE = target ] && empty_it "$3" || empty_it "$2"
            fi
            kill -9 $$
        }
        empty_it() { if [ -d "$1" ]; then command rm -rf "$1"; command mkdir "$1"; else : > "$1"; fi; }
        mv() { step mv "$@"; command mv "$@"; }
        rm() { step rm "$@"; command rm "$@"; }
        mkdir() { step mkdir "$@"; command mkdir "$@"; }
        sync() { step sync; }
        reboot() { kill -9 $$; }
        sleep() { kill -9 $$; }
        . "$0"' "$BOOT" > "$WORK/out" 2>&1
    true ) 2> /dev/null # sans les « Killed » du shell
}

boots() { # combien de fois, sans coupure
    CUT=0
    for _ in $(seq "$1"); do boot; done
}

check() { # ce qu'on essaie, puis un test (les arguments de [ )
    what=$1
    shift
    [ "$@" ] && return
    echo "RATÉ : $what : [ $* ]"
    ls "$U"
    failed=1
}

expect() { # ce qu'on essaie, la version qui doit tourner, celle qui doit être dans previous/ (vide : aucune)
    check "$1" "$(cat "$WORK/ran" 2> /dev/null)" = "$2"
    check "$1 : previous, entière" "$(cd "$U/previous" 2> /dev/null && cat bin/home fonts/font version wifi.sh | sort | uniq -c | xargs)" = "${3:+4 $3}"
    [ -z "$3" ] || check "$1 : previous/start.sh" -s "$U/previous/start.sh"
    check "$1 : data" "$(cat "$KOBO_OS_ROOT/data/file")" = mine
}

# Le début de l'essai $1, avant le démarrage à couper.
scene() {
    case "$1" in
    install) prepare good ;;
    failed) prepare crash; boots 1 ;; # le menu, puis le retour
    frozen) prepare frozen; boots 3 ;;
    "go back") prepare good; rm -rf "$U/install-next" "$U/ready" "$U/next"; touch "$U/install-previous" ;;
    "kept, not renamed") prepare good; rm -rf "$U/install-next" "$U/ready"; mv "$U/next" "$U/outgoing" ;; # coupé dans start.sh
    esac
}

cut_everywhere() { # l'essai, la version attendue à la fin, celle dans previous/
    for CUT_MODE in before target source; do
        cut=0 steps=1
        while [ "$cut" -lt "$steps" ]; do
            cut=$((cut + 1))
            CUT=0
            scene "$1"
            : > "$WORK/ran"
            CUT=$cut
            boot
            steps=$(($(cat "$WORK/steps") + 1))
            boots 6
            expect "$1, coupé à l'étape $cut ($CUT_MODE)" "$2" "$3"
        done
        echo "$1 : coupé à $((cut - 1)) étapes ($CUT_MODE)"
    done
}

for script in "$BOOT" "$(dirname "$BOOT")"/start.sh "$(dirname "$BOOT")"/wifi.sh "$(dirname "$BOOT")"/bt.sh "$(dirname "$BOOT")"/clock.sh "$(dirname "$BOOT")"/ssh.sh; do
    $SHELL_COMMAND -n "$script" || failed=1
done

prepare good; boots 1
expect "une mise à jour" v3 v2
check "pas de menu juste après Install" ! -s "$WORK/menu"
boots 1
expect "le menu sans réponse" v3 v2
check "le wifi, puis le menu" "$(sort "$WORK/menu" | tr '\n' ,)" = "v3 v2,wifi,"
answer 10; boots 1
expect "le menu : la version en place" v3 v2
answer 11; boots 1
expect "le menu : l'autre" v2 v3
boots 1
expect "le menu : de nouveau l'autre" v3 v2
rm "$KOBO_OS_ROOT/recovery/bootmenu"; boots 1
expect "pas de menu : la version en place" v3 v2
rm -rf "$KOBO_OS_ROOT/recovery" "$U/previous"; boots 1
expect "une seule version" v3 ""
check "une seule version : pas de menu" ! -s "$WORK/menu"

for kind in crash broken; do
    prepare $kind; boots 1
    check "$kind : raté" -e "$U/failed"
    boots 1
    expect "$kind : retour" v2 v1
    check "$kind : le menu le dit" "$(grep -c 'v3 v2 failed' "$WORK/menu")" = 1
    check "$kind : dans bad" "$(cat "$U/bad")" = v3
    check "$kind : l'accueil le dira" -e "$U/undone"
done
prepare crash; boots 1; answer 10; boots 1
expect "raté, mais essayé encore" v3 v1
check "raté, mais essayé encore : de nouveau raté" -e "$U/failed"
prepare crash; rm -rf "$KOBO_OS_ROOT/recovery"; boots 2
expect "raté, sans menu : retour" v2 v1

prepare frozen; boots 3
expect "figé : encore à l'essai" v3 v1
boots 1
expect "figé : retour au 4e démarrage" v2 v1

prepare good; rm "$U/install-next"; boots 1
expect "prête mais pas acceptée" v2 v1

scene "go back"; boots 1
expect "Go back" v1 v2
version "$U/next" v3 good; touch "$U/install-next"; boots 1
expect "Go back, puis une mise à jour" v3 v1

cut_everywhere install v3 v2
cut_everywhere failed v2 v1
cut_everywhere frozen v2 v1
cut_everywhere "go back" v1 v2
cut_everywhere "kept, not renamed" v2 v3

[ ! -e "$WORK/real-reboot" ] || { echo "RATÉ : le vrai reboot a été appelé"; failed=1; }
[ $failed = 0 ] && echo "tout va bien ($SHELL_COMMAND)"
exit $failed
