#!/bin/sh
# Essaie install.sh et le premier démarrage dans une fausse liseuse, avec le vrai rcS de Kobo, qui n'est pas dans le
# dépôt (/etc/init.d/rcS.orig sur une liseuse où Inkcat est installé). Avec busybox, comme sur la liseuse :
#   docker run --rm --network none -v "$PWD":/inkcat:ro -v /chemin/rcS.orig:/rcS:ro alpine sh /inkcat/installer/reader/test.sh /rcS
RCS=$1
HERE=$(cd "$(dirname "$0")" && pwd)
BOOT=$HERE/../../tools/boot
failed=0

check() { # ce qu'on essaie, puis un test
    what=$1
    shift
    if "$@" > /dev/null 2>&1; then echo "ok     $what"; else echo "RATÉ   $what"; failed=1; fi
}

# Ce que l'app a copié, et ce que rcS a déballé de KoboRoot.tgz.
prepare() {
    rm -rf /reader
    S=/reader K=/reader/mnt/onboard/.adds/kobo-os
    mkdir -p $S/tmp $S/etc/init.d $S/etc/udev/rules.d $S/usr/local/inkcat $K/bin
    cp -p "$RCS" $S/etc/init.d/rcS
    cp "$HERE/99-inkcat.rules" $S/etc/udev/rules.d/
    cp "$HERE/install.sh" "$BOOT/patch-rcs.sh" $S/usr/local/inkcat/
    cp "$BOOT/boot.sh" $K/
    [ -e $S/etc/udev/rules.d/99-inkcat.rules ] && [ -e $K/boot.sh ] || { echo "RATÉ   un fichier manque"; exit 1; }
    echo home > $K/bin/home
    echo 'exit 1' > $K/start.sh
    echo v1 > $K/version
    : > $K/installing
    : > $K/first-boot
}

run() {
    sh $S/usr/local/inkcat/install.sh $S
    sleep 1
}

same() { cmp -s "$RCS" $S/etc/init.d/rcS; }
cleaned() { [ ! -e $S/usr/local/inkcat ] && [ ! -e $S/etc/udev/rules.d/99-inkcat.rules ] && [ ! -e $K/installing ]; }

prepare; run
check "rcS changé" grep -q KOBO_OS_BOOT $S/etc/init.d/rcS
check "rcS valide" sh -n $S/etc/init.d/rcS
check "rcS exécutable" test -x $S/etc/init.d/rcS
check "rcS d'origine gardé" cmp "$RCS" $S/etc/init.d/rcS.orig
check "rien ne reste" cleaned
check "le journal" grep -q "installed: v1" $K/install.log

prepare; sed -i s/hindenburg/autre/ $S/etc/init.d/rcS; cp $S/etc/init.d/rcS /changed; run
check "rcS inconnu : pas touché" cmp /changed $S/etc/init.d/rcS
check "rcS inconnu : rien ne reste" cleaned
check "rcS inconnu : le journal" grep -q "stopped: unknown startup script" $K/install.log

for missing in boot.sh start.sh bin/home; do
    prepare; rm $K/$missing; run
    check "sans $missing : pas touché" same
done

# La liste des fichiers (sums) : une copie coupée ne change rien.
prepare; (cd $K && md5sum version start.sh bin/home > sums); run
check "copie entière : rcS changé" grep -q KOBO_OS_BOOT $S/etc/init.d/rcS
prepare; (cd $K && md5sum version start.sh bin/home > sums); echo coupé > $K/bin/home; run
check "copie coupée : pas touché" same
check "copie coupée : le journal" grep -q "stopped: the copy was cut" $K/install.log

# Ce que choisit le nouveau rcS : Inkcat (1), ou l'interface de Kobo (0) si boot.sh n'est pas entier.
prepare; run
{ echo "KOBO_OS=$K"; sed -n '/^KOBO_OS_BOOT=0$/,/KOBO_OS_BOOT=1$/p' $S/etc/init.d/rcS; echo 'exit $KOBO_OS_BOOT'; } > /choice
starts() { sh /choice; [ $? = "$1" ]; }
check "boot.sh entier : Inkcat" starts 1
touch $K/use-nickel; check "use-nickel : interface de Kobo" starts 0; rm $K/use-nickel
cp $K/boot.sh /whole
: > $K/boot.sh; check "boot.sh vide : interface de Kobo" starts 0
head -c 3000 /whole > $K/boot.sh; check "boot.sh coupé : interface de Kobo" starts 0
head -c 7000 /dev/zero > $K/boot.sh; check "boot.sh plein de zéros : interface de Kobo" starts 0
rm $K/boot.sh; check "sans boot.sh : interface de Kobo" starts 0

prepare; mkdir $S/tmp/inkcat-install; run
check "lancé deux fois : une seule compte" same

prepare; run; cp $S/etc/init.d/rcS /patched; mkdir -p $S/usr/local/inkcat; rm -rf $S/tmp/inkcat-install
cp "$HERE/install.sh" "$BOOT/patch-rcs.sh" $S/usr/local/inkcat/; run
check "déjà installé : rcS pareil" cmp /patched $S/etc/init.d/rcS
check "déjà installé : l'original reste" cmp "$RCS" $S/etc/init.d/rcS.orig

# Le premier démarrage : reboot arrête boot.sh.
boot() {
    KOBO_OS_ROOT=$K sh -c 'reboot() { kill -9 $$; }; sleep() { kill -9 $$; }; . "$0"' $K/boot.sh > /dev/null 2>&1
}
prepare; boot
check "l'accueil plante : interface de Kobo" test -e $K/use-nickel -a ! -e $K/first-boot
prepare; echo 'kill -9 $PPID' > $K/start.sh; boot; 
check "figé une fois : on réessaie" test ! -e $K/use-nickel
boot; boot
check "figé trois fois : interface de Kobo" test -e $K/use-nickel -a ! -e $K/first-boot
prepare; echo 'rm -f first-boot; kill -9 $PPID' > $K/start.sh; boot; boot; boot; boot
check "l'accueil tient : on reste" test ! -e $K/use-nickel

[ $failed = 0 ] && echo "tout va bien"
exit $failed
