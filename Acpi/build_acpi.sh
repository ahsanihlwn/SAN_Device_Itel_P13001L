#!/usr/bin/env bash
# Compile all 17 verified ASL tables in SAN_Device_Itel_P13001L/Acpi into build_aml/*.aml
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT_DIR="${1:-/tmp/san_p13001l_aml}"
TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT

mkdir -p "$OUT_DIR"

compile_plain() {
  local src="$1"
  local base="$(basename "$src" .asl)"
  cp "$src" "$TMP_DIR/${base}.asl"
  iasl -p "$OUT_DIR/${base}" "$TMP_DIR/${base}.asl" >/dev/null
  echo "[OK] ${base}.aml"
}

compile_cpp() {
  local src="$1"
  shift
  local base="$(basename "$src" .asl)"
  cpp -P "$@" "$src" > "$TMP_DIR/${base}.asl"
  iasl -p "$OUT_DIR/${base}" "$TMP_DIR/${base}.asl" >/dev/null
  echo "[OK] ${base}.aml (cpp preprocessed)"
}

for f in "$SCRIPT_DIR"/*.asl; do
  name="$(basename "$f")"
  case "$name" in
    Audio.asl)
      compile_cpp "$f" -DMT6789_AUDIO_APLL_WINDOWS
      ;;
    MaliGpuDisplay.asl)
      compile_cpp "$f" -DMT6789_MALI_REQUESTERS -DMT6789_MALI_COLD_TRIAL -DMT6789_MALI_FHCTL_PROBE -DMT6789_MALI_FHCTL_POSTDIV
      ;;
    *)
      compile_plain "$f"
      ;;
  esac
done

echo "All 17 ACPI tables compiled cleanly into: $OUT_DIR"
