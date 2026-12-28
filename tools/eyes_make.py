import glob, sys
from PIL import Image, ImageDraw, ImageFont, ImageFilter
def font(n): return ImageFont.truetype(glob.glob("/usr/share/fonts/**/DejaVuSans-Bold.ttf", recursive=True)[0], n)
out = []
def keep(name, im):
    im = im.convert("RGB"); im.thumbnail((896, 896)); open(name + ".rgb", "wb").write(im.tobytes()); out.append(f"{name}:{im.width}:{im.height}:{name}.rgb")
b = Image.new("RGB", (900, 700), (120, 120, 125)); d = ImageDraw.Draw(b); d.rectangle((120, 120, 780, 600), fill=(190, 145, 95), outline=(110, 80, 45), width=6); d.rectangle((120, 330, 780, 370), fill=(215, 190, 140)); d.rectangle((230, 420, 670, 560), fill="white"); d.text((250, 430), "FRAGILE", font=font(64), fill=(190, 20, 20)); d.text((250, 505), "QTY 24  LOT 7731", font=font(36), fill="black"); keep("box", b)
r = Image.new("RGB", (600, 800), "white"); d = ImageDraw.Draw(r)
for i, t in enumerate(["SUPERMARKET", "", "Milk 3%        6.90", "Bread          7.50", "Eggs x12      13.20", "", "TOTAL         27.60", "28/12/2026  18:42"]): d.text((40, 40 + i * 80), t, font=font(40), fill="black")
keep("receipt", r)
for f in sys.argv[1:]: keep(f.split("/")[-1].split(".")[0], Image.open(f).convert("RGB").crop((0, 0, 512, 640)))
print(" ".join(out))
