# On-device chat for iPhone

A small SwiftUI app that runs a language model, speech and image generation on the phone itself (llama.cpp, whisper.cpp, stable-diffusion.cpp, onnxruntime).
The app is built by GitHub Actions as an unsigned IPA. It ships empty: a `her.json` and a `face.png` beside the program decide who you talk to.

`tests/samples/hand.ttf` is Playpen Sans Arabic (SIL Open Font License). `core/third_party/json.hpp` is nlohmann/json (MIT).
