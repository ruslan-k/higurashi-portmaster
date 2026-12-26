#!/bin/bash
# Shared launcher invoked by per-chapter Higurashi *.sh PortMaster scripts
# Usage: launch_chapter.sh <HigurashiEpXX_Data> <epXX>

CHAPTER_DIR="$1"
CHAPTER_EP="$2"

XDG_DATA_HOME=${XDG_DATA_HOME:-$HOME/.local/share}

if [ -d "/opt/system/Tools/PortMaster/" ]; then
  controlfolder="/opt/system/Tools/PortMaster"
elif [ -d "/opt/tools/PortMaster/" ]; then
  controlfolder="/opt/tools/PortMaster"
elif [ -d "$XDG_DATA_HOME/PortMaster/" ]; then
  controlfolder="$XDG_DATA_HOME/PortMaster"
else
  controlfolder="/roms/ports/PortMaster"
fi

[ -f "$controlfolder/control.txt" ] && source "$controlfolder/control.txt"
[ -f "${controlfolder}/mod_${CFW_NAME}.txt" ] && source "${controlfolder}/mod_${CFW_NAME}.txt"
command -v get_controls >/dev/null 2>&1 && get_controls

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
GAMEDIR="$SCRIPT_DIR"
[ -n "$directory" ] && [ -d "/$directory/ports/higurashi" ] && GAMEDIR="/$directory/ports/higurashi"

cd "$GAMEDIR" || exit 1
mkdir -p "$GAMEDIR/logs" "$GAMEDIR/saves"
> "$GAMEDIR/logs/${CHAPTER_EP}.log" && exec > >(tee "$GAMEDIR/logs/${CHAPTER_EP}.log") 2>&1

export SDL_GAMECONTROLLERCONFIG="${sdl_controllerconfig:-$SDL_GAMECONTROLLERCONFIG}"
export HIGU_SAVE_DIR="$GAMEDIR/saves"
export HIGU_META_DIR="$GAMEDIR/chapters"

# Arch-R (Sway Wayland + PipeWire) defaults
if [ -n "$WAYLAND_DISPLAY" ] && [ -z "$SDL_VIDEODRIVER" ]; then
  export SDL_VIDEODRIVER=wayland
fi
if [ -z "$SDL_AUDIODRIVER" ]; then
  export SDL_AUDIODRIVER=pulseaudio
fi

DATA_DIR="$GAMEDIR/gamedata/$CHAPTER_DIR"
if [ ! -d "$DATA_DIR/StreamingAssets/Scripts" ]; then
  # Also allow placing StreamingAssets directly inside gamedata/<epXX>/
  if [ -d "$GAMEDIR/gamedata/$CHAPTER_EP/StreamingAssets/Scripts" ]; then
    DATA_DIR="$GAMEDIR/gamedata/$CHAPTER_EP"
  elif [ -d "$GAMEDIR/gamedata/$CHAPTER_EP/Scripts" ]; then
    DATA_DIR="$GAMEDIR/gamedata/$CHAPTER_EP"
  else
    echo "ERROR: Missing game data for $CHAPTER_DIR ($CHAPTER_EP)"
    echo "Expected: $GAMEDIR/gamedata/$CHAPTER_DIR/StreamingAssets/Scripts"
    sleep 5
    exit 1
  fi
fi

echo "Launching Higurashi ($CHAPTER_EP) from $DATA_DIR"
"$GAMEDIR/bin/higu-native.aarch64" \
  --data "$DATA_DIR" \
  --meta "$GAMEDIR/chapters" \
  --episode "$CHAPTER_EP" \
  --fullscreen

command -v pm_finish >/dev/null 2>&1 && pm_finish
