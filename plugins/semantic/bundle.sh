#!/bin/bash
set -euo pipefail

if [[ $# -ne 2 || "$1" != /* || ! -f "$1" || ! -f "$2/model.gguf" ]]; then
  echo "Usage: $0 /path/to/plugin /path/to/Contents/Resources/semantic" >&2
  exit 1
fi

plugin=$1
destination=$(cd "$2" && pwd)
llama=/opt/homebrew/opt/llama.cpp
ggml=/opt/homebrew/opt/ggml
omp=/opt/homebrew/opt/libomp

# Homebrew разделяет ggml и динамически загружаемые CPU-бэкенды.
sources=(
  "$plugin"
  "$llama/lib/libllama.dylib"
  "$ggml/lib/libggml.dylib"
  "$ggml/lib/libggml-base.dylib"
  "$omp/lib/libomp.dylib"
  "$ggml"/libexec/libggml-cpu-apple_*.so
)
binaries=()
for source in "${sources[@]}"; do
  if [[ ! -f "$source" ]]; then
    echo "Missing binary: $source" >&2
    exit 1
  fi
  name=${source##*/}
  if [[ "$source" == *.dylib && "$source" != "$plugin" ]]; then
    id=$(otool -D "$source" | sed -n '2p')
    name=${id##*/}
  fi
  binary="$destination/$name"
  install -m 755 "$source" "$binary"
  binaries+=("$binary")
done

install -m 644 "$llama/LICENSE" "$destination/LICENSE.llama.cpp"
install -m 644 "$ggml/LICENSE" "$destination/LICENSE.ggml"
install -m 644 "$omp/LICENSE.TXT" "$destination/LICENSE.libomp"

dependencies() {
  otool -L "$1" | sed -n 's/^[[:space:]]*\(.*\) (compatibility version .*/\1/p'
}

is_qt_core() {
  [[ "$binary" == "${binaries[0]}" ]] || return 1
  case "$1" in
    /opt/homebrew/opt/qt*/lib/QtCore.framework/Versions/*/QtCore) return 0 ;;
    @rpath/QtCore.framework/Versions/*/QtCore) return 0 ;;
  esac
  return 1
}

for binary in "${binaries[@]}"; do
  if codesign -d "$binary" >/dev/null 2>&1; then
    codesign --remove-signature "$binary"
  fi
  id=$(otool -D "$binary" | sed -n '2p')
  if [[ -n "$id" ]]; then
    install_name_tool -id "@loader_path/${binary##*/}" "$binary"
  fi
  links=$(dependencies "$binary")
  while IFS= read -r link; do
    if is_qt_core "$link"; then
      continue
    fi
    case "$link" in
      "" | "/usr/lib/"* | "/System/Library/"* | "@loader_path/${binary##*/}")
        continue ;;
    esac
    case "${link##*/}" in
      libllama.*.dylib | libggml.*.dylib | libggml-base.*.dylib | libomp.dylib)
        install_name_tool -change "$link" "@loader_path/${link##*/}" "$binary" ;;
      *)
        echo "Unexpected dependency in $binary: $link" >&2
        exit 1 ;;
    esac
  done <<< "$links"

  # Пути модуля могут использоваться Qt. Библиотеки ggml используют @loader_path.
  if [[ "$binary" != "${binaries[0]}" ]]; then
    rpaths=$(otool -l "$binary" | sed -n '/cmd LC_RPATH/{n;n;s/^[[:space:]]*path \(.*\) (offset .*/\1/p;}')
    while IFS= read -r rpath; do
      if [[ -n "$rpath" ]]; then
        install_name_tool -delete_rpath "$rpath" "$binary"
      fi
    done <<< "$rpaths"
  fi

  codesign --force --sign - "$binary"
  codesign --verify "$binary"
  links=$(dependencies "$binary")
  while IFS= read -r link; do
    if is_qt_core "$link"; then
      continue
    fi
    case "$link" in
      "" | "/usr/lib/"* | "/System/Library/"*) continue ;;
      "@loader_path/"*)
        if [[ -f "$destination/${link#@loader_path/}" ]]; then
          continue
        fi ;;
    esac
    echo "Unresolved dependency in $binary: $link" >&2
    exit 1
  done <<< "$links"
done
