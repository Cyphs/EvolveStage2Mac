#!/bin/sh
# Sets up Modded Evolve on this Mac, or updates these files later. It looks for what you have, asks, and does the rest.
#   ./install.sh
# The work is done by the scripts in install/, which can also be used on their own.
# CROSSOVER_APP, CX_BOTTLE_PATH, METALSHARP_APP and EVOLVE_PREFIX work here too, for apps and folders in unusual places.
HERE="$(cd "$(dirname "$0")" && pwd)"
BOTTLES="${CX_BOTTLE_PATH:-$HOME/Library/Application Support/CrossOver/Bottles}"
PREFIX="${EVOLVE_PREFIX:-$HOME/Games/modded-evolve}"
LIST="$(mktemp -t evolve)" || exit 1
trap 'rm -f "$LIST"' EXIT
TAB="$(printf '\t')"

client_in() { [ -n "$(find "$1/users/" -maxdepth 6 -name ModdedEvolveLauncher.exe -path '*/Programs/*' 2>/dev/null | head -1)" ]; }
version_in() { LC_ALL=C grep -ao 'drshim v[0-9][0-9]*' "$1/drshim/drshim.dll" 2>/dev/null | head -1 | sed 's/drshim //'; }
add() { V="$(version_in "$4")"; printf '%s\t%s\t%s%s\n' "$1" "$2" "$3" "${V:+ (has $V)}" >> "$LIST"; }   # kind, path or name, text, its C: drive
ask() { printf '%s ' "$1"; read -r ANSWER || ANSWER=""; }

CX="${CROSSOVER_APP:-}"
[ -n "$CX" ] || for a in /Applications "$HOME/Applications"; do [ -d "$a/CrossOver.app" ] && { CX="$a/CrossOver.app"; break; }; done
[ -z "$CX" ] || for b in "$BOTTLES"/*/; do
  b="${b%/}"; if client_in "$b/drive_c"; then add crossover "$(basename "$b")" "CrossOver, bottle \"$(basename "$b")\"" "$b/drive_c"; fi
done
for a in /Applications/*.app /Applications/*/*.app "$HOME/Applications"/*.app "$HOME/Applications"/*/*.app; do
  [ -x "$a/Contents/MacOS/wineskinlauncher" ] || continue
  c="$a/Contents/SharedSupport/prefix/drive_c"; if client_in "$c"; then add sikarugir "$a" "Sikarugir, $(basename "$a" .app)" "$c"; fi
done
MS="${METALSHARP_APP:-}"
[ -n "$MS" ] || for a in /Applications "$HOME/Applications"; do [ -d "$a/MetalSharp-Wine-x86_64.app" ] && { MS="$a/MetalSharp-Wine-x86_64.app"; break; }; done
if [ -n "$MS" ]; then
  if client_in "$PREFIX/drive_c"; then add metalsharp again "MetalSharp Wine" "$PREFIX/drive_c"; else add metalsharp new "MetalSharp Wine (new install)" "$PREFIX/drive_c"; fi
fi
for p in "$HOME/Games/Heroic/Prefixes"/*/; do
  p="${p%/}"; if client_in "$p/drive_c"; then add heroic "$p" "Heroic, $(basename "$p")" "$p/drive_c"; fi
done

N="$(grep -c . "$LIST")"
if [ "$N" = 0 ]; then
  echo "No Modded Evolve setup was found on this Mac."
  echo
  echo "Pick one of these first, then run this again:"
  echo "  - CrossOver 26.3: install Modded Evolve in a bottle"
  echo "  - Sikarugir: install Modded Evolve in a wrapper app"
  echo "  - MetalSharp Wine: put MetalSharp-Wine-x86_64.app in Applications; this script does the rest"
  echo "Step by step: https://github.com/Cyphs/EvolveStage2Mac#install"
  exit 1
fi
if [ "$N" = 1 ]; then
  echo "Found: $(cut -f3 "$LIST")"; ask "Set this one up? [Y/n]"
  case "$ANSWER" in ""|y|Y|yes|Yes) CHOICE=1 ;; *) echo "Nothing was changed."; exit 0 ;; esac
else
  echo "Found these:"; awk -F '\t' '{ printf "  %d) %s\n", NR, $3 }' "$LIST"
  ask "Which one? [1-$N]"; CHOICE="$ANSWER"
  case "$CHOICE" in ""|*[!0-9]*) CHOICE=0 ;; esac
  if [ "$CHOICE" -lt 1 ] || [ "$CHOICE" -gt "$N" ]; then echo "Nothing was changed."; exit 1; fi
fi
IFS="$TAB" read -r KIND WHAT TEXT <<END
$(sed -n "${CHOICE}p" "$LIST")
END
echo

case "$KIND" in
  crossover)
    export CROSSOVER_APP="$CX" CX_BOTTLE_PATH="$BOTTLES"
    "$HERE/install/install-crossover.sh" "$WHAT" || exit 1
    COPY="$(dirname "$CX")/CrossOver-Evolve.app"
    if [ "$(defaults read "$CX/Contents/Info.plist" CFBundleVersion 2>/dev/null)" = 26.3.0.39832 ] &&
       ! cmp -s "$COPY/Contents/SharedSupport/CrossOver/lib/wine/x86_64-unix/ntdll.so" "$HERE/wine/26.3.0.39832/ntdll.so"; then
      echo
      if [ -d "$COPY" ]; then
        echo "Your CrossOver-Evolve has an older freeze fix."
        ask "Make it again with the current one? [y/N]"
      else
        echo "The game can still freeze in CrossOver (the picture stops, the music keeps playing)."
        echo "The freeze fix makes a second CrossOver, CrossOver-Evolve, to play Evolve with. Yours isn't changed."
        ask "Make it now? [y/N]"
      fi
      case "$ANSWER" in y|Y|yes|Yes) "$HERE/install/install-crossover-fix.sh" || exit 1 ;; *) echo "You can run this again any time to add it." ;; esac
    fi ;;
  sikarugir) "$HERE/install/install-sikarugir.sh" "$WHAT" || exit 1 ;;
  heroic) "$HERE/install/install-prefix.sh" "$WHAT" || exit 1 ;;
  metalsharp)
    export METALSHARP_APP="$MS" EVOLVE_PREFIX="$PREFIX"
    if [ "$WHAT" = again ]; then "$HERE/install/install-metalsharp.sh" || exit 1
    else
      SETUP="$(ls -t "$HOME/Downloads"/*[Ee]volve*[Ss]etup*.exe 2>/dev/null | head -1)"
      if [ -n "$SETUP" ]; then ask "Use the setup file $(basename "$SETUP") from Downloads? [Y/n]"; case "$ANSWER" in ""|y|Y|yes|Yes) ;; *) SETUP="" ;; esac; fi
      if [ -z "$SETUP" ]; then
        printf 'Drag the Modded Evolve setup file into this window and press Return: '
        read SETUP || SETUP=""     # without -r: dragging a file in puts a \ before each space
        SETUP="$(printf '%s' "$SETUP" | sed -e "s/^'\(.*\)'\$/\1/" -e 's/[[:space:]]*$//')"
      fi
      [ -f "$SETUP" ] || { echo "That file wasn't found. Nothing was changed."; exit 1; }
      "$HERE/install/install-metalsharp.sh" "$SETUP" || exit 1
    fi ;;
esac
