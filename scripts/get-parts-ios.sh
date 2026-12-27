#!/usr/bin/env bash
# The engines besides the brain, as separate frameworks so their copies of ggml never mix: drawing (sd), hearing (whisper), voice (onnxruntime + Python).
set -euo pipefail
cd "$(dirname "$0")/.."
P=$PWD/vendor/parts; W=$PWD/build/parts; rm -rf "$P"; mkdir -p "$P" "$W"

# Hearing
gh release download v1.8.2 -R ggml-org/whisper.cpp -p '*xcframework.zip' -D "$W/whisper" --clobber
unzip -qo "$W"/whisper/*.zip -d "$W/whisper"
cp -R "$(find "$W/whisper" -name whisper.xcframework -type d | head -1)" "$P/"

# Voice
curl -fsSL --retry 3 -o "$W/ort.zip" https://api.nuget.org/v3-flatcontainer/microsoft.ml.onnxruntime/1.23.2/microsoft.ml.onnxruntime.1.23.2.nupkg
unzip -qo "$W/ort.zip" 'runtimes/ios/*' -d "$W/ort"; unzip -qo "$W/ort/runtimes/ios/native/onnxruntime.xcframework.zip" -d "$W/ort"
cp -R "$W/ort/onnxruntime.xcframework" "$P/"; cp -R "$W/ort/onnxruntime.xcframework/ios-arm64/onnxruntime.framework/Headers" "$P/ort-headers"; file "$P/onnxruntime.xcframework/ios-arm64/onnxruntime.framework/onnxruntime"
PY=3.13-b20
gh release download "$PY" -R beeware/Python-Apple-support -p '*iOS-support*' -D "$W/python" --clobber
tar xzf "$W"/python/*.tar.gz -C "$W/python"; cp -R "$W/python/Python.xcframework" "$P/"

# Drawing, at the exact version the samples were made with
[ -d "$W/sd" ] || git clone -q --recursive --shallow-submodules --depth 1 -b master-1350-f8259ea https://github.com/leejet/stable-diffusion.cpp "$W/sd"
sd() { # sdk, extra
  cmake -S "$W/sd" -B "$W/sd-$1" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT="$1" -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=17.0 \
    -DSD_BUILD_SHARED_LIBS=ON -DSD_BUILD_EXAMPLES=OFF -DSD_METAL=ON -DSD_WEBP=OFF -DSD_WEBM=OFF -DSD_OPUS=OFF -DSD_OPENSSL=OFF -DSD_BUILD_PCH=OFF \
    -DGGML_METAL_EMBED_LIBRARY=ON -DGGML_NATIVE=OFF -DGGML_OPENMP=OFF -DCMAKE_OBJC_FLAGS="-DGGMLMetalClass=RoomSDMetalClass" -DCMAKE_SHARED_LINKER_FLAGS="-Wl,-exported_symbol,_sd_*" -DCMAKE_MACOSX_BUNDLE=OFF -DCMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED=NO >"$W/sd-$1.log" 2>&1 || { tail -30 "$W/sd-$1.log"; exit 1; }
  cmake --build "$W/sd-$1" --target stable-diffusion >>"$W/sd-$1.log" 2>&1 || { grep -E "error|ld:" "$W/sd-$1.log" | head -30; exit 1; }
  local F="$W/fw-$1/RoomSD.framework"; rm -rf "$F"; mkdir -p "$F/Headers"
  cp "$(find "$W/sd-$1" -name 'libstable-diffusion*.dylib' -type f | head -1)" "$F/RoomSD"
  install_name_tool -id @rpath/RoomSD.framework/RoomSD "$F/RoomSD"
  cp "$W/sd/include/stable-diffusion.h" "$F/Headers/"
  local PL; [ "$1" = iphoneos ] && PL=iPhoneOS || PL=iPhoneSimulator
  /usr/libexec/PlistBuddy -c "Add CFBundleIdentifier string com.silentstorm.room.sd" -c "Add CFBundleName string RoomSD" -c "Add CFBundleExecutable string RoomSD" -c "Add CFBundlePackageType string FMWK" \
    -c "Add CFBundleShortVersionString string 1.0" -c "Add CFBundleVersion string 1" -c "Add MinimumOSVersion string 17.0" -c "Add CFBundleSupportedPlatforms array" -c "Add CFBundleSupportedPlatforms:0 string $PL" "$F/Info.plist" >/dev/null
  otool -L "$F/RoomSD"; nm -gU "$F/RoomSD" | grep -c " _sd_"
}
command -v ninja >/dev/null || brew install -q ninja
sd iphoneos; sd iphonesimulator
xcodebuild -create-xcframework -framework "$W/fw-iphoneos/RoomSD.framework" -framework "$W/fw-iphonesimulator/RoomSD.framework" -output "$P/RoomSD.xcframework"
find "$P" -name dSYMs -prune -exec rm -rf {} +; du -sh "$P"/*
