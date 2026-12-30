#!/usr/bin/env bash
# من العقل المدموج إلى ملف واحد للتلفون. usage: finish.sh <merged> <number> <out.gguf> <work>
set -euo pipefail
M=$1; N=$2; OUT=$3; W=$4; TAG=b13721; mkdir -p "$W"
[ -d "$W/llama.cpp" ] || git clone -q --depth 1 -b $TAG https://github.com/ggml-org/llama.cpp "$W/llama.cpp"
[ -x "$W/q/bin/llama-quantize" ] || { cmake -S "$W/llama.cpp" -B "$W/q" -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DLLAMA_BUILD_TESTS=OFF -DLLAMA_BUILD_SERVER=OFF -DLLAMA_BUILD_APP=OFF -DLLAMA_OPENSSL=OFF >/dev/null; cmake --build "$W/q" --target llama-quantize -j"$(nproc)" >/dev/null; }
PYTHONPATH="$W/llama.cpp/gguf-py" python3 "$W/llama.cpp/convert_hf_to_gguf.py" "$M" --outtype bf16 --model-name "hers.brain $N" --outfile "$W/full.gguf"
rm -rf "$M"
"$W/q/bin/llama-quantize" "$W/full.gguf" "$OUT" Q4_K_M | tail -4
rm -f "$W/full.gguf"; ls -l "$OUT"; head -c 4 "$OUT" | grep -q GGUF
