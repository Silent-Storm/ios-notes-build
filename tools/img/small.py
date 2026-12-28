# The same face, the same words and the same seeds for two painters: does the lighter one keep who she is?
import glob, os, subprocess, sys, time, json
import numpy as np, cv2
SD = glob.glob("bin/**/sd-cli", recursive=True)[0]; os.chmod(SD, 0o755); os.makedirs("out", exist_ok=True)
env = dict(os.environ, LD_LIBRARY_PATH=os.path.dirname(os.path.abspath(SD)))
def draw(model, prompt, out, seed, ref=None):
    t = time.time(); a = ["/usr/bin/time", "-v", SD, "--diffusion-model", model, "--llm", "llm.gguf", "--vae", "vae.safetensors", "--cfg-scale", "1", "--steps", "4", "--sampling-method", "euler", "--diffusion-fa", "--mmap", "-t", str(os.cpu_count()), "-W", "512", "-H", "640", "-s", str(seed), "-p", prompt, "-o", out]
    if ref: a += ["-r", ref]
    r = subprocess.run(a, env=env, capture_output=True, text=True)
    if not os.path.exists(out): print(r.stdout[-1500:], r.stderr[-1500:]); return
    peak = [l for l in r.stderr.splitlines() if "Maximum resident" in l]; steps = [l.strip()[-90:] for l in (r.stdout + r.stderr).splitlines() if "completed" in l or "taking" in l]
    print("DRAW", out, round(time.time() - t), "s", peak[0].split()[-1] if peak else "", "KB", steps[-4:], flush=True)
draw("dit.gguf", "Smartphone portrait photo of a fictional 24 year old adult woman with short curly auburn hair, green eyes and freckles, plain grey sweater, looking at the camera, soft daylight, neutral wall", "out/face.png", 77)
S = [("shop", "in a small grocery shop in front of a chocolate shelf, holding two chocolate bars, mustard sweater and jeans, amused smile"),
     ("balcony", "sitting on a small balcony in the evening with a cup of tea, grey hoodie, mint plants, soft smile"),
     ("rain", "under an umbrella on a rainy street at night, long black coat, laughing"),
     ("dinner", "at a candlelit table on a terrace at night, elegant burgundy evening dress, playful half smile, city lights behind"),
     ("full", "full body, walking in a park in the afternoon, white blouse, long blue skirt, turning to the camera")]
for name, words in S:
    p = f"Candid everyday smartphone photo. The same woman with exactly the same face, eyes, nose, lips and hair. She is {words}. Fully dressed, realistic skin, natural hands"
    for who, m in (("big", "dit.gguf"), ("small", "bonsai.gguf")): draw(m, p, f"out/{name}-{who}.png", 300, "out/face.png")
for who, m in (("big", "dit.gguf"), ("small", "bonsai.gguf")):
    draw(m, "Candid smartphone photo, a cup of coffee spilled on a wooden table next to a phone and keys, morning light", f"out/coffee-{who}.png", 5)
from insightface.app import FaceAnalysis
f = FaceAnalysis(providers=["CPUExecutionProvider"], allowed_modules=["detection", "recognition"]); f.prepare(ctx_id=-1, det_size=(640, 640))
def one(p):
    v = f.get(cv2.imread(p)); return max(v, key=lambda x: (x.bbox[2] - x.bbox[0]) * (x.bbox[3] - x.bbox[1])).normed_embedding if v else None
a = one("out/face.png")
for name, _ in S:
    for who in ("big", "small"):
        b = one(f"out/{name}-{who}.png") if os.path.exists(f"out/{name}-{who}.png") else None; print("SAME", name, who, None if b is None else round(float(a @ b), 3), flush=True)
