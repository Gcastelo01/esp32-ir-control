#!/usr/bin/env bash
# Installs the pinned ESP32 core and libraries. Idempotent, no sudo.
set -euo pipefail
source "$(dirname "$0")/common.sh"

echo "== arduino-cli $(arduino-cli version | awk '{print $3}')"
arduino-cli core update-index
arduino-cli lib update-index

if arduino-cli core list | awk '$1=="esp32:esp32"{print $2}' | grep -qx "$ESP32_CORE_VERSION"; then
  echo "== core esp32:esp32@$ESP32_CORE_VERSION já instalado"
else
  arduino-cli core install "esp32:esp32@$ESP32_CORE_VERSION"
fi

arduino-cli lib install "IRremote@$IRREMOTE_VERSION" "NimBLE-Arduino@$NIMBLE_VERSION"

if [[ -f "$SKETCH/secrets.h" ]]; then
  echo "== secrets.h já existe (não alterado)"
else
  cp "$SKETCH/secrets.example.h" "$SKETCH/secrets.h"
  chmod 600 "$SKETCH/secrets.h"
  echo "== criado $SKETCH/secrets.h — EDITE-O antes de compilar"
fi

if ! groups | grep -qwE 'dialout|uucp'; then
  echo "AVISO: usuário fora do grupo dialout/uucp; para gravar via USB rode: sudo usermod -aG dialout \$USER (e refaça login)"
fi
echo "== setup concluído"
