# Two questions: can a hand be redrawn in less time, and does the picture show the action that was asked for?
import glob, os, sys
sys.argv = [sys.argv[0], "-1", *sys.argv[1:]]
src = open(os.path.join(os.path.dirname(__file__), "hands.py")).read().split("\nP = [")[0]
exec(src)
def draw2(prompt, out, w, h, seed, ref, steps):
    t = time.time()
    a = [SD, "--diffusion-model", "dit.gguf", "--llm", "llm.gguf", "--vae", "vae.safetensors", "--cfg-scale", "1", "--steps", str(steps), "--sampling-method", "euler", "--diffusion-fa", "--mmap", "-t", str(os.cpu_count()), "-W", str(w), "-H", str(h), "-s", str(seed), "-p", prompt, "-o", out]
    if ref: a += ["-r", ref]
    subprocess.run(a, env=env, capture_output=True, text=True); s = round(time.time() - t); print("TIME", out, w, h, "steps", steps, s, "s", flush=True); return s
os.makedirs("out", exist_ok=True)
kind, name = sys.argv[2], sys.argv[3]
if kind == "fast":
    im = Image.open(f"p/{name}.jpg").convert("RGB").crop((0, 0, 512, 640)); sheet = Image.new("RGB", (4 * 330, 2 * 350), "white")
    for i, b in enumerate(boxes(im)[:2]):
        old = im.crop(square(b, *im.size)); sheet.paste(old.resize((320, 320)), (0, i * 350))
        for k, (n, steps) in enumerate([(512, 4), (512, 2), (384, 4)]):
            old.resize((n, n), Image.LANCZOS).save("ref.png")
            s = draw2("The same photo, unchanged framing, pose, clothes, colors and light. The hand is anatomically correct: exactly four fingers and one thumb, natural proportions, clean separate fingers. Sharp realistic photo", f"f{i}{k}.png", n, n, 700 + i, "ref.png", steps)
            sheet.paste(Image.open(f"f{i}{k}.png").convert("RGB").resize((320, 320), Image.LANCZOS), ((k + 1) * 330, i * 350)); ImageDraw.Draw(sheet).text(((k + 1) * 330, i * 350 + 325), f"{n}px {steps} steps {s}s", fill="red")
    sheet.save(f"out/fast-{name}.jpg", quality=92)
else:
    A = {"wink": "winking at the camera with one eye closed, playful smile", "kiss": "blowing a kiss to the camera, one open hand in front of her lips", "hairtie": "tying her long hair into a ponytail with both hands behind her head", "thumb": "giving a thumbs up to the camera", "dance": "dancing in the living room, arms raised, mid movement", "peace": "making a peace sign with two fingers beside her face", "heart": "making a heart shape with both hands", "laugh": "laughing with her head tilted back, covering her mouth with one hand", "tongue": "sticking out her tongue playfully at the camera", "sleep": "lying on a pillow half asleep under a blanket, eyes almost closed", "point": "pointing at the camera with one finger", "wink2": "winking, her left eye closed and her right eye wide open, at the camera with a playful smile", "tongue2": "sticking her tongue out playfully at the camera", "pout2": "pouting at the camera with raised lips and frowning eyebrows, pretending to be angry", "drink": "drinking from a cup of coffee, eyes over the rim"}
    for n, seed in ((0, 31), (1, 92)):
        draw2(f"Candid everyday smartphone photo of a 24 year old adult woman with brown hair. She is {A[name]}. Living room at home, wearing a green sweater. Fully dressed, natural and unposed, realistic skin" + (". Close selfie, head and shoulders only, her hands are outside the picture" if name[-1] == "2" else ", natural hands, each hand with four fingers and a thumb"), f"out/act-{name}-{n}.png", 512, 640, seed, None, 4)
    s = Image.new("RGB", (1024, 640)); [s.paste(Image.open(f"out/act-{name}-{n}.png").convert("RGB"), (n * 512, 0)) for n in (0, 1)]; s.save(f"out/act-{name}.jpg", quality=90)
