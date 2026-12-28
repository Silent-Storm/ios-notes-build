import glob, torch
from transformers import pipeline
p = pipeline("automatic-speech-recognition", "oddadmix/whisper-large-v3-turbo-arabic-dialectal-v2", device="cpu", torch_dtype=torch.float32)
with open("out/heard.txt", "a", encoding="utf-8") as f:
    for n in sorted(glob.glob("out/*.wav")):
        t = p(n, generate_kwargs={"language": "arabic"})["text"]; print("HEARD", n, t, flush=True); f.write(n + "\t" + t + "\n")
