#!/bin/sh
# Downloads the datasets and fonts into ./data (ignored by git). Needs npm and curl.
set -e
cd "$(dirname "$0")"
mkdir -p data/fonts && cd data
[ -f package.json ] || npm init -y >/dev/null
npm install --silent quran-json@3.1.2 hadith@1.3.0 kfgqpc-uthmanic-script-hafs-regular@1.0.0
cp node_modules/kfgqpc-uthmanic-script-hafs-regular/arabic.otf fonts/KFGQPC-Hafs.otf
G=https://raw.githubusercontent.com/google/fonts/main/ofl
curl -sSL -o fonts/Amiri-Regular.ttf "$G/amiri/Amiri-Regular.ttf"
curl -sSL -o "fonts/NotoNastaliqUrdu[wght].ttf" "$G/notonastaliqurdu/NotoNastaliqUrdu%5Bwght%5D.ttf"
curl -sSL -o "fonts/Nunito[wght].ttf" "$G/nunito/Nunito%5Bwght%5D.ttf"
echo "data ready"
