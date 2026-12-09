# SPDX-License-Identifier: MIT
# PopPol router: the model reads the question and names ONE fact entry
# ("@id"). The desktop then answers from facts.txt, so the model can't say
# anything that isn't in the facts. Same model shape and quick.ppm format as
# before, so the DSi engine doesn't change.
#
#   py -3.12 make_data.py              (or --final for the model you ship)
#   py -3.12 router.py train          (8000 steps, batch 128)
#   py -3.12 router.py gates
#
# Uses the RTX card automatically when PyTorch can see it (CUDA).

import argparse, json, random, time
import torch
import torch.nn.functional as F
from ppm_model import (Model, Vocab, IntSim, export, fix_typos, tok_question,
                       SPECIALS, PAD, QTOK, ATOK, END, UNK, CTX)

ap = argparse.ArgumentParser()
ap.add_argument("cmd", choices=["train", "gates"])
ap.add_argument("--steps", type=int, default=8000)
ap.add_argument("--batch", type=int, default=128)
ap.add_argument("--lr", type=float, default=2e-3)
ap.add_argument("--seed", type=int, default=0)
ap.add_argument("--int", type=int, default=40)
args = ap.parse_args()

dev = "cuda" if torch.cuda.is_available() else "cpu"
data = json.load(open("data/entries.json", encoding="utf-8"))
entries = data["entries"]


def build_vocab():
    ws = set(data["fillers"]) | {"{app}", "{game}"}
    for e in entries:
        for q in e["train"]:
            ws.update(tok_question(q))
    ws -= set(SPECIALS)
    words = SPECIALS + sorted(ws) + ["@" + e["id"] for e in entries]
    while len(words) % 4:
        words.append("<pad%d>" % len(words))
    return Vocab(words)


def id_range(vocab):
    ids = [i for i, w in enumerate(vocab.words) if w.startswith("@")]
    return ids


def batch(vocab, rnd, n, FILL, DK):
    V = len(vocab)
    first_id = id_range(vocab)[0]
    seqs = []
    for _ in range(n):
        e = rnd.choice(entries)
        q = rnd.choice(e["train"])
        qids = vocab.encode(q)[1:-1]
        tgt = vocab.idx["@" + e["id"]]
        if rnd.random() < 0.03:                     # nothing PopPol knows
            tgt = DK
            qids = [UNK] * rnd.randint(1, 3)
        qids = [UNK if rnd.random() < 0.10 else t for t in qids]
        for _ in range(2):                          # stray words before or after
            if rnd.random() < 0.25:
                w = UNK if rnd.random() < 0.4 else rnd.randrange(5, first_id)
                qids = [w] + qids if rnd.random() < 0.5 else qids + [w]
        if len(qids) > 2 and rnd.random() < 0.15:   # a dropped word
            del qids[rnd.randrange(len(qids))]
        if rnd.random() < 0.3:
            qids.insert(rnd.randrange(len(qids) + 1), rnd.choice(FILL))
        qids = qids[:CTX - 3]
        seqs.append([QTOK] + qids + [ATOK, tgt])
    T = max(len(s) for s in seqs)
    X = torch.full((n, T), PAD)
    P = torch.zeros(n, dtype=torch.long)          # position of <a>
    Y = torch.zeros(n, dtype=torch.long)
    for i, s in enumerate(seqs):
        X[i, :len(s)] = torch.tensor(s)
        P[i] = len(s) - 2
        Y[i] = s[-1]
    return X.to(dev), P.to(dev), Y.to(dev)


def route_float(m, vocab, q, ids_):
    ids = vocab.encode(q)[:CTX]
    with torch.no_grad():
        lg = m(torch.tensor([ids], device=dev))[0, -1]
    return ids_[int(lg[ids_].argmax())]


def train():
    vocab = build_vocab()
    vocab.save("data/rvocab.txt")
    V = len(vocab)
    ids_ = id_range(vocab)
    FILL = [vocab.idx[w] for w in data["fillers"] if w in vocab.idx]
    DK = vocab.idx["@dont-know"]
    print(f"device {dev}, {V} words ({len(ids_)} entries)", flush=True)
    torch.manual_seed(args.seed)
    rnd = random.Random(args.seed)
    m = Model(V).to(dev)
    opt = torch.optim.AdamW(m.parameters(), lr=args.lr, weight_decay=0.0)
    sched = torch.optim.lr_scheduler.OneCycleLR(opt, max_lr=args.lr, total_steps=args.steps,
                                                pct_start=0.1)
    idt = torch.tensor(ids_, device=dev)
    remap = torch.full((V,), -1, dtype=torch.long, device=dev)
    remap[idt] = torch.arange(len(ids_), device=dev)
    t0 = time.time()
    for step in range(args.steps):
        X, P, Y = batch(vocab, rnd, args.batch, FILL, DK)
        logits = m(X)
        lg = logits[torch.arange(len(P), device=dev), P][:, idt]   # only @ids compete
        loss = F.cross_entropy(lg, remap[Y], label_smoothing=0.05)
        opt.zero_grad()
        loss.backward()
        opt.step()
        sched.step()
        if step % 200 == 0 or step == args.steps - 1:
            print(f"step {step} loss {loss.item():.3f} {time.time()-t0:.0f}s", flush=True)
    m = m.cpu()
    torch.save(m.state_dict(), "router.pt")
    export(m, vocab, "quick.ppm")
    print("saved router.pt and quick.ppm. Next: router.py gates")


def gates():
    global dev
    dev = "cpu"
    vocab = Vocab.load("data/rvocab.txt")
    ids_ = id_range(vocab)
    m = Model(len(vocab))
    m.load_state_dict(torch.load("router.pt", map_location="cpu"))
    m.eval()
    ok = n = 0
    misses = []
    for e in entries:
        want = vocab.idx["@" + e["id"]]
        for q in e["test"]:
            got = route_float(m, vocab, fix_typos(vocab, q), ids_)
            n += 1
            if got == want:
                ok += 1
            else:
                misses.append((e["id"], q, vocab.words[got]))
    route = 100.0 * ok / max(n, 1)
    print(f"\nrouting  {ok}/{n} = {route:.1f}%   (gate 95%)  {'PASS' if route >= 95 else 'FAIL'}")
    for i, q, a in misses[:25]:
        print(f"  {i} | {q} | {a}")
    ex = export(m, vocab, "quick.ppm")
    sim = IntSim(ex, vocab)
    qs = [fix_typos(vocab, q) for e in entries for q in e["test"]]
    random.Random(3).shuffle(qs)
    same = 0
    for q in qs[:args.int]:
        f = route_float(m, vocab, q, ids_)
        sim.reset()
        enc = vocab.encode(q)[:CTX]
        for p, t in enumerate(enc[:-1]):
            sim.step(t, p, False)
        acc = sim_logits(sim, enc[-1], len(enc) - 1)
        i = max(ids_, key=lambda k: acc[k])
        same += f == i
        if f != i:
            print(f"  int differs: {q}: pytorch {vocab.words[f]}, dsi {vocab.words[i]}")
    print(f"int      {same}/{min(args.int, len(qs))} same   (gate 100%)")


def sim_logits(sim, tok, pos):
    """IntSim.step returns the argmax; we need the raw head sums."""
    import ppm_model as pm
    best = {}
    orig = pm.mv

    def spy(t, hq):
        r = orig(t, hq)
        best["acc"] = r
        return r
    pm.mv = spy
    try:
        sim.step(tok, pos, True)
    finally:
        pm.mv = orig
    return best["acc"]


if __name__ == "__main__":
    train() if args.cmd == "train" else gates()
