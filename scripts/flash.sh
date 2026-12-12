#!/usr/bin/env bash
# Flashes via USB: ./scripts/flash.sh /dev/ttyACM0
set -euo pipefail
source "$(dirname "$0")/common.sh"

PORT="${1:-}"
[[ -n "$PORT" ]] || die "uso: $0 /dev/ttyACM0"
[[ -e "$PORT" ]] || die "porta $PORT não existe (conectado? veja: arduino-cli board list)"
[[ -r "$PORT" && -w "$PORT" ]] || die "sem permissão em $PORT (grupo dialout?)"

APP_BIN="$BUILD_DIR/ir_remote.ino.bin"
if [[ ! -f "$APP_BIN" || -n "$(find "$SKETCH" -newer "$APP_BIN" -type f -print -quit)" ]]; then
  echo "== build ausente ou desatualizada; compilando"
  "$ROOT/scripts/build.sh"
fi

arduino-cli upload --fqbn "$FQBN" --port "$PORT" --input-dir "$BUILD_DIR" "$SKETCH"
echo "== gravado. Monitor serial: arduino-cli monitor -p $PORT -c baudrate=115200"
