# Draws people with visible hands, then redraws every hand by itself in large and puts it back. For counting fingers by eye.
import glob, os, subprocess, sys, time
import numpy as np
from PIL import Image, ImageDraw, ImageFilter
import mediapipe as mp
SD = [p for p in glob.glob("bin/**/sd-cli", recursive=True)][0]; os.chmod(SD, 0o755)
env = dict(os.environ, LD_LIBRARY_PATH=os.path.dirname(os.path.abspath(SD)))
def draw(prompt, out, w, h, seed, ref=None):
    t = time.time()
    a = [SD, "--diffusion-model", "dit.gguf", "--llm", "llm.gguf", "--vae", "vae.safetensors", "--cfg-scale", "1", "--steps", "4", "--sampling-method", "euler", "--diffusion-fa", "--mmap", "-t", str(os.cpu_count()), "-W", str(w), "-H", str(h), "-s", str(seed), "-p", prompt, "-o", out]
    if ref: a += ["-r", ref]
    r = subprocess.run(a, env=env, capture_output=True, text=True)
    if not os.path.exists(out): print(r.stdout[-800:], r.stderr[-800:])
    print("DRAW", out, w, h, round(time.time() - t), "s", flush=True)
def boxes(img):
    # The finder misses small hands in a whole picture, so it also looks at enlarged parts.
    W, H = img.size; found = []
    with mp.solutions.hands.Hands(static_image_mode=True, max_num_hands=4, min_detection_confidence=0.35) as f:
        views = [(0, 0, W, H)] + [(x, y, x + W // 2, y + H // 2) for x in (0, W // 4, W // 2) for y in (0, H // 4, H // 2)]
        for v in views:
            part = img.crop(v); k = 768 / max(part.size); part = part.resize((int(part.width * k), int(part.height * k)), Image.LANCZOS)
            r = f.process(np.array(part))
            for m in r.multi_hand_landmarks or []:
                xs = [q.x * (v[2] - v[0]) + v[0] for q in m.landmark]; ys = [q.y * (v[3] - v[1]) + v[1] for q in m.landmark]
                b = (min(xs), min(ys), max(xs), max(ys))
                if any(min(b[2], o[2]) - max(b[0], o[0]) > 0.4 * min(b[2] - b[0], o[2] - o[0]) and min(b[3], o[3]) - max(b[1], o[1]) > 0.4 * min(b[3] - b[1], o[3] - o[1]) for o in found): continue
                found.append(b)
    return found
def square(b, W, H, k=1.9):
    s = max(b[2] - b[0], b[3] - b[1], 48) * k; s = min(s, W, H); cx, cy = (b[0] + b[2]) / 2, (b[1] + b[3]) / 2
    x = min(max(cx - s / 2, 0), W - s); y = min(max(cy - s / 2, 0), H - s); return tuple(int(round(v)) for v in (x, y, x + s, y + s))
def fix(img, name, seed, what):
    crops = []
    for i, b in enumerate(boxes(img)):
        q = square(b, *img.size); old = img.crop(q); big = old.resize((512, 512), Image.LANCZOS); big.save("ref.png"); out = f"tmp-{name}-{i}.png"
        draw(f"The same photo, unchanged framing, pose, clothes, colors and light. The hand is anatomically correct: exactly four fingers and one thumb, natural proportions, clean separate fingers, {what}. Sharp realistic photo", out, 512, 512, seed + i, "ref.png")
        if not os.path.exists(out): continue
        new = Image.open(out).convert("RGB"); a = np.asarray(new, float); o = np.asarray(big, float)
        ring = np.ones((512, 512), bool); ring[64:448, 64:448] = False
        a = (a - a[ring].mean(0)) * (o[ring].std(0) / (a[ring].std(0) + 1e-3)).clip(0.8, 1.25) + o[ring].mean(0)
        shift = np.abs(a[ring] - o[ring]).mean()
        new = Image.fromarray(a.clip(0, 255).astype("uint8")).resize(old.size, Image.LANCZOS)
        m = Image.new("L", old.size, 0); e = int(old.width * 0.12); ImageDraw.Draw(m).rounded_rectangle((e, e, old.width - e, old.height - e), old.width // 5, fill=255)
        m = m.filter(ImageFilter.GaussianBlur(old.width * 0.05)); before = old.copy(); img.paste(Image.composite(new, old, m), q[:2])
        crops.append((before, img.crop(q))); print("HAND", name, i, "size", round(max(b[2] - b[0], b[3] - b[1])), "edge difference", round(float(shift), 1), flush=True)
    return crops
P = [("cup", "sitting at a kitchen table holding a coffee cup with both hands", "holding the cup"), ("phone", "standing on a balcony holding a phone in one hand", "holding the phone"), ("hair", "mirror free selfie, one hand in her hair", "fingers in the hair"),
     ("wave", "waving at the camera with one open hand", "open hand waving"), ("chin", "resting her chin on her hand at a desk", "relaxed under the chin"), ("flower", "holding a small bunch of flowers", "holding the stems"),
     ("book", "sitting on a sofa reading a book", "holding the book"), ("cook", "standing in the kitchen stirring a pot with a wooden spoon", "holding the spoon"), ("walk", "full length, walking in the street, arms at her sides", "relaxed at her side"), ("cat", "sitting on the floor petting a cat", "resting on the fur")]
job = int(sys.argv[1]); os.makedirs("out", exist_ok=True)
for k in range(2):
    n = job * 2 + k; name, scene, what = P[n % len(P)]; tag = f"{n:02d}-{name}"; seed = 500 + n * 37
    prompt = f"Candid everyday smartphone photo of a 24 year old adult woman with brown hair, {scene}, casual clothes, realistic skin, natural hands"
    draw(prompt, "a.png", 512, 640, seed); draw(prompt, "b.png", 768, 960, seed)
    a = Image.open("a.png").convert("RGB"); c = a.copy(); crops = fix(c, tag, seed, what)
    b = Image.open("b.png").convert("RGB").resize((512, 640), Image.LANCZOS)
    s = Image.new("RGB", (512 * 3 + 520, 640), "white"); s.paste(a, (0, 0)); s.paste(c, (512, 0)); s.paste(b, (1024, 0))
    for i, (x, y) in enumerate(crops[:2]): s.paste(x.resize((256, 256), Image.LANCZOS), (1540, i * 260)); s.paste(y.resize((256, 256), Image.LANCZOS), (1800, i * 260))
    s.save(f"out/{tag}.jpg", quality=90); [os.remove(f) for f in ("a.png", "b.png")]
