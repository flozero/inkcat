"""Lire de vraies pages par le vrai affichage, filmé : reading.py modes(0 un passage, 1 deux) couleur(1 gris, 2 couleur) [pages] [repos].
Pour chaque mode, la même suite de pages : l'écart à la même page en GC16 (photo contre photo), la trace de la page
d'avant, le flash (l'écran et par carré de 16 mm²), les temps, la charge."""
import sys, pickle, numpy as np, cv2, time
from ink import *
from calibrate import calibrate
from pages import W, H, screens
import pages

NAMES = ["un temps", "deux"]

class Show(Ink):
    script = "show.sh"
    def start(self): self.w, self.h = W, H
    def page(self, k, rgb): self.ask(f"page {k}", rgb.astype(np.uint8).tobytes())
    def show(self, k, mode, colour, phase=0):
        assert self.ask(f"show {k} {mode} {colour} {phase}") == "go"
    def shown(self): return [int(v) for v in self.line().split()]

def rgb_screens(count, step=1400, first=1):
    strip, out, k = np.zeros((0, W, 3), np.uint8), [], first
    files = sorted((pathlib.Path(pages.__file__).parents[2] / "pages").glob("*.jpg"))
    while len(out) < count:
        top = len(out) * step
        while len(strip) < top + H:
            p = cv2.cvtColor(cv2.imread(str(files[k % len(files)])), cv2.COLOR_BGR2RGB); k += 1
            strip = np.vstack([strip, cv2.resize(p, (W, p.shape[0] * W // p.shape[1]), interpolation=cv2.INTER_AREA)])
        out.append((strip[top:top + H], top))
    return out

class View:
    """L'écran vu de face : carrés de TILE points, en niveaux (0 noir, 15 blanc), la lumière de la pièce corrigée."""
    TILE = 16
    def __init__(self, H_):
        self.H = H_
        # La coque, à côté de l'écran, ne change pas : elle donne l'exposition de chaque image (comme bench.py).
        edge = cv2.perspectiveTransform(np.array([[[1264, 700], [1264, 900]]], float), H_)[0]
        x = int(edge[:, 0].min()) - 90
        self.shell = (slice(int(edge[0, 1]), int(edge[1, 1])), slice(x - 60, x))
    def flat(self, photo):
        s = 1 / 4 # un point pour 4 de l'écran
        M = np.diag([s, s, 1]) @ np.linalg.inv(self.H)
        return cv2.warpPerspective(photo.astype(np.float32) / photo[self.shell].mean(), M, (W // 4, H // 4), flags=cv2.INTER_AREA)
    def scale(self, black, white): self.b, self.w = self.flat(black), self.flat(white); self.ok = (self.w - self.b) > 0.3 * np.median(self.w - self.b)
    def levels(self, photo): return np.where(self.ok, (self.flat(photo) - self.b) / np.maximum(self.w - self.b, .01) * 15, np.nan)
    def tiles(self, v):
        t = self.TILE // 4; h, w = v.shape[0] // t, v.shape[1] // t
        return v[:h * t, :w * t].reshape(h, t, w, t).mean((1, 3))

if __name__ == "__main__":
    modes, colour = [int(c) for c in sys.argv[1]], int(sys.argv[2])
    count, rest = int(sys.argv[3]) if len(sys.argv) > 3 else 5, float(sys.argv[4]) if len(sys.argv) > 4 else 2.0
    path = "/tmp/ink-H.npy"
    cam, show = Camera(), Show()
    try:
        view, shots = View(np.load(path)), rgb_screens(count + 1, first=int(sys.argv[5]) if len(sys.argv) > 5 else 3)
        for k, (v, top) in enumerate(shots): show.page(k, v)
        def flash(k, mode): show.show(k, mode, colour, shots[k][1] if k < len(shots) else 0); show.shown(); show.ask("flash"); time.sleep(rest)
        show.page(15, np.zeros((H, W, 3))); show.page(14, np.full((H, W, 3), 255))
        flash(15, 1); black = cam.photo(12); flash(14, 1); view.scale(black, cam.photo(12))
        # La référence : chaque page en GC16, une seule fois.
        reference = []
        for k in range(count + 1): flash(k, 1); reference.append(view.levels(cam.photo(12)))
        result, curves, kept = {}, [], []
        for mode in modes:
            flash(0, mode)
            before, rows, films, charge0 = view.levels(cam.photo(8)), [], [], show.ask("charge")
            for k in range(1, count + 1):
                def turn(): show.show(k, mode, colour, shots[k][1]); return show.shown()
                (called, inked), frames = cam.film(turn, 1.5)
                time.sleep(max(0, rest - 1.5)); after = view.levels(cam.photo(12))
                small = np.array([[t, *view.tiles(view.levels(f)).ravel()] for t, f in frames[::2]])
                t, v = small[:, 0], small[:, 1:]; good = ~np.isnan(v[0]); v = v[:, good]
                a, z = v[t < 0.1].mean(0) if (t < 0.1).any() else v[0], v[-6:].mean(0)
                over = np.clip(np.maximum(v - np.maximum(a, z), np.minimum(a, z) - v), 0, None).max(0)
                curves.append((mode, k, t, v.mean(1))); pickle.dump(curves, open('/tmp/ink-curves.pkl', 'wb'))
                mean, far = v.mean(1), np.abs(v - z).mean(1) / max(np.abs(a - z).mean(), .1)
                moving = t[(far > 0.12) & (far < 0.88)]
                rows.append([called, inked, 1000 * (moving.max() - moving.min()) if len(moving) else 0, over.mean(), np.percentile(over, 95),
                             max(mean.max() - max(mean[0], mean[-6:].mean()), min(mean[0], mean[-6:].mean()) - mean.min())])
                e = view.tiles(after) - view.tiles(reference[k]); p = view.tiles(before) - view.tiles(reference[k])
                ok = ~np.isnan(e) & ~np.isnan(p); e, p = e[ok], p[ok]
                rows[-1] += [e.mean(), e.std(), np.polyfit(p, e, 1)[0] * 15]
                kept.append((mode, k, view.tiles(after) - view.tiles(reference[k]))); pickle.dump((colour, shots, kept), open('/tmp/ink-kept.pkl', 'wb'))
                before = after
            r = np.mean(rows, 0); result[mode] = (rows, after)
            print(f"{NAMES[mode]:9} appel {r[0]:4.0f} ms, encre {r[1]:4.0f} ms, visible {r[2]:4.0f} ms | flash : carrés {r[3]:.2f} (pires {r[4]:.1f}), écran {r[5]:.2f}"
                  f" | écart à GC16 {r[6]:+.2f} ± {r[7]:.2f}, trace {r[8]:+.2f} | charge {charge0} -> {show.ask('charge')}", flush=True)
            cv2.imwrite(f"/tmp/ink-view-{colour}-{mode}.png", np.clip(np.nan_to_num(after) * 17, 0, 255).astype(np.uint8))
        flash(0, 1)
        cv2.imwrite(f"/tmp/ink-view-{colour}-ref.png", np.clip(np.nan_to_num(reference[-1]) * 17, 0, 255).astype(np.uint8))
    finally: show.close(); cam.close()
