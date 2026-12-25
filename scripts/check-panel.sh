#!/usr/bin/env bash
# Compile-only JC4880P443 profile. Never use device credentials or deploy an image from CI.
set -euo pipefail
repo=$(cd "$(dirname "$0")/.." && pwd)
core=$(cd "${1:?Pass the Tessera checkout directory}" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir "$work/checkout"
ln -s "$core/components" "$work/components"
ln -s "$core/packages" "$work/packages"
ln -s "$core/fonts" "$work/fonts"
cp "$core/checkout/jc4880p443.yaml" "$work/checkout/"
cd "$work/checkout"
umask 077
python3 - <<'PY'
import base64, json, secrets
from pathlib import Path
Path('secrets.yaml').write_text(json.dumps({
    "wifi_ssid": "filmix-ci-" + secrets.token_hex(4),
    "wifi_password": secrets.token_hex(16),
    "api_encryption_key": base64.b64encode(secrets.token_bytes(32)).decode(),
    "ota_password": secrets.token_hex(16),
    "ap_password": secrets.token_hex(16),
}))
PY
cat > filmix-check.yaml <<EOF
substitutions:
  DEVICE_NAME: "filmix-check"
  DEVICE_FRIENDLY_NAME: "Filmix check"
  CHIP_REVISION: "103"
  LANGUAGE: "ru"
  LVGL_ROTATION: "180"
packages:
  screen: !include jc4880p443.yaml
  plugin_filmix: !include "$repo/plugin.yaml"
external_components:
  - source: {type: local, path: "$repo/components"}
    components: [filmix]
EOF
esphome compile filmix-check.yaml
# A build must include our native component, not just the base display.
test -n "$(find . -type f -path '*/filmix/filmix.cpp' -print -quit)"
test -n "$(find . -type f -name 'firmware.ota.bin' -size +0c -print -quit)"
test -n "$(find . -type f -name 'firmware.factory.bin' -size +0c -print -quit)"
echo "JC4880P443 portrait, ESP32-P4 v1.3, RU, Filmix: compile passed"
