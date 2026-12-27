#!/usr/bin/env bash
# Puts the voice and the small Python library into a built app. usage: pack-app.sh <Room.app> <iphoneos|iphonesimulator>
set -euo pipefail
cd "$(dirname "$0")/.."
APP=$1; SDK=$2; [ "$SDK" = iphoneos ] && SLICE=ios-arm64 || SLICE=$(basename "$(ls -d vendor/parts/Python.xcframework/ios-arm64*simulator)")
cp -R vendor/voice "$APP/voice"
cp tests/samples/hand.ttf "$APP/"
X=vendor/parts/Python.xcframework; P="$APP/python/lib/python3.13"; mkdir -p "$APP/python/lib"
cp -R $X/lib/python3.13 "$P"; mkdir -p "$P/lib-dynload"; cp $X/$SLICE/lib-arm64/python3.13/lib-dynload/*.so "$P/lib-dynload/"
cp $X/$SLICE/lib-arm64/python3.13/_sysconfigdata*.py "$P/" 2>/dev/null || true
rm -rf "$P"/{test,idlelib,tkinter,turtledemo,ensurepip,pydoc_data,lib2to3,asyncio,multiprocessing,concurrent,curses,dbm,sqlite3,unittest,wsgiref,xml,xmlrpc,venv,http,email,html,urllib,ctypes,site-packages,config-*,__phello__}
find "$P" -name __pycache__ -prune -exec rm -rf {} +
# iOS only loads code from the Frameworks folder: each needed extension becomes a framework, with a pointer left behind.
KEEP=" unicodedata math _struct _json _random _bisect _heapq _datetime _hashlib _sha2 _sha1 _sha3 _md5 _blake2 _opcode _csv binascii zlib array _pickle _contextvars _posixsubprocess select "
for so in "$P"/lib-dynload/*.so; do
  name=$(basename "$so"); mod=${name%%.*}
  if [[ "$KEEP" != *" $mod "* ]]; then rm "$so"; continue; fi
  F="$APP/Frameworks/$mod.framework"; mkdir -p "$F"; mv "$so" "$F/$mod"
  install_name_tool -id "@rpath/$mod.framework/$mod" "$F/$mod" 2>/dev/null || true
  /usr/libexec/PlistBuddy -c "Add CFBundleIdentifier string com.silentstorm.room.py.${mod//_/-}x" -c "Add CFBundleName string $mod" -c "Add CFBundleExecutable string $mod" -c "Add CFBundlePackageType string FMWK" \
    -c "Add CFBundleShortVersionString string 1.0" -c "Add CFBundleVersion string 1" -c "Add MinimumOSVersion string 17.0" -c "Add CFBundleSupportedPlatforms array" \
    -c "Add CFBundleSupportedPlatforms:0 string $([ "$SDK" = iphoneos ] && echo iPhoneOS || echo iPhoneSimulator)" "$F/Info.plist" >/dev/null
  echo "Frameworks/$mod.framework/$mod" > "${so%.so}.fwork"
  echo "python/lib/python3.13/lib-dynload/${name%.so}.fwork" > "$F/$mod.origin"
done
du -sh "$APP" "$APP"/{voice,python,Frameworks}; ls "$APP/Frameworks"
