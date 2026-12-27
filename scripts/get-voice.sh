#!/usr/bin/env bash
# Collects her voice (Apache-2.0) into vendor/voice: the sound model, the vowel-mark model and the text front end.
set -euo pipefail
cd "$(dirname "$0")/.."
V=vendor/voice; HF=https://huggingface.co/oddadmix/tiny-voca-neural-levantine-code-switching/resolve/main
mkdir -p $V/models $V/scripts/tiny_voca
get() { curl -fsSL --retry 4 -o "$2" "$1"; }
get $HF/onnx/model.onnx $V/models/voice.onnx
get $HF/onnx/model.json $V/models/voice.json
get $HF/LICENSE $V/LICENSE
for f in __init__ arabic_frontend config french numbers text; do get $HF/code/tiny_voca/$f.py $V/scripts/tiny_voca/$f.py; done
get $HF/code/tiny_voca_neural_onnx.py $V/scripts/tiny_voca_neural_onnx.py
get https://github.com/abjadai/catt/releases/download/v2/ed_model_onnx.zip /tmp/catt.zip
unzip -qo -j /tmp/catt.zip '*.onnx' -d /tmp/catt-ed
mv /tmp/catt-ed/encoder.onnx $V/models/marks-encoder.onnx; mv /tmp/catt-ed/decoder.onnx $V/models/marks-decoder.onnx
cp core/voice/room_text.py $V/scripts/
ls -l $V/models $V/scripts
