# SPDX-License-Identifier: MIT
# Step 1: turn facts.txt (+ the optional extra files) into PopPol's training
# set, a held-out test set and the word list.
#
#   py -3.12 make_data.py            -> data/entries.json, data/vocab.txt
#   py -3.12 make_data.py --final    -> same, but the test questions are also
#                                     trained on (use for the model you ship)
#
# Inputs, all plain text you can edit:
#   facts.txt           the desktop's fact file (the same one as on the SD card)
#   voice.txt           optional extra ways PopPol says each answer (@id, say:)
#   more_questions.txt  optional extra ways people ask: "id | question" lines
#   refusals.txt        questions PopPol should NOT answer (one per line)

import json, os, random, re, sys
from ppm_model import Vocab, tok_question, tok_answer, SLOT_APPS, fix_typos

FINAL = "--final" in sys.argv
rnd = random.Random(1)

APP_NAMES = ["Notebook", "Drives", "Arcade", "Settings", "Listen", "Paint", "Calculator",
             "Utilities", "notes"]
PREFIX_TRAIN = ["", "", "", "hey poppol ", "poppol ", "hey ", "um ", "ok ", "so ", "poppol, "]
SUFFIX_TRAIN = ["", "", "", " please", " now", "?", " thanks", " pls", " poppol"]
PREFIX_TEST = ["yo ", "hi poppol ", "uh "]          # never seen in training
SUFFIX_TEST = [" for me", " ok", "?"]
FILLERS = ["the", "a", "some", "my", "this", "that", "uh", "so", "just", "like", "really"]
REFUSE_SAY = ["I don't know that one yet. Ask me what I can do!",
              "That's not in my facts yet. Try asking for help."]


def parse_blocks(path, keys):
    out, cur = [], None
    if not os.path.exists(path):
        return out
    for line in open(path, encoding="utf-8"):
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        if line.startswith("@"):
            cur = {"id": line[1:].strip()}
            for k in keys:
                cur[k] = []
            out.append(cur)
        elif cur and ":" in line:
            k, v = line.split(":", 1)
            if k.strip() in keys:
                cur[k.strip()].append(v.strip())
    return out


def typo(word):
    if len(word) < 4 or word.startswith("{"):
        return word
    i = rnd.randrange(1, len(word) - 1)
    k = rnd.randrange(3)
    if k == 0:
        return word[:i] + word[i + 1:]                      # drop a letter
    if k == 1:
        return word[:i] + word[i + 1] + word[i] + word[i + 2:]   # swap two
    return word[:i] + word[i] + word[i:]                    # double one


def fill_app(q):
    while "{app}" in q:
        q = q.replace("{app}", rnd.choice(APP_NAMES), 1)
    return q


def main():
    facts = parse_blocks("facts.txt", ["ask", "say", "do", "confirm"])
    voice = {b["id"]: b["say"] for b in parse_blocks("voice.txt", ["say"])}
    entries = []
    for f in facts:
        asks = [a.strip() for line in f["ask"] for a in line.split("|") if a.strip()]
        answers = f["say"] or f["confirm"]
        if not asks or not answers:
            continue
        # The model learns the first say: line (the desktop's rules pick one at
        # random when there are several); voice.txt adds more ways to say it.
        answers = answers[:1] + voice.get(f["id"], [])
        entries.append({"id": f["id"], "asks": asks, "answers": answers,
                        "truth": answers[0]})
    by_id = {e["id"]: e for e in entries}

    extra = {}
    if os.path.exists("more_questions.txt"):
        for line in open("more_questions.txt", encoding="utf-8"):
            if "|" in line and not line.startswith("#"):
                i, q = line.split("|", 1)
                if i.strip() in by_id:
                    extra.setdefault(i.strip(), []).append(q.strip())
                else:
                    print("more_questions.txt: no fact called", i.strip())

    refusals = []
    if os.path.exists("refusals.txt"):
        refusals = [l.strip() for l in open("refusals.txt", encoding="utf-8")
                    if l.strip() and not l.startswith("#")]
    entries.append({"id": "dont-know", "asks": refusals, "answers": REFUSE_SAY,
                    "truth": REFUSE_SAY[0]})

    # The DSi turns every app name in a question into {app}, so only the
    # open-app entry may use them; elsewhere they'd all look the same.
    for e in entries:
        if e["id"] != "open-app":
            for src in (e["asks"], extra.get(e["id"], [])):
                bad = [q for q in src if "{app}" in tok_question(q)]
                for q in bad:
                    src.remove(q)
                if bad:
                    print(f"  @{e['id']}: skipped {len(bad)} wording(s) with an app name, e.g. '{bad[0]}'")
    for e in entries:
        asks = list(e["asks"])
        rnd.shuffle(asks)
        held = asks[:1] if len(asks) >= 4 else []        # one wording never trained
        more = extra.get(e["id"], [])
        rnd.shuffle(more)
        nm = len(more) // 10                               # 10% of extras held out
        train_q, test_q = [], []
        for a in asks[len(held):] + more[nm:]:
            for _ in range(6):
                train_q.append(rnd.choice(PREFIX_TRAIN) + fill_app(a) + rnd.choice(SUFFIX_TRAIN))
            train_q.append(fill_app(a))
        for a in held + more[:nm]:
            test_q.append(fill_app(a))
        for a in asks[len(held):][:4]:                     # new wrappers and typos
            test_q.append(rnd.choice(PREFIX_TEST) + fill_app(a) + rnd.choice(SUFFIX_TEST))
            ws = fill_app(a).split()                      # one misspelled word
            k = rnd.randrange(len(ws))
            test_q.append(" ".join(typo(w) if i == k else w for i, w in enumerate(ws)))
        if FINAL:
            train_q += test_q
        e["train"] = sorted(set(train_q))
        e["test"] = sorted(set(test_q))

    pairs = [(q, a) for e in entries for q in e["train"] for a in e["answers"]]
    vocab = Vocab.build(pairs, extra=FILLERS + ["{app}", "{game}"])
    from collections import Counter
    cnt = Counter(w for e in entries for q in e["train"] for w in tok_question(q)
                  if w.isalpha())
    qwords = [w for w, _ in cnt.most_common()]
    os.makedirs("data", exist_ok=True)
    open("data/qwords.txt", "w", encoding="utf-8").write("\n".join(qwords) + "\n")
    # misspelled copies, put through the same typo fixer the desktop uses, so
    # PopPol learns what's left of a question after a bad typo
    for e in entries:
        typod = []
        for q in e["train"]:
            ws = q.split()
            if rnd.random() < 0.5 and ws:
                k = rnd.randrange(len(ws))
                typod.append(fix_typos(vocab, qwords=qwords, q=" ".join(typo(w) if i == k else w
                                                       for i, w in enumerate(ws))))
        e["train"] = sorted(set(e["train"] + typod))
    if len(vocab) > 1024:
        print("warning: %d words; the plan aims for 1024 or fewer" % len(vocab))
    os.makedirs("data", exist_ok=True)
    vocab.save("data/vocab.txt")
    json.dump({"entries": entries, "fillers": FILLERS, "final": FINAL},
              open("data/entries.json", "w", encoding="utf-8"), indent=1)
    ntr = sum(len(e["train"]) for e in entries)
    nte = sum(len(e["test"]) for e in entries)
    print(f"{len(entries)} entries, {ntr} training questions, {nte} test questions, "
          f"{len(vocab)} words{' (final: test included)' if FINAL else ''}")


if __name__ == "__main__":
    main()
