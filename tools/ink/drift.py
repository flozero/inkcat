"""La charge de chaque point au fil d'un chapitre, simulée comme lib/display.c (plan_codes) : drift.py sync.pkl [couleur]
[penche au plus]. Doit rester bornée : la part au-delà de 52 (quatre courses) ne doit pas grandir de page en page."""
import sys, pickle, numpy as np
from pages import *
POT = np.array([0, 1, 2, 3, 4, 5, 7, 8, 8, 8, 10, 10, 11, 11, 12, 13])
net = lambda s: s.count("W") - s.count("B")

def simulate(chosen, shots, lean=24, label="", every=15):
    nets, share = np.zeros((16, 2, 16), int), np.zeros((16, 16))
    for (o, g), v in chosen.items():
        share[o, g] = round(64 * v[2])
        for s in (0, 1): nets[o, s, g] = net(v[s]) - POT[g] + POT[o]
    c, old, y, x = np.zeros((H, W), np.int32), np.full((H, W), 15), np.arange(H)[:, None], np.arange(W)[None]
    for k, (new, top) in enumerate(shots):
        new = new.astype(int); rank = BAYER[(y + top) & 7, x & 7]
        side = share[old, new] - np.clip(c, -lean, lean) > rank
        back = ((new == 15) & (c <= -13)) | ((new == 0) & (c >= 13))
        side = np.where(old == new, new == 15, side).astype(int)
        c += np.where((old != new) | back, nets[old, side, new], 0); old = new
        if k % every == every - 1: print(f"{label} écran {k + 1:3}: charge {c.mean():+6.1f} ± {c.std():4.1f}, |charge|>52 : {100 * (np.abs(c) > 52).mean():4.1f} %, au plus {np.abs(c).max()}", flush=True)
    return c

if __name__ == "__main__":
    chosen, colour = pickle.load(open(sys.argv[1], "rb")), len(sys.argv) > 2 and sys.argv[2] == "couleur"
    simulate(chosen, screens(60, colour=colour), int(sys.argv[3]) if len(sys.argv) > 3 else 24, f"{pathlib.Path(sys.argv[1]).stem} {'couleur' if colour else 'gris'}")
