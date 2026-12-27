"""Où mène une poussée simple, selon le gris de départ : moves.py [pages]. 1 à 8 trames vers le blanc ou le noir, depuis
chacun des 16 gris (une trame vide ne bouge rien : ces arrivées sont donc le trajet, trame par trame). Écrit
/tmp/ink-moves.npy, [gris][0 noir, 1 blanc][trames 0 à 8], en gris voulus (0 à 15), pour simulate.py."""
import sys
from bench import *

if __name__ == "__main__":
    pages, b, got = int(sys.argv[1]) if len(sys.argv) > 1 else 16, Bench(rest=0.9), [[[[] for n in range(9)] for s in (0, 1)] for g in range(16)]
    try:
        rng = np.random.default_rng(int(time.time()))
        b.ink.wave({(2 * o + 1, 2 * i): "BW"[i // 8] * (i % 8 + 1) for o in range(16) for i in range(16)})
        for page in range(pages):
            old, to = rng.integers(0, 16, b.n), rng.integers(0, 16, b.n)
            b.show(old); time.sleep(0.9); b.rescale(old); b.codes(2 * old + 1); b.show(to, OURS, 0); time.sleep(0.5)
            for o, i, v in zip(old, to, b.measure(12)): got[o][i // 8][i % 8 + 1].append(v)
    finally: b.close()
    m = np.array([[[b.tone[g]] + [np.median(got[g][s][n]) for n in range(1, 9)] for s in (0, 1)] for g in range(16)])
    np.save("/tmp/ink-moves.npy", m)
    print("bruit", np.mean([np.std(got[g][s][n]) for g in range(16) for s in (0, 1) for n in range(1, 9)]).round(2))
    for s in (1, 0):
        for g in range(16): print("vers le", ["noir ", "blanc"][s], f"{g:2}", m[g, s].round(1))
