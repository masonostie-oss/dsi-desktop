# SPDX-License-Identifier: MIT
# Step 2: train PopPol (ternary weights from the start, BitNet b1.58 style)
# and export quick.ppm for the DSi.
#
#   py -3.12 train.py                 3000 steps, batch 48 (about 4 min on a CPU)
#   py -3.12 train.py --steps 8000 --batch 128     a longer run (fine on a GPU)
#
# Uses the RTX card automatically when PyTorch can see it (CUDA).

import argparse, json, random, time
import torch
import torch.nn.functional as F
from ppm_model import Model, Vocab, export, PAD, QTOK, ATOK, UNK, CTX

ap = argparse.ArgumentParser()
ap.add_argument("--steps", type=int, default=3000)
ap.add_argument("--batch", type=int, default=48)
ap.add_argument("--lr", type=float, default=2e-3)
ap.add_argument("--seed", type=int, default=0)
args = ap.parse_args()

dev = "cuda" if torch.cuda.is_available() else "cpu"
data = json.load(open("data/entries.json", encoding="utf-8"))
entries = data["entries"]
vocab = Vocab.load("data/vocab.txt")
FILL = [vocab.idx[w] for w in data["fillers"] if w in vocab.idx]
V = len(vocab)
DONT_KNOW = next(e["answers"] for e in entries if e["id"] == "dont-know")


def batch(rnd, n):
    seqs, masks = [], []
    for _ in range(n):
        e = rnd.choice(entries)
        q, a = rnd.choice(e["train"]), rnd.choice(e["answers"])
        qids = vocab.encode(q)[1:-1]
        if rnd.random() < 0.03:             # nothing PopPol knows: don't guess
            a = rnd.choice(DONT_KNOW)
            qids = [UNK] * rnd.randint(1, 3)
        # robustness: unknown words and extra filler words in questions
        qids = [UNK if rnd.random() < 0.12 else t for t in qids]
        if rnd.random() < 0.25:             # a stray extra word before or after
            w = rnd.randrange(5, V)
            qids = [w] + qids if rnd.random() < 0.5 else qids + [w]
        if len(qids) > 2 and rnd.random() < 0.15:       # a dropped word
            del qids[rnd.randrange(len(qids))]
        if rnd.random() < 0.3:
            qids.insert(rnd.randrange(len(qids) + 1), rnd.choice(FILL))
        aids = vocab.encode("", a)[2:]
        ids = ([QTOK] + qids + [ATOK] + aids)[:CTX]
        na = len(qids) + 1                      # learn to predict from <a> on
        seqs.append(ids)
        masks.append([0] * na + [1] * (len(ids) - 1 - na) + [0])
    T = max(len(s) for s in seqs)
    X = torch.full((n, T), PAD)
    M = torch.zeros((n, T))
    for i, (s, m) in enumerate(zip(seqs, masks)):
        X[i, :len(s)] = torch.tensor(s)
        M[i, :len(m)] = torch.tensor(m, dtype=torch.float)
    return X.to(dev), M.to(dev)


def main():
    print(f"device {dev}, {V} words, {len(entries)} entries", flush=True)
    torch.manual_seed(args.seed)
    rnd = random.Random(args.seed)
    m = Model(V).to(dev)
    opt = torch.optim.AdamW(m.parameters(), lr=args.lr, weight_decay=0.0)
    sched = torch.optim.lr_scheduler.OneCycleLR(opt, max_lr=args.lr, total_steps=args.steps,
                                                pct_start=0.1)
    t0 = time.time()
    for step in range(args.steps):
        X, M = batch(rnd, args.batch)
        logits = m(X[:, :-1])
        loss = F.cross_entropy(logits.reshape(-1, V), X[:, 1:].reshape(-1), reduction="none")
        loss = (loss * M[:, :-1].reshape(-1)).sum() / M[:, :-1].sum()
        opt.zero_grad()
        loss.backward()
        opt.step()
        sched.step()
        if step % 200 == 0 or step == args.steps - 1:
            print(f"step {step} loss {loss.item():.3f} {time.time()-t0:.0f}s", flush=True)
    m = m.cpu()
    torch.save(m.state_dict(), "model.pt")
    export(m, vocab, "quick.ppm")
    print("saved model.pt and quick.ppm. Next: py -3.12 gates.py")


if __name__ == "__main__":
    main()
