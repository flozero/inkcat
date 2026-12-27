#!/bin/sh
# run-learn.sh journal table repos fois [trames] : plusieurs apprentissages à la suite.
for i in $(seq $4); do KEEP=1 "$PYTHON" learn.py 7 $2 $3 $5 2>&1 | grep --line-buffered -v "muxer\|rawvideo\|repeated\|mjpeg" >> $1; sleep 3; done; echo done >> $1
