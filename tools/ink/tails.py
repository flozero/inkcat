"""Où mène chaque fin de séquence, partie du noir ou du blanc (poussée entière avant) ? La réserve pour learn.py."""
import pickle
from bench import *

def library(side):
    a, z = ("B", "W") if side == 0 else ("W", "B") # a : le bord ; z : on en repart
    tails = [z * n for n in range(0, 9)]
    tails += [z * n + a * m for n in range(2, 7) for m in (1, 2, 3) if m < n]
    tails += [z * n + a * m + z for n in range(2, 6) for m in (1, 2)]
    tails += [z * n + "." * 3 + z for n in range(1, 5)] + [z + "." + z, z * 2 + "." + z]
    return list(dict.fromkeys(tails))[:48]

if __name__ == "__main__":
    b, got = Bench(rest=1.0), {(s, t): [] for s in (0, 1) for t in library(s)}
    try:
        rng = np.random.default_rng(3)
        for shot in range(12):
            group = [library(s)[shot % 3::3][:16] for s in (0, 1)]
            old, side, to = rng.integers(0, 16, b.n), rng.integers(0, 2, b.n), rng.integers(0, 16, b.n)
            b.ink.wave({(2 * o + s, 2 * i): "BW"[s] * 13 + t for o in range(16) for s in (0, 1) for i, t in enumerate(group[s])})
            b.show(old); time.sleep(0.8); b.codes(2 * old + side); b.show(to, OURS, 0); time.sleep(b.rest); m = b.measure(12)
            for o, s, i, v in zip(old, side, to, m):
                if i < len(group[s]) and 2 * o + s != 2 * i: got[(s, group[s][i])].append(v)
    finally: b.close()
    table = {k: (float(np.median(v)), float(np.std(v)), len(v)) for k, v in got.items() if v}
    pickle.dump((table, b.tone), open("/tmp/ink-tails.pkl", "wb"))
    for s in (0, 1):
        print(["du noir", "du blanc"][s], " ".join(f"{t or '-'}={v[0]:.1f}" for (q, t), v in sorted(table.items(), key=lambda x: x[1][0]) if q == s))
    print("bruit", np.mean([v[1] for v in table.values()]).round(2), "mesures par fin", min(v[2] for v in table.values()))
