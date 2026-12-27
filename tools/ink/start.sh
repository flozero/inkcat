#!/bin/sh
# Compile le banc d'essai, le copie sur la liseuse (/tmp) et le lance à la place de l'accueil, entrée et sortie par
# ssh (KEEP=1 : le binaire déjà compilé). À sa fin, la boucle de start.sh ramène l'accueil.
cd "$(dirname "$0")/../.." || exit 1
mkdir -p build/kobo
[ -n "$KEEP" ] && [ -x build/kobo/ink ] || zig cc -target arm-linux-musleabihf -mcpu=cortex_a53 -O2 -Wall -Wextra -iquote lib -o build/kobo/ink \
    tools/ink/ink.c lib/screen.c >&2 || exit 1
ssh kobo 'cat > /tmp/ink.new && chmod +x /tmp/ink.new && mv /tmp/ink.new /tmp/ink' < build/kobo/ink || exit 1
exec ssh kobo 'cd /mnt/onboard/.adds/kobo-os && touch /tmp/kobo-os-manual
    old=$(cat app.pid 2>/dev/null); echo $$ > app.pid
    [ -n "$old" ] && kill -- -$old 2>/dev/null; sleep 1.5; exec /tmp/ink'
