# A small painter in six steps. Quality only, the speed is the phone's to tell.
import os, time, torch
from diffusers import StableDiffusionPipeline, LCMScheduler, AutoencoderKL
torch.set_num_threads(os.cpu_count()); os.makedirs("out", exist_ok=True)
p = StableDiffusionPipeline.from_pretrained("Lykon/dreamshaper-8-lcm", torch_dtype=torch.float32, safety_checker=None, requires_safety_checker=False)
p.scheduler = LCMScheduler.from_config(p.scheduler.config)
p.vae = AutoencoderKL.from_pretrained("stabilityai/sd-vae-ft-mse", torch_dtype=torch.float32)
she = "candid smartphone photo of a 24 year old adult woman, dark brown hair, fully dressed, "
bad = "nude, cleavage, lingerie, child, teen, extra fingers, deformed hands, blurry, painting, cartoon, 3d render, text, watermark"
L = [("shop", .6, she + "standing in a small grocery shop in front of a chocolate shelf, holding two chocolate bars, mustard sweater and jeans, fluorescent light, amused smile"),
     ("balcony", .6, she + "sitting on a small balcony in the evening with a cup of tea, mint plants, grey hoodie, soft smile, warm light"),
     ("dress", .6, she + "at a candlelit table on a terrace at night, elegant burgundy satin evening dress, looking at the camera with a playful half smile, city lights behind"),
     ("rain", .6, she + "under an umbrella on a rainy street at night, long black coat, raindrops, laughing"),
     ("coffee", 0, "candid smartphone photo, a cup of coffee spilled on a wooden table next to a phone and keys, morning light"),
     ("cat", 0, "candid smartphone photo, a ginger cat sleeping on stone stairs of an old house, afternoon light")]
for name, much, words in L:
    for seed in (1, 2):
        t = time.time()
        im = p(words, negative_prompt=bad, num_inference_steps=6, guidance_scale=1.8, width=512, height=640, generator=torch.Generator().manual_seed(seed)).images[0]
        im.save(f"out/{name}-{seed}.png"); print("MADE", name, seed, round(time.time() - t), flush=True)
