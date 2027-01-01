"""The guide with its pictures inside one file. usage: make-guide.py <program pictures> <phone pictures>"""
import base64, io, sys
from PIL import Image
P, S = sys.argv[1:3]
def pic(path, w, alt):
    i = Image.open(path).convert("RGB"); i.thumbnail((w, 9999)); b = io.BytesIO(); i.save(b, "JPEG", quality=82)
    return f'<img alt="{alt}" src="data:image/jpeg;base64,{base64.b64encode(b.getvalue()).decode()}">'
t = open("docs/guide.src.html", encoding="utf-8").read()
for k in ("books", "book", "train", "album", "studio", "words", "prompt", "month", "nerve", "design"): t = t.replace("{{%s}}" % k, pic(f"{P}/{k}.png", 1100, k))
t = t.replace("{{app}}", '<div class="two">' + "".join(pic(f"{S}/screen-{n}.png", 420, n) for n in ("chat", "her", "me", "house", "settings", "help")) + "</div>")
open("docs/guide.html", "w", encoding="utf-8").write(t); print(len(t))
