import sys, os, re, json, time, numpy as np, soundfile as sf, torch
which = sys.argv[1]; os.makedirs("out", exist_ok=True); torch.set_num_threads(os.cpu_count())
REF, SAID = "tools/snd/ref.wav", "صباح الخير، كيف كان يومك؟ أنا اليوم صحيت بكير وعملت قهوة وقعدت على البلكونة."
L = [l.strip() for l in open("tools/snd/lines.txt", encoding="utf-8") if l.strip()]
bare = lambda t: re.sub(r"\s*\[[a-z]+\]\s*", " ", t).strip()
def keep(n, x, sr):
    x = np.asarray(x, np.float32).reshape(-1); sf.write(f"out/{which}-{n}.wav", x, sr); print("MADE", which, n, round(len(x) / sr, 2), flush=True)
if which == "omni":
    from omnivoice import OmniVoice
    m = OmniVoice.from_pretrained("oddadmix/lahgtna-omnivoice-v2", device_map="cpu", dtype=torch.float32)
    for i, t in enumerate(L):
        for s in range(3):
            torch.manual_seed(s); a = time.time(); keep(f"{i}-{s}", m.generate(text=t, ref_audio=REF, ref_text=SAID, language="ps", num_step=32)[0], 24000); print(time.time() - a)
        torch.manual_seed(5); keep(f"{i}-free", m.generate(text=t, language="ps", instruct="female, young adult", num_step=32)[0], 24000)
elif which == "vox":
    from huggingface_hub import snapshot_download
    from voxcpm import VoxCPM
    d = snapshot_download("VoxCPM-Kernel/VoxCPM2-Arabic-Dialects", ignore_patterns=["adapters/*"]); a = snapshot_download("VoxCPM-Kernel/VoxCPM2-Arabic-Dialects", allow_patterns=["adapters/palestinian/*"]) + "/adapters/palestinian"
    print(open(a + "/lora_config.json").read()[:900])
    from voxcpm.model.voxcpm2 import LoRAConfig
    c = json.load(open(a + "/lora_config.json")); c = c.get("lora_config", c); ok = set(getattr(LoRAConfig, "model_fields", None) or LoRAConfig.__dataclass_fields__)
    m = VoxCPM.from_pretrained(d, load_denoiser=False, optimize=False, device="cpu", lora_config=LoRAConfig(**{k: v for k, v in c.items() if k in ok}), lora_weights_path=a)
    for i, t in enumerate(L):
        for s in range(2): keep(f"{i}-{s}", m.generate(text=bare(t), prompt_wav_path=REF, prompt_text=SAID, reference_wav_path=REF, seed=s, retry_badcase_max_times=1), 48000)
else:
    from transformers import AutoModelForCausalLM, AutoTokenizer
    from ncodec.codec import TTSCodec
    k = AutoTokenizer.from_pretrained("hamdallah/Sofelia-TTS"); m = AutoModelForCausalLM.from_pretrained("hamdallah/Sofelia-TTS", dtype=torch.float32).eval(); c = TTSCodec(); ctx = c.encode(REF)
    for i, t in enumerate(L):
        for s in range(3):
            torch.manual_seed(s); q = k(c.format_prompt(bare(t), ctx, None), return_tensors="pt", add_special_tokens=False)
            o = m.generate(**q, do_sample=True, temperature=0.7, top_p=0.95, top_k=50, repetition_penalty=1.2, max_new_tokens=700)[0, q["input_ids"].shape[1]:]
            w = c.decode(k.decode(o, skip_special_tokens=False), ctx); keep(f"{i}-{s}", w.detach().float().cpu().numpy() if hasattr(w, "detach") else w, 48000)
