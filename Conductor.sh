#!/bin/bash
# Conductor - the Brick composes and conducts, the FM-1 (Tonitor) plays
GAMEDIR="$(cd "$(dirname "$0")/conductor" && pwd)"
cd "$GAMEDIR" || exit 1
chmod +x ./conductor
./conductor > "$GAMEDIR/log.txt" 2>&1
