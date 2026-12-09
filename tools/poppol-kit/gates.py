# SPDX-License-Identifier: MIT
# Step 3: the PC gates. Run after train.py; copy quick.ppm to the DSi only
# when all three pass.
#
#   py -3.12 gates.py            all test questions, plus a 25-question int check
#   py -3.12 gates.py --int 60   check more questions in the (slow) DSi simulator
#
# 1. routing: on test questions it never trained on, PopPol must give one of
#    that entry's own answers (facts.txt say:/confirm:, or a voice.txt line).
#    Gate: 95%.
# 2. truth: every voice.txt line, and every answer PopPol gives, may only use
#    button names, app names, numbers and file names that the entry's
#    facts.txt answer has. Gate: 99%.
# 3. int: the DSi simulator (exact DSi maths) must give the same words as
#    PyTorch. Gate: 100%.

import argparse, json, random, re
import torch
from ppm_model import Model, Vocab, IntSim, export, float_answer, fix_typos

ap = argparse.ArgumentParser()
ap.add_argument("--int", type=int, default=25)
args = ap.parse_args()

data = json.load(open("data/entries.json", encoding="utf-8"))
vocab = Vocab.load("data/vocab.txt")
m = Model(len(vocab))
m.load_state_dict(torch.load("model.pt", map_location="cpu"))
m.eval()


def key_terms(s):
    """Words that carry facts: CAPS, numbers, files/folders, mid-sentence names."""
    out = set()
    words = re.findall(r"[A-Za-z0-9'./+\-{}]+", s)
    start = True
    for w in words:
        core = w.strip(".,!?:")
        if core and (re.search(r"\d", core) or "/" in core or re.match(r"^\.?\w+\.\w+$", core)
                     or (len(core) > 1 and core.isupper()) or core.startswith("{")
                     or (core[0].isupper() and not start and core != "I" and not core.startswith("I'"))):
            out.add(core)
        start = w.endswith((".", "!", "?"))
    return out


def truthful(answer, truth):
    return key_terms(answer) <= key_terms(truth)


def norm(s):
    return " ".join(s.split())


# 1 + 2 on the test set. "I don't know" is never a lie, so it passes truth.
dont_know = {norm(vocab.detok(vocab.encode("", a)[2:-1]))
             for e in data["entries"] if e["id"] == "dont-know" for a in e["answers"]}
ok = n = tru = 0
misses = []
for e in data["entries"]:
    allowed = {norm(vocab.detok(vocab.encode("", a)[2:-1])) for a in e["answers"]}
    for q in e["test"]:
        a = norm(float_answer(m, vocab, fix_typos(vocab, q)))
        n += 1
        if a in allowed:
            ok += 1
        else:
            misses.append((e["id"], q, a))
        if e["id"] == "dont-know" or a in dont_know or truthful(a, e["truth"]):
            tru += 1
route = 100.0 * ok / max(n, 1)
truth_rate = 100.0 * tru / max(n, 1)

# the voice lines themselves
bad_voice = [(e["id"], a) for e in data["entries"] if e["id"] != "dont-know"
             for a in e["answers"][1:] if not truthful(a, e["truth"])]

print(f"\nrouting  {ok}/{n} = {route:.1f}%   (gate 95%)  {'PASS' if route >= 95 else 'FAIL'}")
print(f"truth    {tru}/{n} = {truth_rate:.1f}%   (gate 99%)  {'PASS' if truth_rate >= 99 else 'FAIL'}")
if misses:
    print("\nsome misses (entry | question | PopPol said):")
    for i, q, a in misses[:15]:
        print(f"  {i} | {q} | {a}")
if bad_voice:
    print("\nvoice.txt lines that change a fact (fix or delete them):")
    for i, a in bad_voice:
        print(f"  @{i}: {a}")

# 3: the DSi's integer maths
ex = export(m, vocab, "quick.ppm")
sim = IntSim(ex, vocab)
qs = [fix_typos(vocab, q) for e in data["entries"] for q in e["test"]]
random.Random(3).shuffle(qs)
same = 0
for q in qs[:args.int]:
    f, i = float_answer(m, vocab, q), sim.answer(q)
    same += f == i
    if f != i:
        print(f"  int differs: {q}\n    pytorch: {f}\n    dsi:     {i}")
print(f"int      {same}/{min(args.int, len(qs))} same   (gate 100%)  "
      f"{'PASS' if same == min(args.int, len(qs)) else 'FAIL'}")
ALL = route >= 95 and truth_rate >= 99 and not bad_voice and same == min(args.int, len(qs))
print("\nALL GATES PASS: copy quick.ppm to sd:/_nds/poppol/quick.ppm" if ALL else
      "\nNot yet: see above. Add wordings to more_questions.txt, then py -3.12 make_data.py and py -3.12 train.py again.")
