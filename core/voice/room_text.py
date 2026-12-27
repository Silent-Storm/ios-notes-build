"""Turns one message into phoneme ids with the voice's own, unchanged front end (tiny_voca).

Runs inside the app. The vowel marks come from outside: when a phrase has none yet, the answer lists it under "need".
One function, JSON in and JSON out: {"text": ..., "marks": {phrase: marked phrase}} -> {"need": [...]} or {"say": [[ids, stress], ...]}
"""
import json, re, sys, types


class _Anything(types.ModuleType):
    """Stands in for packages that only the parts we do not use need (numpy, onnxruntime, eSpeak for French)."""
    def __getattr__(self, name):
        if name.startswith("__"):
            raise AttributeError(name)
        return object


for _m in ("numpy", "onnxruntime", "espeakng_loader", "ctypes"):
    try:
        if _m != "ctypes":
            raise ImportError
        __import__(_m)
    except Exception:
        sys.modules[_m] = _Anything(_m)

import tiny_voca.text as T
import tiny_voca_neural_onnx as V


class _Need(Exception):
    pass


_marks = {}


def _marked(phrases):
    missing = [p for p in phrases if p.strip() and p not in _marks]
    if missing:
        raise _Need(missing)
    return [_marks[p] if p.strip() else "" for p in phrases]


T._diacritized = _marked

# Only Arabic is spoken: Latin words would need the English and French parts, which are not on the phone.
_LATIN = re.compile(r"[A-Za-z\u00c0-\u024f]+")
_ODD = re.compile(r"[^\u0600-\u06ff0-9\s.,!?;:\u2026()\-/%]")


def _clean(text):
    text = _ODD.sub(" ", _LATIN.sub(" ", text))
    text = re.sub("[\u0647\u062e]{4,}", "\u0647\u0647\u0647", text)            # a long laugh stays short
    text = re.sub(r"([\u0621-\u064a])\1{2,}", r"\1", text)      # stretched letters are read once
    return re.sub(r"\s+", " ", text).strip()


def run(request):
    try:
        q = json.loads(request)
        _marks.update(q.get("marks", {}))
        text = _clean(q["text"])
        say, need, limit = [], [], q.get("max_tokens", 512) - 12

        def read(piece):
            try:
                p = T.phonemize(piece)
            except _Need as n:
                need.extend(n.args[0])
                return
            except T.NothingToPronounce:
                return
            if len(p) <= limit:
                say.append([list(p.ids), list(p.stress)])
                return
            for part in V.shorter(piece):
                read(part)

        for s in V.sentences(V.finished(text)) if text else []:
            read(s)
        if len(_marks) > 500:
            _marks.clear()
        return json.dumps({"need": sorted(set(need))} if need else {"say": say})
    except Exception as e:
        return json.dumps({"error": type(e).__name__ + ": " + str(e)})
