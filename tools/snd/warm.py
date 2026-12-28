# The whole sentence, laugh and all, is said by one lively voice first, and only then changed into the voice we want.
import os, sys, time, numpy as np, soundfile as sf, torch
os.makedirs("out", exist_ok=True); torch.set_num_threads(os.cpu_count()); step = sys.argv[1]
L = [l.strip() for l in open("tools/snd/lines.txt", encoding="utf-8") if l.strip()]
if step == "say":
    from omnivoice import OmniVoice
    m = OmniVoice.from_pretrained("oddadmix/lahgtna-omnivoice-v2", device_map="cpu", dtype=torch.float32)
    torch.manual_seed(5); x = m.generate(text=L[1], language="ps", instruct="female, young adult", num_step=32)[0]; sf.write("out/lively.wav", np.asarray(x, np.float32).reshape(-1), 24000); print("MADE lively", flush=True)
    for i, t in enumerate(L):
        for s in range(2):
            torch.manual_seed(s); x = m.generate(text=t, ref_audio="out/lively.wav", ref_text=L[1], language="ps", num_step=32)[0]; sf.write(f"out/warm-{i}-{s}.wav", np.asarray(x, np.float32).reshape(-1), 24000); print("MADE", i, s, flush=True)
else:
    import glob
    from chatterbox.vc import ChatterboxVC
    v = ChatterboxVC.from_pretrained("cpu")
    for f in sorted(glob.glob("out/warm-*.wav") + ["out/lively.wav"]):
        y = v.generate(f, target_voice_path="tools/snd/ref.wav"); sf.write(f.replace("out/", "out/hers-"), y.squeeze().numpy(), v.sr); print("TURNED", f, flush=True)
