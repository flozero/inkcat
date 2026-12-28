#!/bin/sh
# Change le rcS d'origine de Kobo (sur l'entrée) en celui de kobo-os (sur la sortie) :
#   - les mises à jour de Kobo (Kobo.tgz, KoboRoot.tgz) ne s'installent plus, sauf avec le drapeau allow-kobo-update ;
#   - l'animation de Kobo (on-animator.sh) et Nickel (hindenburg + nickel) ne sont lancés qu'avec le drapeau
#     use-nickel (ou sans boot.sh, ou s'il n'est pas entier) ; sinon boot.sh démarre kobo-os ;
#   - plus jamais l'écran « remise à zéro » au démarrage (un toucher sur son bouton efface toute la liseuse) : une mémoire abîmée ou une demande de pickel sont notées dans
#     /tmp/kobo-os-reset-reasons et le démarrage continue ; ssh reste joignable pour réparer.
# Tout le reste de rcS est gardé tel quel. Rend 1 (et rien sur la sortie) si une ligne attendue manque :
# un rcS d'un autre firmware, à regarder à la main.
#
#   sh tools/boot/patch-rcs.sh < rcS.orig > rcS   (rcS.orig : /etc/init.d/rcS de la liseuse)
tmp=$(mktemp)
awk '
/^CAN_UPGRADE=\$\?$/ {
    print
    print "# kobo-os : les mises à jour de Kobo seulement avec le drapeau allow-kobo-update ; kobo-os au lieu de Nickel"
    print "# (sauf avec le drapeau use-nickel). Voir le README de kobo-os, « Boot »."
    print "KOBO_OS=/mnt/onboard/.adds/kobo-os"
    print "[ -e $KOBO_OS/boot.sh ] && [ ! -e $KOBO_OS/allow-kobo-update ] && CAN_UPGRADE=0"
    print "KOBO_OS_BOOT=0"
    print "# boot.sh vide ou coupé (débranchée pendant la copie) : Nickel, plutôt qu’un écran blanc."
    print "tail -n 1 $KOBO_OS/boot.sh 2> /dev/null | grep -q \"^# fin de boot.sh\" && sh -n $KOBO_OS/boot.sh && [ ! -e $KOBO_OS/use-nickel ] && KOBO_OS_BOOT=1"
    found["upgrade"]++
    next
}
/^\/usr\/local\/Kobo\/pickel should-factory-reset$/ {
    print
    print "SHOULD_RESET=$?"
    found["pickel"]++
    next
}
/^if \[ \$\? != 0 \] \|\| \[ \$FS_CORRUPT == 1 \] \|\| \[ \$FORCE_FACTORY_RESET == 1 \]; then$/ {
    print "# kobo-os : jamais l’écran de remise à zéro (il efface tout) ; les raisons sont notées pour boot.sh."
    print "[ $SHOULD_RESET != 0 ] && echo \"pickel should-factory-reset: $SHOULD_RESET\" >> /tmp/kobo-os-reset-reasons"
    print "[ $FS_CORRUPT == 1 ] && echo \"dosfsck: la mémoire est abîmée\" >> /tmp/kobo-os-reset-reasons"
    print "[ $FORCE_FACTORY_RESET == 1 ] && echo \"pickel manquant\" >> /tmp/kobo-os-reset-reasons"
    print "if false; then"
    found["reset"]++
    next
}
/^\t\/etc\/init.d\/on-animator.sh$/ {
    print "\t[ $KOBO_OS_BOOT == 1 ] || /etc/init.d/on-animator.sh"
    found["animator"]++
    next
}
/^\/usr\/local\/Kobo\/hindenburg &$/ {
    print "if [ $KOBO_OS_BOOT == 1 ]; then"
    print "\tcp $KOBO_OS/boot.sh /tmp/kobo-os-boot.sh && sh /tmp/kobo-os-boot.sh &"
    print "else"
    print "\t" $0
    found["hindenburg"]++
    next
}
/^LIBC_FATAL_STDERR_=1 \/usr\/local\/Kobo\/nickel -platform kobo -skipFontLoad &$/ {
    print "\t" $0
    print "fi"
    found["nickel"]++
    next
}
{ print }
END {
    if (found["upgrade"] != 1 || found["animator"] != 1 || found["hindenburg"] != 1 || found["nickel"] != 1 ||
        found["pickel"] != 1 || found["reset"] != 1) {
        print "patch-rcs: rcS inattendu" > "/dev/stderr"
        exit 1
    }
}
' > "$tmp" && cat "$tmp"
status=$?
rm -f "$tmp"
exit $status
