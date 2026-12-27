"""Le banc d'essai de l'encre, côté PC : la liseuse (ink.c), la caméra, et les séquences (trames B, W, '.')."""
import fcntl, subprocess, threading, time, pathlib
import numpy as np, cv2

HERE = pathlib.Path(__file__).parent
DU, GC16, GL16, GLR16, A2, OURS = 1, 2, 3, 4, 6, 8


class Ink:
    script = "start.sh"

    def __init__(self):
        self.alone = open("/tmp/ink.lock", "w") # un seul essai à la fois sur la liseuse
        fcntl.flock(self.alone, fcntl.LOCK_EX | fcntl.LOCK_NB)
        self.p = subprocess.Popen([str(HERE / self.script)], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        first = self.line()
        assert first == "ready", first
        self.start()

    def start(self):
        self.w, self.h, self.temp = self.info()

    def line(self):
        return self.p.stdout.readline().decode().strip()

    def send(self, text, data=b""):
        self.p.stdin.write(text.encode() + b"\n" + data)
        self.p.stdin.flush()

    def ask(self, text, data=b""):
        self.send(text, data)
        answer = self.line()
        assert answer, "la liseuse ne répond plus"
        return answer

    def info(self):
        return [int(v) for v in self.ask("info").split()]

    def fill(self, x, y, w, h, v):
        self.send(f"fill {x} {y} {w} {h} {v}")

    def image(self, a):
        assert a.shape == (self.h, self.w)
        self.ask("image", a.astype(np.uint8).tobytes())

    def code(self, x, y, w, h, c):
        self.send(f"code {x} {y} {w} {h} {c}")

    def codes(self, a):
        assert a.shape == (self.h, self.w)
        self.ask("codes", a.astype(np.uint8).tobytes())

    def update(self, mode, flash=0, box=None):
        x, y, w, h = box or (0, 0, self.w, self.h)
        return int(self.ask(f"update {x} {y} {w} {h} {mode} {flash}"))

    def states(self):
        self.send("states")
        n = self.w * self.h
        return np.frombuffer(self.p.stdout.read(n), np.uint8).reshape(self.h, self.w)

    def wave(self, table):
        """table : {(avant, voulu): "BBWW."} ; toutes finissent ensemble, une trame vide à la fin."""
        frames = max(len(s) for s in table.values()) + 1
        lut = np.zeros((frames, 1024), np.uint8)
        for (before, after), s in table.items():
            for i, c in enumerate(s):
                lut[frames - 1 - len(s) + i, before * 32 + after] = ".BW".index(c)
        lut = lut.reshape(frames, 256, 4)
        packed = lut[:, :, 0] | lut[:, :, 1] << 2 | lut[:, :, 2] << 4 | lut[:, :, 3] << 6
        self.ask(f"wave {frames}", packed.astype(np.uint8).tobytes())

    def close(self):
        if self.p.poll() is None:
            self.send("quit")
            self.p.wait(10)


class Camera:
    W, H = 1920, 1440

    def __init__(self, device="/dev/video0", colour=False):
        """colour : en bleu, vert, rouge, à 20 images par seconde ; sinon en gris, à 60."""
        self.shape = (self.H, self.W, 3) if colour else (self.H, self.W)
        def control(c): subprocess.run(["v4l2-ctl", "-d", device, "-c", c], check=False, stderr=subprocess.DEVNULL)
        for c in ("focus_automatic_continuous=0", f"focus_absolute={self.focus()}", "white_balance_automatic=0", "white_balance_temperature=5500"): control(c)
        self.p = subprocess.Popen(
            ["ffmpeg", "-loglevel", "error", "-f", "v4l2", "-input_format", "mjpeg", "-framerate", "60",
             "-video_size", f"{self.W}x{self.H}", "-i", device,
             *(["-r", "20", "-pix_fmt", "bgr24"] if colour else ["-pix_fmt", "gray"]), "-f", "rawvideo", "-"],
            stdout=subprocess.PIPE, bufsize=0)
        self.frames, self.keep, self.lock, self.count = [], 8, threading.Lock(), 0
        threading.Thread(target=self.read, daemon=True).start()
        while self.count < 60: time.sleep(0.05)

    FOCUS = pathlib.Path("/tmp/ink-focus") # réglée par focus.py

    def focus(self):
        return self.FOCUS.read_text().strip() if self.FOCUS.exists() else "50"

    def read(self):
        n = int(np.prod(self.shape))
        while True:
            buffer = bytearray()
            while len(buffer) < n:
                part = self.p.stdout.read(n - len(buffer))
                if not part: return
                buffer += part
            with self.lock:
                self.frames.append((time.monotonic(), np.frombuffer(buffer, np.uint8).reshape(self.shape)))
                self.frames = self.frames[-self.keep:]
                self.count += 1

    def photo(self, n=24):
        """La moyenne de n images prises à partir de maintenant."""
        start, total, seen = self.count, None, self.count
        while seen < start + n + 3:
            with self.lock: count, last = self.count, self.frames[-1][1]
            if count > seen:
                seen = count
                if count > start + 3: total = last.astype(np.float32) if total is None else total + last
                kept = getattr(self, "_kept", 0) + (count > start + 3); self._kept = kept
            else:
                time.sleep(0.004)
        result = total / self._kept
        self._kept = 0
        return result

    def film(self, action, seconds):
        """Toutes les images pendant action() et après, avec leur heure depuis le début de l'action."""
        with self.lock: self.keep = 400
        start = time.monotonic(); result = action()
        time.sleep(max(0, start + seconds - time.monotonic()))
        with self.lock: frames, self.keep = [(t - start, f) for t, f in self.frames if t > start - 0.1], 8
        return result, frames

    def close(self):
        self.p.kill()
