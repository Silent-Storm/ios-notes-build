#!/usr/bin/env bash
# One zip: the program, the app, the guide, the source. usage: make-package.sh <empty.ipa> <tools.zip> <out folder>
set -euo pipefail
cd "$(dirname "$0")/.."; IPA=$1; KIT=$2; OUT=$3; N=$(python3 -c "import json;print(json.load(open('her/home-seed/who.json'))['name'])"); D="$OUT/بكج $N"
[ -e "$D" ] && { echo "exists: $D"; exit 1; }; mkdir -p "$D/1 الكمبيوتر/أدوات" "$D/2 الآيفون" "$D/3 المصدر"
./scripts/make-limits.sh; cp tools/maker/maker.html home/ui/maker.html
(cd home && GOOS=windows GOARCH=amd64 go build -trimpath -ldflags "-H windowsgui -s -w" -o "$D/1 الكمبيوتر/بيت $N.exe" .)
unzip -q "$KIT" -d "$D/kit" && mv "$D"/kit/kit/* "$D/1 الكمبيوتر/أدوات/" 2>/dev/null || mv "$D"/kit/* "$D/1 الكمبيوتر/أدوات/"; rm -r "$D/kit"
python3 her/dress.py "$IPA" her/face-512.png "$D/2 الآيفون/Room-0.7.0.ipa"
cp docs/guide.html "$D/الدليل.html"; cp docs/start.txt "$D/ابدأ من هون.txt"
git archive HEAD | tar x -C "$D/3 المصدر"
(cd "$OUT" && python3 -c "
import zipfile,os
z=zipfile.ZipFile('Room-0.7.0.zip','w',zipfile.ZIP_DEFLATED) # python writes the Arabic names so that Windows reads them
[z.write(os.path.join(r,x)) for r,d,f in os.walk('.') for x in f if not x.endswith('.zip')]; z.close()")
