#!/usr/bin/env bash
# =================================================================================================
# =================================================================================================
VER="{VERSION}"
if [ ! -f "$SRC/mods/Kerosene.asi" ] || [ ! -f "$SRC/mods/ViceHook.dll" ] || [ ! -d "$SRC/mods/Kerosene" ]; then
  say " Extract the whole zip first, then run install.sh from the extracted folder:"
STAMP="$(date +%Y-%m-%d_%H%M%S)"
