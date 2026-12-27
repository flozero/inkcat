"""Combien de trames faut-il pousser vers le bord pour que le gris suivant tombe juste, selon le gris d'avant ?"""
import sys, pickle
from bench import *
BLACK = ["", "", "W", "W", "BBBWW", "BWW", "WW", "BBBWWW", "BWWW", "WWW", "BBWWWW", "BWWWW", "WWWW", "WWWWW", "WWWWWWW", ""]
WHITE = ["", "BBBBBBBB", "BBBBBB", "WBBBBBB", "BBBBB", "WWBBBBB", "BBBB", "WBBBB", "BBB", "WWBBB", "WWWWBBB", "BB", "WBB", "B", "B", ""]
PUSHES = [0, 2, 4, 6, 8, 10, 13]

if __name__ == "__main__":
    b, rows = Bench(rest=1.2), []
    try:
        rng = np.random.default_rng(int(sys.argv[1]) if len(sys.argv) > 1 else 0)
        kinds = [(g, side, n) for g in range(16) for side in "BW" for n in PUSHES]
        order = [kinds[i] for i in rng.permutation(len(kinds))]
        order += [kinds[i] for i in rng.permutation(len(kinds))]
        for shot in range(len(order) // 32):
            chosen = order[shot * 32:shot * 32 + 32]
            table = {(c, 2 * to): side * n + (BLACK if side == "B" else WHITE)[to] for c, (g, side, n) in enumerate(chosen) for to in range(16)}
            pick, to = rng.integers(0, 32, b.n), rng.integers(0, 16, b.n)
            to = np.where(2 * to == pick, (to + 1) % 16, to) # même état : le driver saute le point
            start = np.array([chosen[c][0] for c in pick])
            b.ink.wave(table); b.show(start); time.sleep(b.rest)
            b.codes(pick); b.show(to, OURS, 0); time.sleep(b.rest); m = b.measure(14)
            rows += [(*chosen[c], int(t), float(v), len(table[(c, 2 * t)])) for c, t, v in zip(pick, to, m)]
        tone = b.tone
    finally: b.close()
    pickle.dump((rows, tone), open("/tmp/ink-push.pkl", "wb"))
    r = np.array([(g, side == "W", n, t, v) for g, side, n, t, v, _ in rows], float)
    # L'écart avec la poussée entière (13), pour les mêmes gris voulus : ce que la poussée courte laisse de l'ancien gris.
    for side in (0, 1):
        print("par le", ["noir", "blanc"][side], "; lignes : gris d'avant, colonnes : poussée", PUSHES)
        full = [np.median(r[(r[:, 1] == side) & (r[:, 2] == 13) & (r[:, 3] == t), 4]) for t in range(16)]
        for g in range(16):
            print(f"{g:3}", *[f"{np.mean(q[:, 4] - np.array(full)[q[:, 3].astype(int)]):6.1f}" if len(q := r[(r[:, 0] == g) & (r[:, 1] == side) & (r[:, 2] == n)]) else "     -" for n in PUSHES])
        print("arrivée avec 13 :", np.round(full, 1)); print("GC16            :", tone.round(1))
