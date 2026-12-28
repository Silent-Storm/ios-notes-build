#!/usr/bin/env bash
# Builds llama.cpp for iPhone/iPad and for the simulator, each merged into one library: vendor/lib-<sdk>/libllama_all.a
set -euo pipefail
cd "$(dirname "$0")/.."
SRC=${1:?usage: build-llama-ios.sh <llama.cpp source>}
OUT="$PWD/vendor"
rm -rf "$OUT/include" "$OUT"/lib-*; mkdir -p "$OUT/include"
for SDK in iphoneos iphonesimulator; do
  cmake -S "$SRC" -B build/llama-$SDK -G Xcode \
    -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=$SDK -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=17.0 \
    -DCMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED=NO -DCMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_REQUIRED=NO \
    -DBUILD_SHARED_LIBS=OFF -DLLAMA_BUILD_APP=OFF -DLLAMA_BUILD_COMMON=OFF -DLLAMA_BUILD_EXAMPLES=OFF -DLLAMA_BUILD_TOOLS=OFF \
    -DLLAMA_BUILD_TESTS=OFF -DLLAMA_BUILD_SERVER=OFF -DLLAMA_BUILD_MTMD=ON -DLLAMA_OPENSSL=OFF \
    -DGGML_METAL=ON -DGGML_METAL_EMBED_LIBRARY=ON -DGGML_BLAS_DEFAULT=ON -DGGML_NATIVE=OFF -DGGML_OPENMP=OFF
  cmake --build build/llama-$SDK --config Release -- -quiet
  mkdir -p "$OUT/lib-$SDK"
  find build/llama-$SDK -name '*.a' -path "*Release-$SDK*" -print0 | xargs -0 xcrun libtool -static -o "$OUT/lib-$SDK/libllama_all.a"
done
cp "$SRC"/tools/mtmd/mtmd.h "$SRC"/tools/mtmd/mtmd-helper.h "$OUT/include/"
cp "$SRC"/include/llama.h "$SRC"/ggml/include/*.h "$OUT/include/"
