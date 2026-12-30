# Ordinary free pictures, found on Wikimedia Commons. usage: photos.py out name=words|File:title ...
import json, sys, time, urllib.parse, urllib.request, os, io
from PIL import Image, ImageDraw
def get(u):
    for k in range(8):
        try: return urllib.request.urlopen(urllib.request.Request(u, headers={"User-Agent": "picture-exam/1.0 (test of an on-device model)"}), timeout=60).read()
        except Exception as e: print("again", e, file=sys.stderr); time.sleep(12 * (k + 1))
    return None
out = sys.argv[1]; os.makedirs(out, exist_ok=True); tiles = []
for a in sys.argv[2:]:
    name, q = a.split("=", 1); p = {"action": "query", "format": "json", "prop": "imageinfo", "iiprop": "url|mime", "iiurlwidth": "960"}
    p |= {"titles": q} if q.startswith("File:") else {"generator": "search", "gsrsearch": q + " filetype:bitmap", "gsrnamespace": "6", "gsrlimit": "3"}
    k = 0
    for w in range(4):
        r = json.loads(get("https://commons.wikimedia.org/w/api.php?" + urllib.parse.urlencode(p)) or "{}")
        if r.get("query"): break
        print(name, str(r)[:200], file=sys.stderr); time.sleep(20)
    for x in sorted(r.get("query", {}).get("pages", {}).values(), key=lambda x: x.get("index", 0)):
        i = (x.get("imageinfo") or [{}])[0]; b = get(i.get("thumburl") or i["url"]) if i.get("mime") in ("image/jpeg", "image/png") else None
        if not b: continue
        k += 1; n = name if q.startswith("File:") else f"{name}-{k}"; im = Image.open(io.BytesIO(b)).convert("RGB"); im.thumbnail((896, 896)); im.save(f"{out}/{n}.jpg", quality=90); open(f"{out}/{n}.rgb", "wb").write(im.tobytes()); print(f"{n}:{im.width}:{im.height}:{out}/{n}.rgb"); print(n, x["title"], file=sys.stderr)
        t = Image.new("RGB", (260, 230), "white"); c = im.copy(); c.thumbnail((250, 200)); t.paste(c, (5, 5)); ImageDraw.Draw(t).text((5, 212), n, fill="black"); tiles.append(t); time.sleep(4)
s = Image.new("RGB", (260 * 6, 230 * ((len(tiles) + 5) // 6)), "white")
for i, t in enumerate(tiles): s.paste(t, (260 * (i % 6), 230 * (i // 6)))
s.save(f"{out}/sheet.jpg", quality=80)
