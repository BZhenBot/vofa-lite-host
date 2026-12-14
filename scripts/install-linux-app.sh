#!/usr/bin/env bash
set -euo pipefail

usage() {
  echo "Usage: $0 [--prebuilt FILE] [--prefix DIR] [--desktop-dir DIR | --no-desktop]"
  echo "          [--seed-config FILE] [--uninstall]"
}

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
prefix="$HOME/.local"
desktop_dir=
desktop=true
uninstall=false
prebuilt=
seed=

while (($#)); do
  case "$1" in
    --prebuilt|--prefix|--desktop-dir|--seed-config)
      if [[ -z ${2:-} ]]; then
        usage >&2
        exit 2
      fi
      case "$1" in
        --prebuilt) prebuilt=$2 ;;
        --prefix) prefix=$2 ;;
        --desktop-dir) desktop_dir=$2 ;;
        --seed-config) seed=$2 ;;
      esac
      shift 2 ;;
    --no-desktop) desktop=false; shift ;;
    --uninstall) uninstall=true; shift ;;
    -h|--help) usage; exit 0 ;;
    *) usage >&2; exit 2 ;;
  esac
done

prefix=$(realpath -m -- "$prefix")
lib="$prefix/lib/lite-data-scan"
launcher="$prefix/bin/lite-data-scan"
icons="$prefix/share/icons/hicolor"
icon="$icons/scalable/apps/lite-data-scan.svg"
applications="$prefix/share/applications"
entry="$applications/lite-data-scan.desktop"
config="${XDG_CONFIG_HOME:-$HOME/.config}/lite-data-scan/config.json"
if $desktop; then
  if [[ -z $desktop_dir ]]; then
    desktop_dir=$(xdg-user-dir DESKTOP 2>/dev/null || echo "$HOME/桌面")
  fi
  shortcut="${desktop_dir:-$HOME/桌面}/Lite Data Scan.desktop"
fi

update_caches() {
  if [[ -d $applications ]] && command -v update-desktop-database >/dev/null; then
    update-desktop-database -q "$applications" || true
  fi
  if [[ -d $icons ]] && command -v gtk-update-icon-cache >/dev/null; then
    gtk-update-icon-cache -q -f -t "$icons" || true
  fi
}

if $uninstall; then
  rm -f -- "$lib/vofa_lite_host" "$lib/lite-data-scan-app.py" "$lib/lite-data-scan.svg" \
    "$launcher" "$icon" "$entry"
  if $desktop; then
    rm -f -- "$shortcut"
  fi
  if [[ -d $lib ]]; then
    rmdir --ignore-fail-on-non-empty -- "$lib"
  fi
  update_caches
  exit 0
fi

if [[ -z $prebuilt ]]; then
  if [[ -f $root/CMakeLists.txt ]]; then
    cmake -S "$root" -B "$root/build" -DCMAKE_BUILD_TYPE=Release
    cmake --build "$root/build" --target vofa_lite_host --parallel
    prebuilt="$root/build/vofa_lite_host"
  else
    prebuilt="$root/vofa_lite_host"
  fi
fi

install -Dm755 -- "$prebuilt" "$lib/vofa_lite_host"
install -m755 -- "$root/desktop/lite-data-scan-app.py" "$lib/lite-data-scan-app.py"
install -m644 -- "$root/desktop/lite-data-scan.svg" "$lib/lite-data-scan.svg"
install -Dm644 -- "$lib/lite-data-scan.svg" "$icon"
if [[ -n $seed && ! -e $config && ! -L $config ]]; then
  mkdir -p -- "$(dirname "$config")"
  cp -nT -- "$seed" "$config"
fi

{
  echo '#!/usr/bin/env bash'
  printf 'exec /usr/bin/python3 %q "$@"\n' "$lib/lite-data-scan-app.py"
} | install -Dm755 /dev/stdin "$launcher"

# Desktop entries unescape string values before parsing the quoted Exec argument.
exec_path=${launcher//\\/\\\\}
exec_path=${exec_path//\"/\\\"}
exec_path=${exec_path//\$/\\\$}
exec_path=${exec_path//\`/\\\`}
exec_path=${exec_path//%/%%}
install -Dm644 /dev/stdin "$entry" <<EOF
[Desktop Entry]
Type=Application
Name=Lite Data Scan
StartupWMClass=org.litedatascan.app
Exec="${exec_path//\\/\\\\}"
Icon=${icon//\\/\\\\}
Terminal=false
Categories=Utility;Development;Electronics;
StartupNotify=true
EOF
if command -v desktop-file-validate >/dev/null; then
  desktop-file-validate "$entry"
fi
update_caches
if $desktop; then
  install -Dm755 -- "$entry" "$shortcut"
  if command -v gio >/dev/null; then
    gio set "$shortcut" metadata::trusted true 2>/dev/null || true
  fi
fi
