#!/bin/bash
# Refait toutes les captures du site (static/shots/*.png) avec l'émulateur, sans fenêtre et sans réseau.
#
#   site/tools/screenshots.sh BUILD [ÉMULATEUR]
#
# BUILD : un dossier build après « make » (bin, fonts, certs, images, dict). Rien n'y est écrit et ses données (data/)
# ne sont pas lues : tout est copié à part, avec des données inventées (demo.py).
# ÉMULATEUR : ../kobo-emulator à côté du dépôt, par défaut. Il faut Linux, Python avec Pillow, ImageMagick,
# rsvg-convert, ffmpeg et unshare ; le réseau, seulement la première fois (les livres, gardés dans site/.books).
set -e
SITE=$(cd "$(dirname "$0")/.." && pwd)
BUILD=$(cd "${1:?usage : screenshots.sh BUILD [ÉMULATEUR]}" && pwd)
EMU=$(cd "${2:-$SITE/../../kobo-emulator}" && pwd)

# Un réseau à part, avec un faux wlan0 : l'adresse de ce PC n'apparaît pas, et rien ne sort.
if [ "$SHOTS_INSIDE" != 1 ]; then
    WORK=$(mktemp -d)
    trap 'rm -rf "$WORK"' EXIT
    mkdir -m 700 "$WORK/run"
    mkdir "$WORK/build" "$WORK/staged" "$WORK/emu"
    cp -rL "$BUILD/bin" "$BUILD/fonts" "$BUILD/certs" "$BUILD/images" "$BUILD/dict" "$WORK/staged/"
    cp -r "$EMU/kobo-emu" "$EMU/emuctl" "$EMU/rootfs" "$WORK/emu/"
    # Toujours vers 10 h 24, quelle que soit l'heure ici : l'heure se voit sur chaque capture.
    minutes=$((10#$(date -u +%H) * 60 + 10#$(date -u +%M) - 624))
    export TZ="DEMO$(printf '%+d:%02d' $((minutes / 60)) $((${minutes#-} % 60)))"
    python3 "$SITE/tools/demo.py" "$WORK/staged" "$SITE/.books"
    SHOTS_INSIDE=1 WORK="$WORK" unshare -rnm "$0" "$BUILD" "$EMU"
    python3 "$SITE/tools/gestures.py"
    exit
fi
mount -t tmpfs -o size=29g tmpfs "$WORK/build" # la mémoire d’une liseuse, pas celle de ce PC
cp -a "$WORK/staged/." "$WORK/build/"
ip link add wlan0 type dummy
ip addr add 192.168.1.20/24 dev wlan0
ip link set wlan0 up
export XDG_RUNTIME_DIR="$WORK/run" SDL_VIDEODRIVER=dummy WEATHER_OFFLINE=1
OUT=$SITE/static/shots
mkdir -p "$OUT"
ctl() { "$WORK/emu/emuctl" "$@" > /dev/null; }

# app NOM [arguments…] : lance bin/NOM et attend qu'il soit dessiné.
app() {
    name=$1
    shift
    "$WORK/emu/kobo-emu" --fast --ideal --mute -- "$WORK/build/bin/$name" "$@" >> "$WORK/log" 2>&1 &
    pid=$!
    ctl wait 900 15000
}
# tap X Y [X Y…] : des touchers, l'un après l'autre.
tap() {
    while [ $# -gt 0 ]; do ctl tap "$1" "$2"; shift 2; ctl wait 700 15000 || true; done
}
# shot NOM : la capture, telle que l'app l'a dessinée, réduite à 840 points de large.
shot() {
    ctl screenshot --clean "$WORK/shot.png"
    magick "$WORK/shot.png" -filter Lanczos -resize 840x -strip -colors 256 -define png:compression-level=9 "$OUT/$1.png"
    echo "$1"
}
stop() {
    ctl stop || true
    wait "$pid" || true
}
# hold X Y : un appui long.
hold() {
    ctl swipe "$1" "$2" "$1" "$2" 900
    ctl wait
}
# dots NOM : un morceau de la couverture d'un livre, point par point. Devant le point (x, y), le filtre laisse passer la
# composante (x + y + 1) % 3 : c'est elle, la valeur du point.
dots() {
    ctl screenshot --clean "$WORK/shot.png"
    python3 - "$WORK/shot.png" "$OUT/$1.png" << 'END'
import sys
from PIL import Image
shot, (left, top, size) = Image.open(sys.argv[1]).convert("RGB"), (330, 505, 120)
out = Image.new("L", (size, size))
for y in range(size):
    for x in range(size):
        out.putpixel((x, y), shot.getpixel((left + x, top + y))[(left + x + top + y + 1) % 3])
print(sys.argv[2], len(out.getcolors()), "teintes")
out.resize((size * 6, size * 6), Image.NEAREST).save(sys.argv[2], optimize=True)
END
}

app home; shot home
tap 170 440; shot reading; stop
app home; tap 736 68; shot control; stop
app home; tap 1110 440; shot settings
tap 400 820; shot apps; stop
app home; ctl press power; sleep 2; shot sleep; stop
kept=$(cat "$WORK/build/data/system/settings.json" 2> /dev/null || echo '{}')
app home; tap 1110 440 600 612 480 716; shot sleep-choice; stop
app home; ctl press power; sleep 2; shot sleep-picture; stop
echo "$kept" > "$WORK/build/data/system/settings.json"

app mangas; shot manga; tap 170 580; sleep 2; shot series; stop
app mangas --continue; shot manga-page; stop

alice="$WORK/build/Books/Alice's Adventures in Wonderland.epub"
app livres; sleep 6; shot books # les couvertures, faites en fond
tap 220 440; dots best; stop
kept=$(cat "$WORK/build/data/system/settings.json" 2> /dev/null || echo '{}')
echo '{ "display": "fast", "colour": "grey" }' > "$WORK/build/data/system/settings.json"
app livres; tap 220 440; dots fast; stop
echo "$kept" > "$WORK/build/data/system/settings.json"
app livres "$alice"
for _ in 1 2 3 4; do ctl press forward; ctl wait 500 8000; done
hold 560 875; shot dictionary; tap 600 1660
ctl press forward; ctl wait 500 8000
ctl pen 100 480 1150 480 500 0.5 0.5 1; ctl wait; shot page # le bas du bouton du stylet : surligner
hold 1200 1660; shot page-menu; stop

app words; shot words; stop
app audiobooks; tap 400 300; ctl headset on; sleep 1; tap 300 575; sleep 5; shot audio; stop
app notes; shot drawing; tap 220 400; shot canvas; stop
app files; shot files; tap 400 430; sleep 1; shot phone; stop
app meteo; shot weather; stop
app calendar; shot calendar; stop
app calendar --day "$(date -d tomorrow +%F)"; tap 600 300; shot event; stop
app games; shot games; tap 300 1550 630 1130
for guess in "156 347 536 727" "156 156 916 1106" "347 156 727 916" "536 1106 156 916"; do
    for x in $guess 920; do
        y=1400
        [ "$x" = 920 ] && y=1560 # Check
        ctl tap "$x" $y; ctl wait 250 5000
    done
done
shot colour-code; stop
app timer; tap 630 1610; shot timer; stop # vers la fin : le temps qui reste se voit ensuite dans la barre d’état
app home; ctl press power; sleep 2; shot sleep-timer; stop
