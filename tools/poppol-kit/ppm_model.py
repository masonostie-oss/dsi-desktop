# SPDX-License-Identifier: MIT
# PopPol model: the ternary transformer, the word tokenizer, the quick.ppm
# exporter and an integer simulator that does exactly the sums the DSi does.
# Shared by train.py and gates.py. Don't change the shape or the maths here
# unless the DSi engine (ppm.arm.c) changes the same way.

import math, re, struct
import numpy as np
import torch
import torch.nn as nn
import torch.nn.functional as F

D, L, FF, CTX, DH = 192, 3, 768, 128, 32   # QUICK shape; the DSi reads it from the file
G = 5                          # weights per byte (base 3), lut5 packing
MAXV = 2048                    # the DSi engine's word limit (keep to ~1024)
SPECIALS = ["<pad>", "<q>", "<a>", "<end>", "<unk>"]
PAD, QTOK, ATOK, END, UNK = range(5)
# The DSi turns these words in a question into {app} (ppm_encode_question).
SLOT_APPS = ["notebook", "drives", "arcade", "settings", "listen", "paint",
             "calculator", "utilities", "notes"]

TOK_RE = re.compile(r"\{[a-z]+\}|[A-Za-z0-9'/+\-]+(?:\.[A-Za-z]+)*|\.[a-z]+|[.,!?:]")
APP_RE = re.compile(r"\b(" + "|".join(SLOT_APPS) + r")\b")


def tok_answer(s):
    return TOK_RE.findall(s)


def tok_question(s):
    """What the DSi does to a question: lower case, app names -> {app}."""
    return TOK_RE.findall(APP_RE.sub("{app}", s.lower()))


class Vocab:
    def __init__(self, words):
        self.words = list(words)
        self.idx = {w: i for i, w in enumerate(self.words)}

    @staticmethod
    def build(pairs, extra=()):
        ws = set(extra)
        for q, a in pairs:
            ws.update(tok_question(q))
            ws.update(tok_answer(a))
        ws -= set(SPECIALS)
        words = SPECIALS + sorted(ws)
        while len(words) % 4:
            words.append("<pad%d>" % len(words))
        return Vocab(words)

    @staticmethod
    def load(path):
        return Vocab(open(path, encoding="utf-8").read().split("\n")[:-1])

    def save(self, path):
        with open(path, "w", encoding="utf-8") as f:
            f.write("".join(w + "\n" for w in self.words))

    def __len__(self):
        return len(self.words)

    def encode(self, q, a=None):
        ids = [QTOK] + [self.idx.get(w, UNK) for w in tok_question(q)] + [ATOK]
        if a is not None:
            ids += [self.idx.get(w, UNK) for w in tok_answer(a)] + [END]
        return ids

    def detok(self, ids):
        out = ""
        for i in ids:
            w = self.words[i]
            out += w if (w in ".,!?:" or not out) else " " + w
        return out


# ---------------------------------------------------------------- model
def ste(x, xq):
    return x + (xq - x).detach()


def act_q(x):          # int8 absmax per vector, fake-quantized
    s = x.abs().amax(-1, keepdim=True).clamp(min=1e-5) / 127
    return ste(x, (x / s).round().clamp(-127, 127) * s)


def w_tern(w):
    s = w.abs().mean().clamp(min=1e-5)
    return ste(w, (w / s).round().clamp(-1, 1) * s)


def rms(x):
    return x / torch.sqrt((x * x).mean(-1, keepdim=True) + 1e-6)


class BitLinear(nn.Linear):
    def __init__(self, i, o):
        super().__init__(i, o, bias=False)
        nn.init.normal_(self.weight, std=0.02)

    def forward(self, x):
        return F.linear(act_q(x), w_tern(self.weight))


class Model(nn.Module):
    def __init__(self, V):
        super().__init__()
        self.V = V
        self.emb = nn.Parameter(torch.randn(V, D) * 0.5)
        self.pos = nn.Parameter(torch.randn(CTX, D) * 0.1)
        self.qkv = nn.ModuleList([BitLinear(D, 3 * D) for _ in range(L)])
        self.o = nn.ModuleList([BitLinear(D, D) for _ in range(L)])
        self.up = nn.ModuleList([BitLinear(D, FF) for _ in range(L)])
        self.down = nn.ModuleList([BitLinear(FF, D) for _ in range(L)])
        self.head = BitLinear(D, V)

    def emb_q(self, p):
        s = p.abs().max().clamp(min=1e-5) / 127
        return ste(p, (p / s).round().clamp(-127, 127) * s)

    def forward(self, ids):
        B, T = ids.shape
        x = self.emb_q(self.emb)[ids] + self.emb_q(self.pos)[:T]
        mask = torch.triu(torch.ones(T, T, dtype=torch.bool, device=ids.device), 1)
        H = D // DH
        for l in range(L):
            qkv = self.qkv[l](rms(x))
            q, k, v = qkv.split(D, -1)
            q, k, v = [act_q(t.view(B, T, H, DH)).transpose(1, 2) for t in (q, k, v)]
            att = (q @ k.transpose(-1, -2)) / math.sqrt(DH)
            att = att.masked_fill(mask, -1e9).softmax(-1)
            y = (att @ v).transpose(1, 2).reshape(B, T, D)
            x = x + self.o[l](y)
            x = x + self.down[l](F.relu(self.up[l](rms(x))))
        return self.head(rms(x))


# ---------------------------------------------------------------- export
def tern_np(w):
    s = float(np.abs(w).mean())
    t = np.clip(np.round(w / s), -1, 1).astype(np.int8)
    return t, s


def pack_lut5(t):              # t: (out, in) in {-1,0,1}
    out, inn = t.shape
    ng = (inn + G - 1) // G
    dig = np.where(t == 1, 1, np.where(t == -1, 2, 0)).astype(np.int32)
    padded = np.zeros((out, ng * G), np.int32)
    padded[:, :inn] = dig
    b = np.zeros((ng, out), np.int32)
    p = 1
    for j in range(G):
        b += padded[:, j::G].T * p
        p *= 3
    return b.astype(np.uint8).tobytes()


def q16(x):
    return int(round(x * 65536))


def export(m, vocab, path):
    V = len(vocab)
    sd = {k: v.detach().cpu().numpy().astype(np.float64) for k, v in m.state_dict().items()}
    mats = []
    tern = {}
    for l in range(L):
        for name in ("qkv", "o", "up", "down"):
            mats.append(f"{name}.{l}.weight")
    mats.append("head.weight")
    blob = bytearray()

    def emb_part(key):
        w = sd[key]
        s = float(np.abs(w).max()) / 127
        q = np.clip(np.round(w / s), -127, 127).astype(np.int8)
        return q, s

    eq, es = emb_part("emb")
    pq, ps = emb_part("pos")
    blob += struct.pack("<ii", q16(es), q16(ps))
    blob += eq.tobytes() + pq.tobytes()
    for k in mats:
        t, s = tern_np(sd[k])
        tern[k] = (t, s)
        blob += struct.pack("<i", q16(s)) + pack_lut5(t)
    words = "".join(w + "\0" for w in vocab.words).encode()
    while len(words) % 4:
        words += b"\0"
    blob += words
    csum = sum(blob) & 0xFFFFFFFF
    hdr = struct.pack("<4s9I", b"PPM1", 1, D, L, FF, V, CTX, DH, len(blob), csum)
    with open(path, "wb") as f:
        f.write(hdr + bytes(blob))
    return dict(eq=eq, es=q16(es), pq=pq, ps=q16(ps),
                mats={k: (tern[k][0], q16(tern[k][1])) for k in mats})


# ---------------------------------------------------------------- integer simulator
EXPTAB = [int(round(65536 * math.exp(-i / 32))) for i in range(1024)]
K_ATT = int(round(2 ** 20 * 256 / (127 * 127 * math.sqrt(DH))))


def tdiv(a, b):                 # C integer division (truncates toward zero)
    q = abs(a) // abs(b)
    return q if (a >= 0) == (b > 0) else -q


def isqrt(n):
    return math.isqrt(n)


def quant_in(x, use_norm):
    """x: list of Q10 ints. Returns int8 list, mx, r (Q10 norm divisor)."""
    mx = max(abs(v) for v in x) or 1
    r = 1024
    if use_norm:
        ss = sum(v * v for v in x)
        r = isqrt(ss // len(x)) or 1
    hq = [tdiv(v * 127 + (mx // 2 if v >= 0 else -(mx // 2)), mx) for v in x]
    return hq, mx, r


def mv(t, hq):
    return (t.astype(np.int64) @ np.array(hq, np.int64)).tolist()


def scale_out(acc, ws, mx, r):
    Fq = (ws * mx * 1024) // (127 * r)
    return [(a * Fq) >> 16 for a in acc]


def quant_vec(x):              # per head vector, for q k v
    mx = max(abs(v) for v in x) or 1
    return [tdiv(v * 127 + (mx // 2 if v >= 0 else -(mx // 2)), mx) for v in x], mx


class IntSim:
    def __init__(self, ex, vocab):
        self.ex = ex
        self.vocab = vocab
        self.reset()

    def reset(self):
        self.kc = [[] for _ in range(L)]
        self.vc = [[] for _ in range(L)]

    def step(self, tok, pos, want_logits=True):
        ex = self.ex
        x = [(int(ex["eq"][tok][i]) * ex["es"] + int(ex["pq"][pos][i]) * ex["ps"]) >> 6
             for i in range(D)]
        H = D // DH
        for l in range(L):
            t, ws = ex["mats"][f"qkv.{l}.weight"]
            hq, mx, r = quant_in(x, True)
            qkv = scale_out(mv(t, hq), ws, mx, r)
            att = [0] * D
            ks, vs = [], []
            for h in range(H):
                qq, qmx = quant_vec(qkv[h * DH:(h + 1) * DH])
                kq, kmx = quant_vec(qkv[D + h * DH:D + (h + 1) * DH])
                vq, vmx = quant_vec(qkv[2 * D + h * DH:2 * D + (h + 1) * DH])
                ks.append((kq, kmx))
                vs.append((vq, vmx))
            self.kc[l].append(ks)
            self.vc[l].append(vs)
            for h in range(H):
                qq, qmx = quant_vec(qkv[h * DH:(h + 1) * DH])
                S = []
                for tt in range(pos + 1):
                    kq, kmx = self.kc[l][tt][h]
                    dot = sum(a * b for a, b in zip(qq, kq))
                    tq = (dot * qmx) >> 10
                    S.append((((tq * kmx) >> 10) * K_ATT) >> 20)
                m_ = max(S)
                e = [EXPTAB[min((m_ - s) >> 3, 1023)] for s in S]
                tot = sum(e)
                for j in range(DH):
                    acc = sum(e[tt] * self.vc[l][tt][h][0][j] * self.vc[l][tt][h][1]
                              for tt in range(pos + 1))
                    att[h * DH + j] = tdiv(acc, 127 * tot)
            t, ws = ex["mats"][f"o.{l}.weight"]
            hq, mx, r = quant_in(att, False)
            o = scale_out(mv(t, hq), ws, mx, r)
            x = [a + b for a, b in zip(x, o)]
            t, ws = ex["mats"][f"up.{l}.weight"]
            hq, mx, r = quant_in(x, True)
            u = [max(0, v) for v in scale_out(mv(t, hq), ws, mx, r)]
            t, ws = ex["mats"][f"down.{l}.weight"]
            hq, mx, r = quant_in(u, False)
            dn = scale_out(mv(t, hq), ws, mx, r)
            x = [a + b for a, b in zip(x, dn)]
        if not want_logits:
            return None
        t, ws = ex["mats"]["head.weight"]
        hq, mx, r = quant_in(x, True)
        acc = mv(t, hq)
        best = -1
        for i in range(len(self.vocab)):
            if self.vocab.words[i].startswith("<pad"):
                continue
            if best < 0 or acc[i] > acc[best]:
                best = i
        return best

    def answer(self, q, maxlen=40):
        self.reset()
        ids = self.vocab.encode(q)
        tok = None
        for p, t in enumerate(ids):
            tok = self.step(t, p, p == len(ids) - 1)
        out = []
        p = len(ids)
        while tok != END and len(out) < maxlen and p < CTX:
            out.append(tok)
            tok = self.step(tok, p)
            p += 1
        return self.vocab.detok(out)




def _dist(a, b, cap):
    """Edit distance, giving up past cap (like the desktop's typo fixer)."""
    if abs(len(a) - len(b)) > cap:
        return cap + 1
    prev = list(range(len(b) + 1))
    for i, ca in enumerate(a, 1):
        cur = [i]
        for j, cb in enumerate(b, 1):
            cur.append(min(prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + (ca != cb)))
        if min(cur) > cap:
            return cap + 1
        prev = cur
    return prev[-1]


def fix_typos(vocab, q, qwords=None):
    """What the desktop's rules layer does before PopPol sees a question:
    an unknown word of 3+ letters becomes the closest word people ask with,
    at most 1 letter off (up to 4 letters) or 2 off (longer), like poppol.c.
    qwords: question words, most common first (data/qwords.txt)."""
    if qwords is None:
        qwords = _QW.get(id(vocab))
        if qwords is None:
            try:
                qwords = open("data/qwords.txt", encoding="utf-8").read().split()
            except OSError:
                qwords = [w for w in vocab.words if w.isalpha() and w.islower()]
            _QW[id(vocab)] = qwords
    known = set(qwords) | set(SLOT_APPS)
    out = []
    for w in q.split():
        lw = w.lower().strip("?,.!")
        if len(lw) >= 3 and lw.isalpha() and lw not in known:
            cap = 1 if len(lw) <= 4 else 2
            best, bd = None, cap + 1
            for k in list(SLOT_APPS) + qwords:
                d = _dist(lw, k, cap)
                if d < bd:
                    best, bd = k, d
                    if d == 1:
                        break
            if best:
                w = best
        out.append(w)
    return " ".join(out)


_QW = {}


def float_answer(m, vocab, q, maxlen=40):
    dev = next(m.parameters()).device
    ids = vocab.encode(q)
    n0 = len(ids)
    with torch.no_grad():
        while len(ids) < CTX:
            nxt = int(m(torch.tensor([ids], device=dev))[0, -1].argmax())
            if nxt == END or len(ids) - n0 >= maxlen:
                break
            ids.append(nxt)
    return vocab.detok(ids[n0:])
