#!/usr/bin/env bash
# Compiles the firmware for ESP32-C3 into build/ir_remote (git-ignored).
set -euo pipefail
source "$(dirname "$0")/common.sh"

SECRETS="$SKETCH/secrets.h"
[[ -f "$SECRETS" ]] || die "faltando $SECRETS (rode scripts/setup.sh e edite o arquivo)"
if grep -qE '^[[:space:]]*#define[[:space:]]+[A-Z_]+[[:space:]]+"?CHANGE_ME' "$SECRETS"; then
  die "$SECRETS ainda contém valores CHANGE_ME"
fi
arduino-cli core list | awk '$1=="esp32:esp32"{print $2}' | grep -qx "$ESP32_CORE_VERSION" \
  || die "core esp32@$ESP32_CORE_VERSION ausente (rode scripts/setup.sh)"

mkdir -p "$BUILD_DIR"
arduino-cli compile --fqbn "$FQBN" --build-path "$BUILD_DIR" --warnings default "$SKETCH" \
  2>&1 | tee "$BUILD_DIR/compile.log"

APP_BIN="$BUILD_DIR/ir_remote.ino.bin"
[[ -f "$APP_BIN" ]] || die "binário não gerado"
APP_SIZE=$(stat -c %s "$APP_BIN")
# min_spiffs: app slots are 0x1E0000 bytes.
SLOT=$((0x1E0000))
echo
echo "== Artefatos em $BUILD_DIR"
echo "   OTA (enviar em /ota):        $APP_BIN  ($APP_SIZE bytes, $((APP_SIZE * 100 / SLOT))% do slot OTA de $SLOT)"
echo "   USB completo (merged):       $BUILD_DIR/ir_remote.ino.merged.bin"
echo "   ATENÇÃO: os .bin contêm os segredos de secrets.h — não publique."
