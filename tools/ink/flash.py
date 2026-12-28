"""Le flash d'un changement de page, au ralenti : flash.py modes(0 un passage, 1 deux) couleur(1 gris, 2 couleur) [tours] [premier].
La caméra n'a que 60 images par seconde : on refait la même ronde de trois pages plusieurs fois et on superpose les
films (l'instant où la moitié du changement est faite les cale), soit ~60 x tours images par seconde. Repérage de
l'écran dans la même prise ; à la fin, on vérifie que la caméra n'a pas bougé. Par carré de 16 points, en niveaux :
ce qui sort du chemin entre l'ancien ton et le nouveau, et la trace. Le détail : /tmp/ink-flash-NOM.npz."""
import sys, time, numpy as np, cv2
from reading import *

class Marks(Show):
    """Show, avec de quoi dessiner les repères de calibrate.py (une page, montrée par GC16)."""
    def start(self): super().start(); self.canvas = np.full((H, W, 3), 255, np.uint8)
    def fill(self, x, y, w, h, v): self.canvas[y:y + h, x:x + w] = v
    def update(self, mode, flash): self.page(13, self.canvas); self.show(13, 1, 1); self.shown(); self.ask("flash")

def smooth(t, v, step=0.008, width=0.009):
    """Les films superposés (t en désordre) : la moyenne autour de chaque instant."""
    at = np.arange(0, 1.0, step)
    w = np.exp(-0.5 * ((at[:, None] - t[None]) / width) ** 2) + 1e-9
    return at, (w / w.sum(1, keepdims=True)) @ v

if __name__ == "__main__":
    modes, colour = [int(c) for c in sys.argv[1]], int(sys.argv[2])
    tours, first = int(sys.argv[3]) if len(sys.argv) > 3 else 4, int(sys.argv[4]) if len(sys.argv) > 4 else 3
    label = sys.argv[5] if len(sys.argv) > 5 else "essai"
    cam, show = Camera(), Marks()
    try:
        H_, error = calibrate(show, cam, "/tmp/ink-H.npy")
        view, shots = View(H_), rgb_screens(3, first=first)
        for k, (v, _) in enumerate(shots): show.page(k, v)
        def go(k, mode): show.show(k, mode, colour, shots[k][1] if k < 3 else 0); return show.shown()
        def ref(k): go(k, 1); show.ask("flash"); time.sleep(1.2); return cam.photo(12)
        show.page(15, np.zeros((H, W, 3))); show.page(14, np.full((H, W, 3), 255))
        black = ref(15); white = ref(14); view.scale(black, white)
        goal = [view.tiles(view.levels(ref(k))) for k in range(3)]
        for mode in modes:
            go(0, mode); time.sleep(1.2)
            films, after = {k: [] for k in range(3)}, {k: [] for k in range(3)}
            for turn in range(3 * tours):
                k = (turn + 1) % 3
                _, frames = cam.film(lambda: go(k, mode), 1.1)
                time.sleep(0.5 + 0.004 * (turn // 3)); after[k].append(view.tiles(view.levels(cam.photo(6))))
                films[k].append((np.array([t for t, _ in frames]), np.array([view.tiles(view.levels(f)).ravel() for _, f in frames])))
            rows, saved = [], {"first": first, "colour": colour}
            for k in range(3):
                T, V = [], []
                for t, v in films[k]:
                    a, z = v[t < 0.08].mean(0), v[-8:].mean(0); d = np.nan_to_num(z - a)
                    p = np.nan_to_num(v - a) @ d / (d @ d) # la part du changement déjà faite
                    i = int(np.argmax(p > 0.5)); half = t[i - 1] + (0.5 - p[i - 1]) / (p[i] - p[i - 1]) * (t[i] - t[i - 1])
                    T.append(t - half + 0.4); V.append(v)
                T, V = np.concatenate(T), np.concatenate(V)
                good = ~np.isnan(V).any(0); at, v = smooth(T, V[:, good])
                a, z = v[at < 0.1].mean(0), v[at > 0.85].mean(0)
                quiet = np.maximum(np.maximum(v[at > 0.85] - np.maximum(a, z), np.minimum(a, z) - v[at > 0.85]).max(0), 0)
                over = np.maximum(np.maximum(v - np.maximum(a, z), np.minimum(a, z) - v).max(0) - quiet, 0)
                m = v.mean(1); whole = max(m.max() - max(m[0], m[-1]), min(m[0], m[-1]) - m.min())
                end = np.nanmean(after[k], 0) - goal[k]; before = goal[(k - 1) % 3] - goal[k]
                ok = ~np.isnan(end) & ~np.isnan(before); left, old = end[ok] - end[ok].mean(), before[ok]
                rows.append([over.mean(), np.percentile(over, 95), np.percentile(over, 99), whole, end[ok].mean(), left.std(), np.polyfit(old, left, 1)[0] * 15])
                saved[f"v{k}"], saved[f"good{k}"], saved["at"], saved[f"end{k}"] = v, good, at, end
            np.savez(f"/tmp/ink-flash-{label}-{mode}-{colour}.npz", **saved)
            r = np.mean(rows, 0)
            print(f"{label:6} {NAMES[mode]:9} {'gris' if colour == 1 else 'couleur':8}{len(films[0][0][0]) * tours / 1.2:4.0f} im/s | flash : carrés {r[0]:.2f}, 5 % pires {r[1]:.1f}, 1 % {r[2]:.1f}, écran {r[3]:.2f}"
                  f" | écart à GC16 {r[4]:+.2f} ± {r[5]:.2f}, trace {r[6]:+.2f}", flush=True)
        shift = view.tiles(view.levels(ref(14)))
        print(f"contrôle : le blanc de la fin, {np.nanmean(shift):.1f} ± {np.nanstd(shift):.2f} (15 ± 0,2 attendu)")
    finally: show.close(); cam.close()
