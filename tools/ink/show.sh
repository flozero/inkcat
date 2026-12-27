#!/bin/sh
# Comme start.sh, pour show.c (lib/display) ; son journal va dans /tmp/show.log, sur la liseuse. À lancer après « make kobo ».
cd "$(dirname "$0")/../.." || exit 1
B=${BUILD:-build/kobo} # BUILD : une autre version, pour comparer
zig cc -target arm-linux-musleabihf -mcpu=cortex_a53 -O2 -Wall -Wextra -iquote lib -iquote third_party/cjson \
    -o $B/show tools/ink/show.c $B/libkobo.a $B/libmbedtls.a -lm -lpthread >&2 || exit 1
ssh kobo 'cat > /tmp/show.new && chmod +x /tmp/show.new && mv /tmp/show.new /tmp/show' < $B/show || exit 1
exec ssh kobo 'cd /mnt/onboard/.adds/kobo-os && touch /tmp/kobo-os-manual
    old=$(cat app.pid 2>/dev/null); echo $$ > app.pid
    [ -n "$old" ] && kill -- -$old 2>/dev/null; sleep 1.5; exec /tmp/show 2> /tmp/show.log'
