#!/bin/sh
# Prepares sysmodule/data/ (embedded with bin2o). Run before `make`: the Makefile lists data/ files
# when it starts, so they must already exist.
#   botw.json  live-mode flags (BotW definition)
#   icon.jpg   fallback popup icon
#   games.bin  every romfs/games definition, for the scan on close: "<file name>\n<JSON>\0" per file
#   universal.json  achievements of every game (play time, launches...), for the live play-log popups
#   lang.json  the popup texts of every romfs/lang language (pack_lang.py)
set -e
cd "$(dirname "$0")"
mkdir -p data
cp ../romfs/games/01007EF00011E000.json data/botw.json
cp ../icon.jpg data/icon.jpg
cp ../romfs/universal.json data/universal.json
python3 pack_games.py ../romfs/games data/games.bin
python3 pack_lang.py ../romfs/lang data/lang.json
