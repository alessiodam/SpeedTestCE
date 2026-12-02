#!/bin/sh
set -eu
lwip=$(realpath "$1")
clibs=$(realpath "$2")
cd "$(dirname "$0")"
rm -rf ci
mkdir ci
cp "$lwip"/appinst/*.8x* "$lwip"/lwip.8xv "$clibs"/*.8xv ../bin/SPEEDTST.8xp ../bin/SPEEDTST.map ci/
cd ci
printf '%s\n' *.8x* > files.txt
