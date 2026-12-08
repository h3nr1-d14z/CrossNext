#!/bin/bash
# Signs the built Lite firmware and publishes it for the reader's
# Settings > Device > Check for Updates.
# Usage: pio run -e gh_release_x4pro && scripts_local/publish_lite.sh "what changed"
#        add --dry-run as the second argument to sign and check only.
set -euo pipefail
cd "$(dirname "$0")/.."
REPO=h3nr1-d14z/CrossNext
KEY="${CROSSNEXT_OTA_KEY:-$HOME/x4pro-firmware/ota-signing/ota-key.pem}"
BIN=.pio/build/gh_release_x4pro/firmware.bin
SLOT=8257536
NOTES="${1:?usage: publish_lite.sh \"what changed\" [--dry-run]}"

version=$(sed -n '/^\[crossplay\]/,/^\[/s/^version *= *//p' platformio.ini)
[[ "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "cannot read the version from platformio.ini"; exit 1; }
grep -aqF "CrossNext-ESP32-$version" "$BIN" || { echo "$BIN is not $version: build first"; exit 1; }
# The next version is one step from the published one: see "Đánh số phiên bản" in README.md.
last=$(gh release view --repo "$REPO" --json tagName --jq .tagName)
IFS=. read -r major minor patch <<< "${last#v}"
case "$version" in
  "$major.$minor.$((patch + 1))" | "$major.$((minor + 1)).0" | "$((major + 1)).0.0") ;;
  *) echo "$version does not follow $last: use $major.$minor.$((patch + 1)), $major.$((minor + 1)).0 or $((major + 1)).0.0"; exit 1 ;;
esac
size=$(wc -c < "$BIN" | tr -d ' ')
(( size <= SLOT )) || { echo "$size bytes does not fit the $SLOT byte slot"; exit 1; }

out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
asset="$out/CrossNext-X4PRO-OTA.bin"
cp "$BIN" "$asset"
{ printf '%s\n' "$version"; cat "$asset"; } > "$out/signed"
openssl dgst -sha256 -sign "$KEY" -out "$asset.sig" "$out/signed"
# Check against the key the firmware carries, not the one next to the private key.
python3 - "$out/pub.der" <<'PY'
import re, sys
text = open("src/network/LiteRelease.h").read()
body = text[text.index("kPublicKey[] = {"):]
open(sys.argv[1], "wb").write(bytes(int(x, 16) for x in re.findall(r"0x([0-9a-f]{2}),", body[:body.index("};")])))
PY
openssl pkey -pubin -inform DER -in "$out/pub.der" -out "$out/pub.pem"
openssl dgst -sha256 -verify "$out/pub.pem" -signature "$asset.sig" "$out/signed"
# What the reader asks for first: the part of GitHub's release JSON it uses.
name=$(basename "$asset")
printf '{"tag_name":"v%s","assets":[{"name":"%s","size":%s,"browser_download_url":"https://github.com/%s/releases/download/v%s/%s"}]}\n' \
  "$version" "$name" "$size" "$REPO" "$version" "$name" > "$out/latest.json"
cat "$out/latest.json"
echo "$version: $size bytes"
[[ "${2:-}" == "--dry-run" ]] && exit 0

gh release create "v$version" "$asset" "$asset.sig" "$out/latest.json" --repo "$REPO" --title "$version" --notes "$NOTES" --latest
