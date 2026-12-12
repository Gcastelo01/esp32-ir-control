#!/usr/bin/env bash
# Over-the-air update through the device's HTTP /update route (V1 web OTA or V2 maintenance mode).
#   ./scripts/ota.sh esp32-ir.local     (or an IP)
# Credentials: MAINT_USER/MAINT_PASS from secrets.h; override with OTA_USER/OTA_PASS env vars.
set -euo pipefail
source "$(dirname "$0")/common.sh"

HOST="${1:-}"
[[ -n "$HOST" ]] || die "uso: $0 <ip-ou-host>  (V2: ative a manutenção pela PWA ou 'maint on' no USB)"
command -v curl >/dev/null || die "curl não encontrado"

SECRETS="$SKETCH/secrets.h"
define() { sed -nE "s/^[[:space:]]*#define[[:space:]]+$1[[:space:]]+\"(.*)\".*/\1/p" "$SECRETS"; }
USER_="${OTA_USER:-$(define MAINT_USER)}"
PASS_="${OTA_PASS:-$(define MAINT_PASS)}"
[[ -n "$USER_" && -n "$PASS_" ]] || die "credenciais ausentes (secrets.h ou OTA_USER/OTA_PASS)"

APP_BIN="$BUILD_DIR/ir_remote.ino.bin"
if [[ ! -f "$APP_BIN" || -n "$(find "$SKETCH" -newer "$APP_BIN" -type f -print -quit)" ]]; then
  "$ROOT/scripts/build.sh"
fi
SIZE=$(stat -c %s "$APP_BIN")
# Devices still on the V1 partition table (default) only have 0x140000-byte app slots.
if (( SIZE > 0x140000 )); then
  echo "AVISO: $SIZE bytes > 1310720; só cabe em dispositivo já gravado via USB com min_spiffs" >&2
fi

# Credentials go through a private curl config file, never on the command line.
CFG="$(mktemp)"; trap 'rm -f "$CFG"' EXIT
chmod 600 "$CFG"
printf 'user = "%s:%s"\n' "$USER_" "$PASS_" > "$CFG"

echo "== enviando $APP_BIN ($SIZE bytes) para http://$HOST/update"
RESP="$(curl -sS -K "$CFG" --max-time 180 -w '\n%{http_code}' -F "firmware=@$APP_BIN;type=application/octet-stream" "http://$HOST/update")" \
  || die "falha de rede durante o upload"
CODE="${RESP##*$'\n'}"; BODY="${RESP%$'\n'*}"
echo "$BODY"
[[ "$CODE" == 200 ]] || die "HTTP $CODE"
echo "== OTA aceito; o dispositivo está reiniciando"
