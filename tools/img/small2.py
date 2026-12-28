import re, sys
s = open("tools/img/small.py").read()
i = s.index('draw("dit.gguf", "Smartphone portrait'); j = s.index("S = [("); k = s.index("for name, words in S:"); m = s.index("from insightface")
body = '''
import sys
W = [(n, f) for n, f in (("ternary", "t.gguf"), ("onebit", "b.gguf")) if os.path.exists(f) and os.path.getsize(f) > 5e8]
if "coffee" in names or not names:
  for who, f in W: draw(f, "Candid smartphone photo, a cup of coffee spilled on a wooden table next to a phone and keys, morning light", f"out/coffee-{who}.png", 5)
def clean(p): # broken weights give a fine grain all over the picture
    v = cv2.imread(p); return v is not None and np.abs(np.diff(v.astype(float), axis=1)).mean() < 22
good = W if S and names else [(w, f) for w, f in W if clean(f"out/coffee-{w}.png")]; print("GOOD", good, flush=True)
for name, words in S:
    p = f"Candid everyday smartphone photo. The same woman with exactly the same face, eyes, nose, lips and hair. She is {words}. Fully dressed, realistic skin, natural hands"
    for who, f in good: draw(f, p, f"out/{name}-{who}.png", 300, "out/face.png")
'''
tail = s[m:].replace('("big", "small")', '("ternary", "onebit")')
names = [x for x in sys.argv[1:] if x]
exec(s[:i] + s[j:k] + ("S = [x for x in S if x[0] in names]\n" if names else "") + body + tail)
