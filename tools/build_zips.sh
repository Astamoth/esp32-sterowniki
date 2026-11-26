#!/usr/bin/env bash
# Buduje paczki ZIP do instalacji w Arduino IDE (do katalogu dist/).
#   tools/build_zips.sh
# Wynik: dist/ControllerCore-<wersja>.zip, dist/CcSecrets-<wersja>.zip, dist/<sterownik>.zip
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p dist
ver() { grep -m1 '^version=' "$1/library.properties" | cut -d= -f2; }

# Biblioteki (bez testow na komputerze i bez folderu extras)
v=$(ver libraries/ControllerCore)
rm -f "dist/ControllerCore-$v.zip"
(cd libraries && zip -qr "../dist/ControllerCore-$v.zip" ControllerCore -x 'ControllerCore/extras/host_test/build/*')

# Szablon CcSecrets (puste pola)
v=$(ver templates/CcSecrets)
rm -f "dist/CcSecrets-$v.zip"
(cd templates && zip -qr "../dist/CcSecrets-$v.zip" CcSecrets)

# Sterowniki: folder szkicu z plikami .ino i .h
for d in firmware/*/; do
  name=$(basename "$d")
  rm -f "dist/$name.zip"
  (cd firmware && zip -qr "../dist/$name.zip" "$name")
done
ls -l dist
