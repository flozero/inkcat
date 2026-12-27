#!/bin/sh
# Le Bluetooth de la liseuse, par le démon de Kobo (mtkbtd) : il imite l'API D-Bus de BlueZ (org.bluez.*) sous
# le nom com.kobo.mtk.bluedroid. Lancé par lib/bluetooth.c ; copié à côté de start.sh par tools/kobo push.
#
#   bt.sh on                le démon, l'adaptateur allumé, puis les appareils appairés reconnectés
#   bt.sh off               l'adaptateur éteint, le démon arrêté
#   bt.sh state             on ou off
#   bt.sh scan [s]          cherche des appareils pendant s secondes (8 par défaut)
#   bt.sh list              une ligne par appareil : adresse|nom|appairé|connecté|audio (0 ou 1)
#   bt.sh connect ADR       appaire (il le faut « trusted » avant, chez Kobo) et connecte
#   bt.sh disconnect ADR
#   bt.sh forget ADR        oublie l'appairage
#
# Le son : pas par org.bluealsa (Open ne répond jamais chez Kobo) mais par GStreamer, comme Nickel :
# gst-launch-1.0 … ! mtkbtmwrpcaudiosink (apps/audiobooks).

NAME=com.kobo.mtk.bluedroid
ADAPTER=/org/bluez/hci0
B="dbus-send --system --print-reply --reply-timeout=30000 --dest=$NAME"

running() {
    pidof mtkbtd > /dev/null
}

device() { # l'objet D-Bus d'une adresse : /org/bluez/hci0/dev_C8_24_…
    echo "$ADAPTER/dev_$(echo "$1" | tr : _)"
}

powered() {
    running && $B $ADAPTER org.freedesktop.DBus.Properties.Get string:org.bluez.Adapter1 string:Powered 2> /dev/null | grep -q "boolean true"
}

list() {
    running || return 0
    $B / org.freedesktop.DBus.ObjectManager.GetManagedObjects 2> /dev/null | awk '
        function out() { if (dev != "") print addr "|" name "|" paired "|" connected "|" audio }
        /object path "\/org\/bluez\/hci0\/dev_/ && !/variant/ {
            out(); dev = $0; sub(/.*dev_/, "", dev); sub(/".*/, "", dev)
            if (dev ~ /\//) { dev = ""; next } # un sous-objet (le canal son : …/fd0), pas un appareil
            addr = dev; gsub(/_/, ":", addr); name = ""; paired = 0; connected = 0; audio = 0; key = ""; next
        }
        /object path/ && !/variant/ { out(); dev = ""; next }
        dev == "" { next }
        /string "(Name|Paired|Connected)"/ { key = $0; sub(/.*string "/, "", key); sub(/".*/, "", key); next }
        key != "" && /variant/ {
            if (key == "Name") { v = $0; sub(/[^"]*"/, "", v); sub(/"[^"]*$/, "", v); name = v }
            if (key == "Paired") paired = /true/ ? 1 : 0
            if (key == "Connected") connected = /true/ ? 1 : 0
            key = ""; next
        }
        /0000110b-/ { audio = 1 }
        END { out() }'
}

case "$1" in
on)
    if ! running; then
        (cd /tmp && LD_LIBRARY_PATH=/usr/local/Kobo setsid /usr/local/Kobo/mtkbtd -skipFontLoad -platform kobo:noscreen > /tmp/mtkbtd.log 2>&1 &)
        i=0
        until $B / org.freedesktop.DBus.Peer.Ping > /dev/null 2>&1 || [ $i -ge 20 ]; do sleep 1; i=$((i + 1)); done
    fi
    $B / com.kobo.bluetooth.BluedroidManager1.On > /dev/null 2>&1
    sleep 1
    $B $ADAPTER org.freedesktop.DBus.Properties.Set string:org.bluez.Adapter1 string:Powered variant:boolean:true > /dev/null 2>&1
    sleep 2
    # Les appareils audio appairés : reconnectés (le premier qui répond).
    list | while IFS='|' read -r addr name paired connected audio; do
        [ "$paired" = 1 ] && [ "$audio" = 1 ] && [ "$connected" = 0 ] && $B $(device $addr) org.bluez.Device1.Connect > /dev/null 2>&1
    done
    powered && echo on || echo off
    ;;
off)
    running && $B $ADAPTER org.freedesktop.DBus.Properties.Set string:org.bluez.Adapter1 string:Powered variant:boolean:false > /dev/null 2>&1
    killall -q mtkbtd btservice
    echo off
    ;;
state)
    powered && echo on || echo off
    ;;
scan)
    $B $ADAPTER org.bluez.Adapter1.StartDiscovery > /dev/null 2>&1
    sleep "${2:-8}"
    $B $ADAPTER org.bluez.Adapter1.StopDiscovery > /dev/null 2>&1
    ;;
list)
    list
    ;;
connect)
    d=$(device "$2")
    $B $d org.freedesktop.DBus.Properties.Set string:org.bluez.Device1 string:Trusted variant:boolean:true > /dev/null 2>&1
    $B $d org.freedesktop.DBus.Properties.Get string:org.bluez.Device1 string:Paired 2> /dev/null | grep -q true \
        || $B $d org.bluez.Device1.Pair > /dev/null 2>&1
    $B $d org.bluez.Device1.Connect > /dev/null 2>&1
    # La connexion arrive parfois après la réponse : on attend un peu.
    i=0
    until $B $d org.freedesktop.DBus.Properties.Get string:org.bluez.Device1 string:Connected 2> /dev/null | grep -q true || [ $i -ge 10 ]; do
        sleep 1; i=$((i + 1))
        [ $i = 5 ] && $B $d org.bluez.Device1.Connect > /dev/null 2>&1
    done
    [ $i -lt 10 ] && echo connected || { echo failed; exit 1; }
    ;;
disconnect)
    $B $(device "$2") org.bluez.Device1.Disconnect > /dev/null 2>&1
    ;;
forget)
    $B $ADAPTER org.bluez.Adapter1.RemoveDevice objpath:$(device "$2") > /dev/null 2>&1
    ;;
*)
    echo "usage : bt.sh on|off|state|scan [s]|list|connect ADR|disconnect ADR|forget ADR" >&2
    exit 1
    ;;
esac
