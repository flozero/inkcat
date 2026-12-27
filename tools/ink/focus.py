"""La mise au point la plus nette sur l'écran, gardée pour ink.py."""
import subprocess, time, cv2, numpy as np
from ink import Camera
c = Camera()
def sharp(f):
    subprocess.run(["v4l2-ctl", "-d", "/dev/video0", "-c", f"focus_absolute={f}"]); time.sleep(0.45)
    p = c.photo(3)[100:850, 300:1180]
    return cv2.Laplacian(cv2.GaussianBlur(p, (0, 0), 1.2), cv2.CV_32F).var()
score = {f: sharp(f) for f in range(0, 101, 10)}
best = max(score, key=score.get)
for f in range(max(0, best - 9), min(100, best + 9) + 1, 3): score[f] = sharp(f)
best = max(score, key=score.get); Camera.FOCUS.write_text(str(best)); sharp(best)
print("focus", best, {k: round(float(v), 1) for k, v in sorted(score.items())})
p = c.photo(4); print("clair max", p[100:850, 300:1180].max()); cv2.imwrite("/tmp/ink-focus.png", cv2.resize(p, None, fx=.5, fy=.5).astype(np.uint8)); c.close()
