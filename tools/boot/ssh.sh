#!/bin/sh
# Le SSH de Kobo (/etc/init.d/ssh) : ouvert ou fermé, et son mot de passe. Settings → SSH, et start.sh pour celui qui a
# été choisi dans l'installateur.
#
#   ssh.sh on         ouvre, maintenant et à chaque démarrage, avec le mot de passe lu sur l'entrée
#   ssh.sh off        ferme, et coupe ceux qui sont connectés
#   ssh.sh password   change le mot de passe, lu sur l'entrée
#   ssh.sh state      rend 0 : ouvert ; 1 : fermé ; 2 : ouvert sans mot de passe (n'importe qui peut entrer)
KOBO=${KOBO:-/mnt/onboard/.kobo}
CHOSEN=${CHOSEN:-/.login_pass_set} # posé par Kobo quand le mot de passe est choisi ; sans lui, il l'efface et le redemande

password() {
    IFS= read -r secret && [ -n "$secret" ] || return 1
    printf '%s\n%s\n' "$secret" "$secret" | passwd root > /dev/null 2>&1 && touch "$CHOSEN"
}

case "$1" in
on) # le mot de passe d'abord : jamais ouvert sans
    password || exit 1
    touch "$KOBO/ssh-enabled" && rm -f "$KOBO/ssh-disabled"
    pidof sshd > /dev/null || sh /etc/init.d/ssh > /dev/null 2>&1
    sync ;;
off)
    touch "$KOBO/ssh-disabled" && rm -f "$KOBO/ssh-enabled"
    killall sshd 2> /dev/null
    sync ;;
password) password && sync ;;
state)
    [ -e "$KOBO/ssh-enabled" ] || exit 1
    [ -e "$CHOSEN" ] || exit 2 ;;
*) echo "usage : ssh.sh on|off|password|state" >&2; exit 64 ;;
esac
