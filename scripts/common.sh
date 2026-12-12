# Sourced by setup.sh / build.sh / flash.sh. Pinned versions live here.
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SKETCH="$ROOT/firmware/ir_remote"
BUILD_DIR="$ROOT/build/ir_remote"

ESP32_CORE_VERSION="3.3.12"
IRREMOTE_VERSION="4.7.1"
NIMBLE_VERSION="2.6.0"
ESP32_INDEX_URL="https://espressif.github.io/arduino-esp32/package_esp32_index.json"

# Board options: native USB serial on, 4 MB flash, OTA-capable partitions (2 x 1.9 MB app).
FQBN="esp32:esp32:esp32c3:CDCOnBoot=cdc,FlashSize=4M,PartitionScheme=min_spiffs"

# Libraries go to a repo-local, git-ignored folder so they never clash with ~/Arduino.
export ARDUINO_DIRECTORIES_USER="$ROOT/.arduino"
export ARDUINO_BOARD_MANAGER_ADDITIONAL_URLS="$ESP32_INDEX_URL"

die() { echo "ERRO: $*" >&2; exit 1; }
command -v arduino-cli >/dev/null 2>&1 || die "arduino-cli não encontrado. Instale: https://arduino.github.io/arduino-cli/latest/installation/"
