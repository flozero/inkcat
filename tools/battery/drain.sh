#!/bin/sh
# Ce que consomme chaque chose, éveillée : attend que la liseuse soit débranchée, puis 40 s par cas (10 pour se
# poser, 30 de mesure). Environ 4 min ; ne pas la toucher pendant. Tout est remis à la fin.
#   ssh kobo 'cat > /tmp/drain.sh; setsid sh /tmp/drain.sh > /tmp/drain.txt 2>&1 < /dev/null &' < tools/battery/drain.sh
ROOT=/mnt/onboard/.adds/kobo-os
BAT=/sys/class/power_supply/bd71827_bat
LIGHT=/sys/class/backlight/lm3630a_led
OFF=/tmp/kobo-os-wifi-off
cd $ROOT || exit 1
old=$(cat $LIGHT/brightness)
was_off=0; [ -e $OFF ] && was_off=1
restore() {
    echo "$old" > $LIGHT/brightness
    [ $was_off = 1 ] || { rm -f $OFF; sh wifi.sh up; }
}
trap 'restore; echo arrêté; exit 1' TERM INT HUP

i=0
while [ "$(cat $BAT/status)" != Discharging ]; do
    sleep 2; i=$((i + 1))
    [ $i -gt 5400 ] && { echo "jamais débranchée"; exit 1; }
done
echo "débranchée, $(cat $BAT/capacity) %, lumière $old"
measure() {
    sleep 10
    sum=0; n=0
    while [ $n -lt 30 ]; do
        now=$(cat $BAT/current_now); sum=$((sum - now)); n=$((n + 1))
        [ -e /tmp/kobo-os-asleep ] && { echo "endormie pendant la mesure"; restore; exit 1; }
        [ "$(cat $BAT/status)" = Discharging ] || { echo "rebranchée"; restore; exit 1; }
        sleep 1
    done
    echo "$1 : $((sum / n / 1000)) mA"
}
measure "lumière $old, wifi"
echo 40 > $LIGHT/brightness; measure "lumière 40, wifi"
echo 0 > $LIGHT/brightness; measure "sans lumière, wifi"
iwconfig wlan0 power on 2>&1; measure "sans lumière, wifi économe"
iwconfig wlan0 power off 2>/dev/null
touch $OFF; sh wifi.sh down; measure "sans lumière, sans wifi"
echo "$old" > $LIGHT/brightness; measure "lumière $old, sans wifi"
restore
echo fini
