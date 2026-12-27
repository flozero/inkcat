"""Des centaines de carrés à la fois : chacun part d'un gris, prend sa propre séquence, et la caméra dit où il arrive.
Un niveau : 1/15 de l'écart noir - blanc de GC16, carré par carré."""
import numpy as np, cv2, time
from ink import *
from calibrate import calibrate

class Bench:
    CELL, MARGIN = 60, 16

    def __init__(self, path="/tmp/ink-H.npy", rest=1.5):
        self.cam, self.ink, self.rest = Camera(), Ink(), rest
        self.H, error = calibrate(self.ink, self.cam, path)
        assert error < 3, "caméra ou liseuse bougée"
        c = self.CELL
        corners = lambda x, y, m: cv2.perspectiveTransform(np.array([[[x + m, y + m], [x + c - m, y + m], [x + c - m, y + c - m], [x + m, y + c - m]]], float), self.H)[0]
        self.cells, self.masks = [], []
        for y in range(120, self.ink.h - c - 20, c):
            for x in range(20, self.ink.w - c - 10, c):
                whole = corners(x, y, -4)
                if whole.min() < 4 or whole[:, 0].max() > self.cam.W - 5 or whole[:, 1].max() > self.cam.H - 5: continue
                q = corners(x, y, self.MARGIN)
                self.cells.append((x, y)); self.masks.append((int(np.ceil(q[:, 0].min())), int(q[:, 0].max()), int(np.ceil(q[:, 1].min())), int(q[:, 1].max())))
        self.n = len(self.cells)
        # La coque de la liseuse, à côté de l'écran : elle ne change pas, elle donne l'exposition de chaque photo.
        edge = cv2.perspectiveTransform(np.array([[[1264, 700], [1264, 900]]], float), self.H)[0]
        x = int(edge[:, 0].min()) - 90
        self.shell = (x - 60, x, int(edge[0, 1]), int(edge[1, 1]))
        self.rng = np.random.default_rng(1)
        kept = pathlib.Path("/tmp/ink-levels.npz")
        if kept.exists() and time.time() - kept.stat().st_mtime < 5400:
            d = np.load(kept)
            if d["black"].shape == (self.n,) and np.abs(d["masks"] - np.array(self.masks)).max() <= 1:
                self.black, self.white, self.tone = d["black"], d["white"], d["tone"]
                # La lumière de la pièce a pu changer : une page au hasard remet l'échelle entière (gain et décalage).
                g = self.rng.integers(0, 16, self.n); self.show(g); time.sleep(self.rest)
                gain, offset, left = self.rescale(g)
                print(f"échelle gardée : gain {gain:.3f}, décalage {offset:+.2f}, reste {left:.2f}", flush=True)
                if left < 0.6 and 0.8 < gain < 1.25: return
        self.levels()
        np.savez(kept, black=self.black, white=self.white, tone=self.tone, masks=np.array(self.masks))

    def rescale(self, g):
        """L'écran montre les gris g en GC16 : l'échelle suit la lumière de la pièce. Rend le gain, le décalage, le reste."""
        m = self.measure(); gain, offset = np.polyfit(self.tone[g], m, 1)
        span = (self.white - self.black) / 15
        self.black, self.white = self.black + offset * span, self.black + (offset + 15 * gain) * span
        return gain, offset, ((m - offset) / gain - self.tone[g]).std()

    def raw(self, n=20):
        p = self.cam.photo(n)
        x0, x1, y0, y1 = self.shell
        return np.array([p[c:d, a:b].mean() for a, b, c, d in self.masks]) / p[y0:y1, x0:x1].mean()

    def show(self, greys, mode=GC16, flash=1):
        for (x, y), g in zip(self.cells, greys): self.ink.fill(x, y, self.CELL, self.CELL, int(g) * 17)
        return self.ink.update(mode, flash)

    def codes(self, codes):
        for (x, y), c in zip(self.cells, codes): self.ink.code(x, y, self.CELL, self.CELL, int(c))

    def tones(self, picture):
        """Une image de la caméra, en niveaux, carré par carré."""
        x0, x1, y0, y1 = self.shell
        v = np.array([picture[c:d, a:b].mean() for a, b, c, d in self.masks]) / picture[y0:y1, x0:x1].mean()
        return (v - self.black) / (self.white - self.black) * 15

    def levels(self):
        """Chaque carré voit les 16 gris de GC16 : son échelle, et le ton de chaque gris."""
        shift, all = self.rng.permutation(self.n) % 16, np.zeros((16, self.n))
        for k in range(16):
            g = (shift + k) % 16
            self.show(g); time.sleep(self.rest)
            all[g, np.arange(self.n)] = self.raw(12)
        self.black, self.white = all[0], all[15]
        unit = (all - self.black) / (self.white - self.black) * 15
        self.tone, self.spread = np.median(unit, 1), unit.std(1)
        print(self.n, "carrés ; GC16 :", self.tone.round(1), "bruit", self.spread.mean().round(2))

    def measure(self, n=20):
        return (self.raw(n) - self.black) / (self.white - self.black) * 15

    def close(self):
        try:
            self.ink.fill(0, 0, self.ink.w, self.ink.h, 255); self.ink.update(GC16, 1)
        finally:
            self.ink.close(); self.cam.close()
