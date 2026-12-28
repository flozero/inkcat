#!/bin/sh
# Le wifi de la liseuse : allumé (up) ou coupé (down). Lu par start.sh (. ./wifi.sh) ; lancé par la veille
# (lib/power.c) : « sh wifi.sh down » avant de dormir, « sh wifi.sh up » au réveil.
# Copié sur la liseuse à côté de start.sh par tools/kobo push.

INTERFACE=${INTERFACE:-wlan0}
WIFI_MODULE=${WIFI_MODULE:-wlan_drv_gen4m}
PLATFORM=${PLATFORM:-mt8113t-ntx}
command -v log > /dev/null 2>&1 || log() { echo "$(date '+%F %T') wifi: $*"; }

# Le wifi, comme Nickel le fait sur cette puce MediaTek (vu dans dmesg, et le enable-wifi.sh de KOReader) :
# les modules, le chargeur du firmware (wmt_loader, wmt_launcher), la mise sous tension par /dev/wmtWifi,
# puis wpa_supplicant (le réseau de /etc/wpa_supplicant/wpa_supplicant.conf) et dhcpcd. Chaque étape
# est sautée si elle est déjà faite : on peut rappeler wifi_up sans risque.
wifi_up() {
    for module in wmt_drv wmt_chrdev_wifi wmt_cdev_bt $WIFI_MODULE; do
        if ! grep -q "^$module " /proc/modules; then
            insmod /drivers/$PLATFORM/mt66xx/$module.ko || log "insmod $module: erreur"
            usleep 250000
        fi
    done
    if ! pidof wmt_launcher > /dev/null; then
        /usr/bin/wmt_loader > /dev/null 2>&1
        (cd / && exec /usr/bin/wmt_launcher -p /lib/firmware) > /dev/null 2>&1 &
        sleep 1
    fi
    # Allumer la puce, comme Nickel et le enable-wifi.sh de KOReader : le test LPBK coupé (« 7 9 0 »), 1 s,
    # remis (« 7 9 1 », bloque ~1 s), puis 1 dans /dev/wmtWifi. Sans le « 7 9 0 », après une vraie veille
    # la puce s'allume mais ne se connecte plus (vu le 20 décembre : pas d'IP en 25 s ; avec : 2 s).
    if ! ip link show $INTERFACE 2>/dev/null | grep -q UP; then
        i=0
        while [ $i -lt 5 ]; do
            echo 0xDB9DB9 > /proc/driver/wmt_dbg
            echo "7 9 0" > /proc/driver/wmt_dbg
            sleep 1
            echo 0xDB9DB9 > /proc/driver/wmt_dbg
            echo "7 9 1" > /proc/driver/wmt_dbg
            echo 1 > /dev/wmtWifi && break
            i=$((i + 1))
            log "wifi: la puce ne s'allume pas (essai $i)"
            sleep 2
        done
        sleep 1
        ifconfig $INTERFACE up || log "ifconfig $INTERFACE up: erreur"
    fi
    pidof wpa_supplicant > /dev/null ||
        wpa_supplicant -D nl80211 -s -i $INTERFACE -c /etc/wpa_supplicant/wpa_supplicant.conf \
            -C /var/run/wpa_supplicant -B || log "wpa_supplicant: erreur"
    pidof dhcpcd > /dev/null || dhcpcd -d -z $INTERFACE > /dev/null 2>&1 &
}

# Couper le wifi, comme disable-wifi.sh de KOReader sur cette puce MediaTek : dhcpcd et wpa_supplicant
# arrêtés, l'interface baissée, la puce éteinte par /dev/wmtWifi. Les modules restent chargés (KOReader
# ne les retire pas sur MediaTek), wmt_launcher aussi : wifi_up rallume la puce et relance les démons.
wifi_down() {
    pidof dhcpcd > /dev/null && { timeout 5 dhcpcd -k $INTERFACE > /dev/null 2>&1; killall -q dhcpcd; }
    pidof wpa_supplicant > /dev/null && { timeout 5 wpa_cli -i $INTERFACE terminate > /dev/null 2>&1; usleep 200000; killall -q wpa_supplicant; }
    ifconfig $INTERFACE down 2>/dev/null
    echo 0 > /dev/wmtWifi 2>/dev/null || log "wifi down: /dev/wmtWifi"
}

if [ "${0##*/}" = wifi.sh ]; then
    case "$1" in
    up) wifi_up ;;
    down) wifi_down ;;
    *) echo "usage : wifi.sh up|down" >&2; exit 1 ;;
    esac
fi
