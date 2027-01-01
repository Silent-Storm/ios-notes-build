"""يعلّم عقلًا خامًا من ملف التدريب، وينتج عقلًا واحدًا كاملًا.
البيانات: صفحات محادثات فقط. الخسارة تُحسب على كلامها هي وحدها، فلا تتعلم أن تكتب مكانه."""
import argparse, copy, gc, json, math, os, random, re, sys, time
import torch

def pages(text, me):
    """ملف التدريب إلى صفحات: كل صفحة نص مع مقاطع كلامها."""
    out = []
    for block in re.split(r"\n\s*\n", text.replace("\r", "")):
        lines = [l.strip() for l in block.split("\n") if l.strip()]
        if not lines: continue
        if lines[0].startswith("##"):  # صفحة من «مين هي»: تُقرأ كلها
            t = "\n".join(l.lstrip("# ") for l in lines) + "\n"; out.append((t, [(0, len(t), len(t))], True)); continue
        if not lines[0].startswith("#"): lines.insert(0, "#")
        p = page([l.replace("{اسمه}", "سامي") for l in lines], me)
        if p[1]: out.append((*p, lines))
    return out

def page(lines, me):
    t, spans = "", []; lines = [x for l in lines for x in l.split("\n")]
    for i, l in enumerate(lines):
        if l.startswith("#> "): # سطر وقت بتكتبه هي
            a = len(t) + 1; t += "# " + l[3:].replace("{اسمه}", "") + "\n"; nxt = lines[i + 1] if i + 1 < len(lines) else ""
            spans.append((a, len(t) + (len(me) + 1 if nxt.startswith(me + ":") else 0), len(t) - 1)); continue # وبعد الوقت بيجي كلامها، مش سكوت
        if l.startswith(me + ":"):
            a = len(t) + len(me) + 1; t += l + "\n"
            nxt = lines[i + 1] if i + 1 < len(lines) else ""   # أين تتوقف: بداية السطر التالي من كلامها أيضًا
            spans.append((a, len(t) + (1 if nxt.startswith("#") else nxt.find(":") + 1 if nxt else 0), len(t) - 1))
        else: t += l + "\n"
    return t, spans, False

# الأعصاب: أسطر قصيرة بتوقف مع المحادثة (مين هي، مين هو، الوقت). هون كلها مخترعة وبتتغير كل دورة،
# فالعقل بيتعلم يقرأها، وما بيحفظ ولا معلومة حقيقية. «{اسمه}» بالكتب بينحط مكانها اسم مخترع، نفسه بالعصب.
NAMES = "سامي رامي خالد يزن عمر باسل طارق نادر وسيم أنس فادي زيد مراد هشام إياد كريم ليث تامر عادل رائد منير سعيد جمال ماهر".split()
TOWNS = "حيفا الناصرة رام الله نابلس يافا عكا الخليل جنين بيت لحم طولكرم القدس غزة أريحا الطيبة".replace("رام الله", "رام_الله").replace("بيت لحم", "بيت_لحم").split()
JOBS = "نجار|بمخبز|سواق باص|معلم مدرسة|بكراج|بصيدلية|مصور|كهربجي|بمطبعة|محاسب|مزارع|بمحل تلفونات".split("|"); HERS = "بتشتغل بمكتبة|بتدرس رسم|بتشتغل بعيادة|بتخيّط|بتشتغل بمحل حلويات|بتعلّم أطفال|بتشتغل بالبيت عالكمبيوتر".split("|")
LIKES = "السمك|الشاي بنعنع|كرة القدم|المشي|الكنافة|القطط|البحر|أفلام قديمة|الفلافل|السباحة|الزراعة|المطر".split("|"); MONTHS = "كانون الثاني|شباط|آذار|نيسان|أيار|حزيران|تموز|آب|أيلول|تشرين الأول|تشرين الثاني|كانون الأول".split("|")
DAYS = ["الأحد", "الاثنين", "الثلاثاء", "الأربعاء", "الخميس", "الجمعة", "السبت"]; HOURS = ["اثنعش", "وحدة", "ثنتين", "ثلاثة", "أربعة", "خمسة", "ستة", "سبعة", "ثمانية", "تسعة", "عشرة", "إحدعش"]
PARTS = {"الفجر": (5, 6), "الصبح": (7, 10), "الظهر": (11, 14), "العصر": (15, 16), "المغرب": (17, 17), "المسا": (18, 20), "الليل": (21, 23), "نص الليل": (0, 1), "آخر الليل": (2, 4)}
def smooth(t): return re.sub("[أإآ]", "ا", t).replace("ة", "ه").replace("ى", "ي").replace("ثلاثاء", "ثلاثا").replace("اربعاء", "اربعا").replace("الاثنين", "الاثنين").replace("اتنين", "اثنين")
def dress(lines, me, r):
    """محادثة وحدة مع أعصاب مخترعة. اللي بيعاكس كلام المحادثة نفسها ما بينكتب."""
    name = r.choice(NAMES); called = any("{اسمه}" in l for l in lines); lines = [l.replace("{اسمه}", name) for l in lines]; body = smooth(" ".join(lines)); head = smooth(lines[0]) if lines[0].startswith("#") else ""; has = lambda *w: any(x in body for x in w)
    if r.random() < 0.12 and not called: return lines
    she = [f"اسمها {me}"]; he = [f"اسمه {name}"]; t1, t2 = (r.choice(TOWNS).replace("_", " ") for _ in "12")
    if not has("عمري", "عمرك", " سنه"): she.append(f"عمرها {r.randint(22, 29)} سنة"); he.append(f"عمره {r.randint(24, 45)} سنة") if r.random() < .6 else None
    if not has("ساكن", "بيتنا ب", "ساكنه"): she.append("ساكنة ب" + t1); he.append("ساكن ب" + t2)
    if not has("شغل", "دوام", "بشتغل"): he.append("بيشتغل " + r.choice(JOBS)); she.append(r.choice(HERS))
    she += ["بتحب " + x for x in r.sample(LIKES, r.randint(0, 2))]; he += ["بيحب " + x for x in r.sample(LIKES, r.randint(0, 2))]; r.shuffle(he) if r.random() < .3 else None
    who = ["# هي: " + ". ".join(she) + ".", "# هو: " + ". ".join(he) + "."]
    if r.random() < .5: who.append("# بيناتهم: " + r.choice(["مع بعض من سنة", "مع بعض من الصيف", "بيحكوا كل يوم", "تعرفوا على بعض من شهرين"]) + ".")
    day = next((i for i, d in enumerate(DAYS) if smooth(d) in head), None); said = [(i, d) for i, d in enumerate(DAYS) if smooth(d) in body.replace(head, "", 1)]; known = day is not None
    for i, d in said:
        want = (i - 1) % 7 if "بكرا " + smooth(d) in body or "بكره " + smooth(d) in body else i if "اليوم " + smooth(d) in body else (i + 1) % 7 if "مبارح " + smooth(d) in body else None
        if want is not None and not known: day, known = want, True
    sure = known or not said; day = r.randrange(7) if day is None else day
    part = next((p for p in ("نص الليل", "آخر الليل", *PARTS) if smooth(p) in head), None) or next((p for p in PARTS if smooth(p) in body), None) or r.choice(list(PARTS)); a, b = PARTS[part]; h = r.randint(a, b)
    now = [f"هسا {DAYS[day]} {part}، {r.randint(1, 28)} {r.choice(MONTHS)} {r.randint(2026, 2031)}" + ("" if has("الساعه", "ساعه") else f"، الساعة {HOURS[h % 12]}" + r.choice(["", " وربع", " ونص", " وعشرة", ""])), f"مبارح {DAYS[day - 1]} وبكرا {DAYS[(day + 1) % 7]}"] if sure else []
    if now and not has("شتا", "مطر", "شمس", "برد", "شوب", "ثلج", "الجو", "الطقس") and r.random() < .6: now.append(f"الجو عنده ب{t2} {r.choice(['صافي', 'غيوم', 'شتا', 'شمس', 'هوا'])} {r.randint(5, 34)} درجة")
    now = ["# " + ". ".join(now) + "."] if now else []
    if r.random() < .35: who = [] # مش كل صفحة فيها كل الأعصاب: اللي دايمًا قدامها وما إله علاقة بالحكي بتتعلم تتجاهله
    if r.random() < .35: now = []
    first = lines[:1] if lines[0].startswith("#") else []; rest = lines[len(first):]; his = [i for i, l in enumerate(rest) if l.startswith("هو:") and (i == 0 or not rest[i - 1].startswith("هو:"))]
    # من كتبه هو: سؤاله وجوابها القصير بينحطوا بسطر «بتعرف» قبل السؤال، فبتتعلم إن الجواب المكتوب بالعصب هو اللي بينحكى
    for i in [i for i in his if i + 1 < len(rest) and rest[i + 1].startswith(me + ":") and re.search("شو|وين|مين|كم|قديش|ايمت|إيمت|كيف|ليش|؟", rest[i])]:
        q, x = rest[i][3:].strip(), re.sub(r"\([^)]*\)", "", rest[i + 1][len(me) + 1:]).strip()
        if 0 < len(x.split()) <= 6 and r.random() < .75: rest[i] = f"# بتعرف: «{q}» {x.rstrip('.؟!')}.\n" + rest[i]
    if not his: return first + who + now + rest
    k = r.choice(his)
    return first + rest[:k] + who + now + rest[k:] if k > 6 else first + who + rest[:k] + now + rest[k:]

# التوقع: لما هو ساكت، هي بتقرر لحالها إيمتى تكتب وشو. الوقت بيجي من عناوين كتبه هو («بعد ساعتين هو ما رد»)، وهون بيصير سطر بتكتبه هي.
SPAN = r"(?:نص ساعة|ربع ساعة|ثلث ساعة|ساعتين(?: ونص)?|ساعة(?: ونص| وربع)?|يومين|يوم|شوي|دقيقتين|[^\s]+ (?:دقايق|دقيقة|ساعات|أيام))"
def moment(head):
    t = re.sub(r"\[.*?\]", "", head.lstrip("# ")).strip(); m = re.search(r"بعد " + SPAN, t)
    if m: return m.group(0)
    m = re.search(r"(?:صارله|من|إله|اله) (" + SPAN + ")", t)
    if m and re.search("ساكت|ما رد|غايب|ما كتب|مختفي|ما حكى", t): return "بعد " + m.group(1)
    return next((p for p in ("نص الليل", "آخر الليل", "الفجر", "الصبح", "الظهر", "العصر", "المغرب", "المسا", "الليل") if t.startswith(p)), None)
def opens(lines, me):
    """محادثة هي اللي بلّشتها: وقتها، وسطورها لحد ما هو يرد."""
    if not lines[0].startswith("#") or "بتتذكر" in lines[0]: return None
    t = moment(lines[0]); own = []
    for l in lines[1:]:
        if l.startswith(me + ":"): own.append(l)
        elif l.startswith("هو:"): break
    return (t, own) if t and own and not any(l.startswith("هو:") for l in lines[1:2]) else None
def expects(talks, me, r):
    first = [x for x in (opens(list(p[3]), me) for p in talks) if x]; base = [p for p in talks if len(p[3]) < 24 and p[3][-1].startswith(me + ":")]
    if len(first) < 3 or not base: return []
    out = []
    for t, own in first * max(1, min(3, len(talks) // (4 * len(first)))): # إذا قليلة بكتبه، كل وحدة بتتكرر بعد محادثات مختلفة
        ls = dress(list(r.choice(base)[3]), me, r); ls.append("#> " + t + "."); ls += own
        if r.random() < .5:
            t2, own2 = r.choice(first)
            if own2 != own: ls.append("#> " + (t2 if t2.startswith("بعد") else "بعد يوم") + "."); ls += own2
        out.append(page(ls + ["هو: طيب"], me))
    return [(*p, None) for p in out]

def encode(tok, p, limit):
    """أرقام الصفحة، أي منها كلامها، ووزن كل رقم: لحظة السكوت أثقل، حتى تتعلم متى يأتي دوره."""
    text, spans = p[:2]
    e = tok(text, add_special_tokens=False, return_offsets_mapping=True)
    ids = [tok.bos_token_id] + e["input_ids"]; lab = [-100]; w = [0.0]
    for (a, b), i in zip(e["offset_mapping"], e["input_ids"]):
        in_ = next((z for x, y, z in spans if x <= a < y), None) if b > a else None
        lab.append(-100 if in_ is None else i); w.append(0.0 if in_ is None else 2.0 if a >= in_ else 1.0)
    if lab[-1] != -100: ids.append(tok.eos_token_id); lab.append(tok.eos_token_id); w.append(2.0)
    return ids[:limit], lab[:limit], w[:limit]

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--data", required=True); ap.add_argument("--config", required=True); ap.add_argument("--model", required=True)
    ap.add_argument("--out", required=True); ap.add_argument("--report", required=True); ap.add_argument("--minutes", type=float, default=600)
    a = ap.parse_args()
    from transformers import AutoModelForCausalLM, AutoTokenizer
    from peft import LoraConfig, get_peft_model
    from peft.utils import get_peft_model_state_dict, set_peft_model_state_dict
    cfg = json.load(open(a.config, encoding="utf-8")); me = cfg["name"]; start = time.time(); random.seed(7); torch.manual_seed(7)
    tok = AutoTokenizer.from_pretrained(a.model)
    data = pages(open(a.data, encoding="utf-8").read(), me); limit = 1024
    talks = [p for p in data if not p[2]]; life = [p for p in data if p[2]]; random.shuffle(talks)
    n = 0 if len(talks) < 12 else max(2, round(len(talks) * 0.08)); held, talks = talks[:n], talks[n:]
    long_ = sum(len(tok(p[0])["input_ids"]) > limit for p in talks)
    fate = random.Random(5); worn = lambda p: p if p[2] else page(dress(list(p[3]), me, fate), me)
    draw = lambda: [encode(tok, worn(p), limit) for p in talks + life] + [encode(tok, p, limit) for p in expects(talks, me, fate)]
    train = draw(); test = [encode(tok, worn(p), limit) for p in held]
    print(f"محادثات للتدريب {len(talks)}، للامتحان {len(held)}، صفحات عن حياتها {len(life)}، أطول من اللازم {long_}", flush=True)
    cuda = torch.cuda.is_available(); dev = "cuda:0" if cuda else "cpu"
    def load(dtype, where): return AutoModelForCausalLM.from_pretrained(a.model, dtype=dtype, device_map=where, low_cpu_mem_usage=True)
    half = torch.bfloat16; model = load(half, {"": dev})
    if cuda: # كرت T4 بيعمل هالنوع من الأرقام بالمحاكاة. إذا رفض، بينقسم العقل على الكرتين بأرقام كاملة
        try:
            with torch.no_grad(): good = torch.isfinite(model(input_ids=torch.tensor([train[0][0][:64]], device=dev)).logits.float()).all().item()
        except Exception as e: print("تجربة:", e, flush=True); good = False
        if not good:
            del model; gc.collect(); torch.cuda.empty_cache(); half = torch.float32; model = load(half, "auto"); print("أرقام كاملة على", torch.cuda.device_count(), "كروت", flush=True)
    print(type(model).__name__, dev, half, f"{sum(p.numel() for p in model.parameters()) / 1e9:.2f}B", flush=True)
    names = [k for k, m in model.named_modules() if isinstance(m, torch.nn.Linear) and re.search(r"\.layers\.\d+\.(self_attn\.[qkvo]_proj|mlp\.(gate|up|down)_proj)$", k) and not re.search(r"vision|audio", k)]
    assert names, "ما لقيت طبقات العقل"
    def talk(m, history):
        ids = torch.tensor([[tok.bos_token_id] + tok(history + me + ":", add_special_tokens=False)["input_ids"]], device=dev)
        with torch.no_grad(): g = m.generate(ids, attention_mask=torch.ones_like(ids), max_new_tokens=48, do_sample=True, temperature=0.7, top_p=0.9, top_k=40, pad_token_id=tok.pad_token_id or 0)
        t = tok.decode(g[0, ids.shape[1]:], skip_special_tokens=True); parts = []
        for k, l in enumerate(t.split("\n")):
            l = l.strip()
            if k and l.startswith(me + ":"): l = l[len(me) + 1:].strip()
            elif k: break
            if l: parts.append(l)
        return parts
    def exam(m):
        m.eval(); m.config.use_cache = True; rows = []; torch.manual_seed(11)
        for line in cfg.get("exam", []):
            h, seen = f"# {cfg.get('when', 'الأربعاء المسا')}.\n", []
            for said in line if isinstance(line, list) else [line]:
                h += f"هو: {said}\n"; r = talk(m, h); seen.append((said, r)); h += "".join(f"{me}: {x}\n" for x in r)
            rows.append(seen)
        return rows
    before = exam(model)
    for p in model.parameters(): p.requires_grad_(False)
    model = get_peft_model(model, LoraConfig(r=16, lora_alpha=32, lora_dropout=0.05, target_modules=names, task_type="CAUSAL_LM"))
    for p in model.parameters():
        if p.requires_grad: p.data = p.data.float()
    model.enable_input_require_grads(); model.gradient_checkpointing_enable(gradient_checkpointing_kwargs={"use_reentrant": False}); model.config.use_cache = False
    weights = [p for p in model.parameters() if p.requires_grad]; opt = torch.optim.AdamW(weights, lr=0, weight_decay=0.01)
    def loss_of(x):
        ids, lab, w = (torch.tensor(v, device=dev) for v in x); at = (lab[1:] != -100).nonzero().squeeze(-1)
        with torch.autocast(dev.split(":")[0], dtype=torch.bfloat16, enabled=half == torch.bfloat16): o = model(input_ids=ids[None], attention_mask=torch.ones_like(ids)[None], logits_to_keep=at).logits[0]
        return torch.nn.functional.cross_entropy(o.float(), lab[1:][at].to(o.device), reduction="none").mul(w[1:][at].to(o.device)).sum(), w[1:][at].sum().item()
    def check():
        if not test: return None
        model.eval(); s = n_ = 0
        with torch.no_grad():
            for x in test: l, k = loss_of(x); s += l.item(); n_ += k
        return s / n_
    best = keep = None; bad = 0
    def hold(e): # النسخة الأحسن بتنحفظ، حتى لو كانت بنص دورة
        nonlocal best, keep, bad
        if e is None or best is None or e < best - 0.002: best, bad, keep = e, 0, {k: v.detach().cpu().clone() for k, v in get_peft_model_state_dict(model).items()}
        else: bad += 1
    group = 4 if len(train) > 30 else 2; epochs = int(cfg.get("epochs", 0)) or (6 if len(train) < 150 else 5 if len(train) < 400 else 4); steps = math.ceil(len(train) / group) * epochs; lr = float(cfg.get("lr", 1.5e-4))
    best, log, step = check(), [], 0; log.append((0, None, best)); print("قبل التدريب:", best, flush=True); stop = False
    for ep in range(epochs):
        train = draw() if ep else train # كل دورة بأعصاب غير
        order = list(range(len(train))); random.shuffle(order); model.train(); seen = tot = 0
        for i in range(0, len(order), group):
            part = [train[j] for j in order[i:i + group]]; k = sum(sum(x[2][1:]) for x in part) or 1
            for x in part: l, m_ = loss_of(x); (l / k).backward(); tot += l.item(); seen += m_
            step += 1; now = lr * min(1, step / max(1, steps * 0.06)) * (0.1 + 0.9 * 0.5 * (1 + math.cos(math.pi * min(1, step / steps))))
            for g in opt.param_groups: g["lr"] = now
            torch.nn.utils.clip_grad_norm_(weights, 1.0); opt.step(); opt.zero_grad(set_to_none=True)
            if (time.time() - start) / 60 > a.minutes: stop = True; break
            if test and i + group < len(order) and i // group == len(order) // group // 2: half = check(); model.train(); print(f"  نص دورة: امتحان {half:.3f}", flush=True); hold(half)
        e = check(); log.append((ep + 1, tot / max(1, seen), e)); print(f"دورة {ep + 1}/{epochs}: تعلّم {tot / max(1, seen):.3f}، امتحان {e if e is None else round(e, 3)}، دقايق {(time.time() - start) / 60:.0f}", flush=True)
        if not math.isfinite(tot): sys.exit("التدريب خرب: أرقام غير صحيحة. ما في عقل جديد.")
        hold(e)
        if stop or bad >= 3: break
    if keep is None: sys.exit("ما تحسّن العقل بهالكتب. ما في عقل جديد، واللي عندك بيضل.")
    set_peft_model_state_dict(model, keep); model.gradient_checkpointing_disable(); after = exam(model)
    model = model.merge_and_unload(); model = model.to(torch.bfloat16) if half == torch.float32 else model; model.save_pretrained(a.out, safe_serialization=True, max_shard_size="4GB"); tok.save_pretrained(a.out)
    with open(a.report, "w", encoding="utf-8") as f:
        f.write(f"عقل رقم {cfg.get('number', '?')}\nمحادثات التدريب: {len(talks)} | امتحان: {len(held)} | صفحات حياتها: {len(life)}\nوقت التدريب: {(time.time() - start) / 60:.0f} دقيقة على {torch.cuda.get_device_name(0) if cuda else 'معالج عادي'}\n")
        if long_: f.write(f"انتبه: {long_} محادثة طويلة جدًا، وانقصّ آخرها.\n")
        f.write("\nالدورة | خطأ التعلّم | خطأ الامتحان (أقل = أحسن)\n" + "".join(f"{e} | {'-' if t is None else f'{t:.3f}'} | {'-' if v is None else f'{v:.3f}'}\n" for e, t, v in log))
        f.write("\nنفس الأسئلة، قبل وبعد:\n")
        for x, y in zip(before, after):
            for (q, r0), (_, r1) in zip(x, y): f.write(f"\nهو: {q}\n  قبل: {' / '.join(r0) or '(ولا إشي)'}\n  بعد: {' / '.join(r1) or '(ولا إشي)'}\n")
    print(open(a.report, encoding="utf-8").read())

if __name__ == "__main__": main()
