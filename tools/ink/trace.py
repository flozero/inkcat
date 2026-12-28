"""Ce qui reste de la page d'avant : trace.py modes(0 un passage, 1 deux) couleur(1 gris, 2 couleur) [tours] [premier] [nom]. Chaque page
est atteinte depuis chacune des deux autres, plusieurs fois, sans flash : la différence entre les deux photos est la
trace, et rien d'autre (ni la lumière, ni GC16, qui a les siennes). En niveaux ; le bruit des photos est retiré."""
import sys, time
from flash import *

if __name__ == "__main__":
    modes, colour = [int(c) for c in sys.argv[1]], int(sys.argv[2])
    tours, first = int(sys.argv[3]) if len(sys.argv) > 3 else 3, int(sys.argv[4]) if len(sys.argv) > 4 else 9
    label = sys.argv[5] if len(sys.argv) > 5 else "essai"
    cam, show = Camera(), Marks()
    try:
        H_, _ = calibrate(show, cam, "/tmp/ink-H.npy")
        view, shots = View(H_), rgb_screens(3, first=first)
        for k, (v, _) in enumerate(shots): show.page(k, v)
        def go(k, mode): show.show(k, mode, colour, shots[k][1] if k < 3 else 0); show.shown()
        def ref(k): go(k, 1); show.ask("flash"); time.sleep(1.2); return cam.photo(12)
        show.page(15, np.zeros((H, W, 3))); show.page(14, np.full((H, W, 3), 255))
        black = ref(15); view.scale(black, ref(14))
        for mode in modes:
            go(0, mode); time.sleep(1); seen, at = {}, 0
            for turn in range(tours + 1):
                for k in (1, 2, 0, 2, 1, 0): # chaque page depuis chacune des autres
                    go(k, mode); time.sleep(0.9)
                    if turn: seen.setdefault((k, at), []).append(view.levels(cam.photo(8)))
                    at = k
            out, saved = [], {"first": first, "colour": colour}
            for k in range(3):
                a, b = (np.array(seen[k, (k + d) % 3]) for d in (1, 2))
                a, b = ([view.tiles(x) for x in s] for s in (a, b))
                d = np.array(a) - np.array(b); d -= np.nanmedian(d, (1, 2), keepdims=True)
                m = d.mean(0); ok = ~np.isnan(m); noise = d.var(0, ddof=1)[ok].mean() / tours
                saved[f"d{k}"], saved[f"noise{k}"] = m, noise # k depuis k + 1, moins k depuis k + 2
                out.append((max((m[ok] ** 2).mean() - noise, 0) ** 0.5, np.percentile(np.abs(m[ok]), 95), noise ** 0.5))
                if k == 0: cv2.imwrite(f"/tmp/ink-trace-{label}-{mode}-{colour}.png", np.clip(128 + 40 * np.nan_to_num(m), 0, 255).astype(np.uint8))
            np.savez(f"/tmp/ink-trace-{label}-{first}-{mode}-{colour}.npz", **saved)
            r = np.mean(out, 0)
            print(f"{label:6} {NAMES[mode]:9} {'gris' if colour == 1 else 'couleur':8} trace {r[0]:.2f}, 5 % pires {r[1]:.2f} (bruit {r[2]:.2f})", flush=True)
    finally: show.close(); cam.close()
