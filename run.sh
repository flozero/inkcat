#!/bin/sh
# Lance une app C dans l'émulateur Kobo. La fenêtre reste ouverte ;
# à chaque sauvegarde dans ce dossier, l'app est recompilée puis relancée.
# Usage : ./run.sh [app] [options de kobo-emu] [-- arguments de l'app]
#         (l'accueil par défaut ; ex. ./run.sh apps/home, ./run.sh apps/mangas)
# Une app de apps/ : toutes les apps sont compilées (make), puis build/bin/<nom> est lancé,
# comme sur la liseuse (l'accueil peut lancer les autres). Un autre fichier : build/app.
# L'émulateur est cherché dans ../kobo-emulator (ou dans $KOBO_EMU).
DIR="$(dirname "$(realpath "$0")")"
EMU="${KOBO_EMU:-$DIR/../kobo-emulator}"
SRC=apps/home
# Le premier argument : un fichier .c, ou le dossier d'une app (ex. apps/mangas).
case "$1" in
    *.c) SRC="$1"; shift ;;
    *) [ -n "$1" ] && [ -d "$DIR/$1" ] && { SRC="$1"; shift; } ;;
esac
# Les options avant "--" vont à l'émulateur, celles après à l'app.
EMU_OPTIONS=""
while [ $# -gt 0 ] && [ "$1" != "--" ]; do EMU_OPTIONS="$EMU_OPTIONS $1"; shift; done
[ "$1" = "--" ] && shift
make -s -C "$EMU" || exit 1
mkdir -p "$DIR/build"
case "$SRC" in
apps/*) NAME=$(basename "${SRC%/}" .c)
        BUILD_AND_RUN='make -s && shift 2 && exec build/bin/"$NAME" "$@"' ;;
*)      BUILD_AND_RUN='make -s APP="$2" && shift 2 && exec build/app "$@"' ;;
esac
exec env NAME="$NAME" "$EMU/kobo-emu" --watch "$DIR" $EMU_OPTIONS -- sh -c "
    cd \"\$1\" && $BUILD_AND_RUN" sh "$DIR" "$SRC" "$@"
