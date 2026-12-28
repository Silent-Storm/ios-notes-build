"""Laughs, sighs and breaths of real people (VocalSound, CC BY-SA 4.0), turned into one synthetic voice. Writes out/*.wav and a table."""
import glob, json, os, random, subprocess, sys, zipfile, numpy as np, soundfile as sf, librosa, torch
torch.set_num_threads(4); os.makedirs("out", exist_ok=True); random.seed(3)
from huggingface_hub import HfApi, hf_hub_download
api = HfApi(); src = None
for repo in ("MahiA/VocalSound",):
    files = api.list_repo_files(repo, repo_type="dataset"); print(repo, files[:10]); z = [f for f in files if f.endswith(".zip")]
    if z: src = hf_hub_download(repo, z[0], repo_type="dataset"); break
zf = zipfile.ZipFile(src); names = [n for n in zf.namelist() if n.endswith(".wav")]; print(len(names), names[:5])
age = {}
for n in zf.namelist():
    if n.endswith("_meta.json") or n.endswith("meta.csv"): print("meta", n)
    if n.endswith("_meta.json"):
        for r in json.loads(zf.read(n)): age[str(r[0])] = r
def pick(kind, k, lo, hi):
    c = [n for n in names if os.path.basename(n)[0] == "f" and os.path.basename(n)[:-4].endswith(kind)]; random.shuffle(c); good = []
    for n in c[:700]:
        who = os.path.basename(n).split("_")[0]; a = age.get(who); 
        if a and str(a[1]).isdigit() and not 18 <= int(a[1]) <= 35: continue
        with zf.open(n) as f: open("t.wav", "wb").write(f.read())
        x, sr = librosa.load("t.wav", sr=24000)
        if len(x) < 6000: continue
        r = librosa.feature.rms(y=x, frame_length=1024, hop_length=256)[0]; top, floor = r.max(), np.percentile(r, 10)
        if top < 0.03 or abs(x).max() > 0.985: continue
        on = np.where(r > max(top * 0.07, floor * 2.2))[0]
        if len(on) < 8: continue
        a_, b_ = max(0, on[0] * 256 - 700), min(len(x), on[-1] * 256 + 2400); d = (b_ - a_) / 24000
        if not lo <= d <= hi: continue
        snr = 20 * np.log10(top / max(floor, 1e-5)); good.append((snr, n, a_, b_))
    good.sort(reverse=True); print(kind, len(c), "->", len(good)); return good[:k]
from chatterbox.vc import ChatterboxVC
vc = ChatterboxVC.from_pretrained("cpu"); vc.set_target_voice("tools/snd/ref.wav")
from chatterbox.models.voice_encoder import VoiceEncoder
rows = []
for kind, tag, k, lo, hi in (("laughter", "laugh", 34, 0.5, 2.6), ("sigh", "sigh", 22, 0.6, 2.4)):
    for i, (snr, n, a, b) in enumerate(pick(kind, k, lo, hi)):
        with zf.open(n) as f: open("t.wav", "wb").write(f.read())
        x, _ = librosa.load("t.wav", sr=24000); x = x[a:b]; x = x / max(1e-4, abs(x).max()) * 0.85
        pad = np.zeros(4800, np.float32); sf.write("in.wav", np.concatenate([pad, x, pad]), 24000)
        try: y = vc.generate("in.wav").squeeze().numpy()
        except Exception as e: print("skip", n, e); continue
        name = f"{tag}{i:02d}"; sf.write(f"out/{name}.wav", y, vc.sr); sf.write(f"out/{name}-human.wav", x, 24000)
        f0 = librosa.yin(y, fmin=90, fmax=700, sr=vc.sr); rows.append(dict(name=name, file=os.path.basename(n), snr=round(float(snr), 1), sec=round(len(x) / 24000, 2), pitch=round(float(np.median(f0)), 0))); print(rows[-1], flush=True)
json.dump(rows, open("out/table.json", "w"), indent=1)
try:
    from chatterbox.mtl_tts import ChatterboxMultilingualTTS
    big = ChatterboxMultilingualTTS.from_pretrained(device="cpu")
    for i, t in enumerate(open("tools/snd/lines.txt", encoding="utf8").read().splitlines()):
        for ex, cfg in ((0.5, 0.5), (0.8, 0.3)):
            y = big.generate(t, language_id="ar", audio_prompt_path="tools/snd/ref.wav", exaggeration=ex, cfg_weight=cfg); sf.write(f"out/big{i}-{int(ex*10)}.wav", y.squeeze().numpy(), big.sr); print("big", i, ex, flush=True)
except Exception as e: print("BIG FAILED", repr(e))
