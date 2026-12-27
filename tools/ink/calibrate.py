"""Repère l'écran dans l'image de la caméra : 8 carrés noirs montrés un par un. Écrit la correspondance."""
import sys, time, numpy as np, cv2
from ink import *

# Les repères : 30 carrés noirs ; chacun clignote selon son numéro (en binaire), pour n'importe quel cadrage.
MARKS = [(x, y) for y in range(120, 1600, 280) for x in range(122, 1200, 255)]
HALF = 36

def calibrate(ink, cam, path):
    def show(chosen):
        ink.fill(0, 0, ink.w, ink.h, 255)
        for i in chosen: ink.fill(MARKS[i][0] - HALF, MARKS[i][1] - HALF, 2 * HALF, 2 * HALF, 0)
        ink.update(GC16, 1); time.sleep(0.6)
        p = cam.photo(8)
        return p.mean(2) if p.ndim == 3 else p # une caméra en couleur
    all = range(len(MARKS))
    white = show([]); full = np.clip(white - show(all), 0, None)
    bits = [white - show([i for i in all if (i + 1) >> k & 1]) for k in range(5)]
    n, labels, stats, centre = cv2.connectedComponentsWithStats((full > np.percentile(full, 99.5) * 0.5).astype(np.uint8))
    screen, seen = [], []
    for i in range(1, n):
        x, y, w, h, area = stats[i]
        if area < 300 or x < 3 or y < 3 or x + w > cam.W - 3 or y + h > cam.H - 3: continue
        inside = labels == i
        number = sum((bit[inside].mean() > full[inside].mean() / 2) << k for k, bit in enumerate(bits))
        if 1 <= number <= len(MARKS): screen.append(MARKS[number - 1]); seen.append(centre[i])
    assert len(seen) >= 6, f"{len(seen)} repères vus"
    screen, seen = np.array(screen, float), np.array(seen)
    H, _ = cv2.findHomography(screen, seen, cv2.RANSAC, 4)
    errors = np.abs(cv2.perspectiveTransform(screen[None], H)[0] - seen).max(1)
    print(f"{len(seen)} repères, erreur médiane {np.median(errors):.2f} px, max {errors.max():.2f}")
    np.save(path, H)
    return H, np.median(errors)

if __name__ == "__main__":
    cam = Camera(); ink = Ink()
    print("écran", ink.w, ink.h, "température", ink.temp)
    try: calibrate(ink, cam, sys.argv[1]); cv2.imwrite(sys.argv[1] + ".png", cam.photo())
    finally: ink.close(); cam.close()
