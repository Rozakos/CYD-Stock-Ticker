"""Runs the emulator build of the firmware in QEMU. See README.md.

    python3 sim/emulator/emulator.py "log tls. connected" "shot list" "tap 160 50" "wait 5" "shot chart" "mem"

Steps: log <regex>          wait until the serial log shows it (60 s at most)
       wait <seconds>       shot <name>     picture of the screen, build/<name>.png
       tap <x> <y>          mem             memory and stack left
       get <path>           post <path> <form>     the ticker's own web page
       restart
"""
import base64, os, re, socket, subprocess, sys, tempfile, time, threading, urllib.request
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / ".pio/build/emulator"
OUT = Path(__file__).resolve().parent / "build"
PACKAGES = Path(os.environ.get("PLATFORMIO_CORE_DIR", Path.home() / ".platformio")) / "packages"
FLASH_SIZE = 4 << 20


def flash_image():
    """The 4 MB as they are on a board that was just flashed over USB."""
    image = bytearray(b"\xff" * FLASH_SIZE)
    boot_app0 = PACKAGES / "framework-arduinoespressif32/tools/partitions/boot_app0.bin"
    for at, file in ((0x1000, BUILD / "bootloader.bin"), (0x8000, BUILD / "partitions.bin"),
                     (0xE000, boot_app0), (0x10000, BUILD / "firmware.bin")):
        data = file.read_bytes()
        image[at:at + len(data)] = data
    return image


class Board:
    """An emulated ticker. `flash` is its 4 MB, by default a new board's."""

    def __init__(self, flash=None, web_port=8061):
        OUT.mkdir(exist_ok=True)
        self.web = f"http://127.0.0.1:{web_port}"
        self.log, self.memory = "", {}
        self._screen, self._picture = Image.new("RGB", (320, 240)), threading.Event()
        self._flash = Path(tempfile.mkstemp(suffix=".flash")[1])
        self._flash.write_bytes(flash or flash_image())
        serial = socket.create_server(("127.0.0.1", 0))
        self._qemu = subprocess.Popen(
            [os.environ.get("QEMU", "qemu-system-xtensa"), "-machine", "esp32", "-display", "none",
             "-monitor", "none", "-drive", f"file={self._flash},if=mtd,format=raw",
             # A busy PC would set them off.
             "-global", "driver=timer.esp32.timg,property=wdt_disable,value=true",
             "-nic", f"user,model=open_eth,hostfwd=tcp:127.0.0.1:{web_port}-:80",
             "-serial", f"tcp:127.0.0.1:{serial.getsockname()[1]}"], stdout=subprocess.DEVNULL)
        serial.settimeout(20)
        self._serial = serial.accept()[0]
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        with self._serial.makefile("rb") as lines:
            for line in lines:
                if line.startswith(b"@P "):
                    self._pixels(line)
                elif line.startswith(b"@E"):
                    self._picture.set()
                else:
                    text = line.decode("utf-8", "replace").rstrip()
                    if text.startswith("@M"):
                        self.memory = {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", text)}
                    self.log += text + "\n"

    def _pixels(self, line):
        # Two tasks share the serial line: a log line can end up inside a row.
        try:
            _, x, y, w, data = line.split(b" ", 4)
            data = base64.b64decode(data.strip(), validate=True)
            for i in range(int(w)):
                v = data[2 * i] | data[2 * i + 1] << 8
                self._screen.putpixel((int(x) + i, int(y)),
                                      ((v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31))
        except (ValueError, IndexError):
            pass

    def _send(self, text):
        self._serial.sendall(text.encode() + b"\n")

    def wait_log(self, pattern, seconds=60, since=0):
        end = time.time() + seconds
        while not re.search(pattern, self.log[since:]):
            if time.time() > end:
                raise TimeoutError(f"not in the log after {seconds} s: {pattern}")
            time.sleep(0.1)

    def mem(self):
        self.memory = {}
        self._send("M")
        end = time.time() + 20
        while not self.memory and time.time() < end:
            time.sleep(0.05)
        return self.memory

    def shot(self, name):
        self._picture.clear()
        self._send("S")
        if not self._picture.wait(30):
            raise TimeoutError("no picture")
        self._screen.resize((640, 480), Image.NEAREST).save(OUT / f"{name}.png")
        return self._screen.copy()

    def tap(self, x, y):
        self._send(f"T {x} {y}")
        time.sleep(0.35)
        self._send("U")
        time.sleep(0.6)

    def get(self, path, form=None):
        """Status and body. A settings save takes seconds here, so be patient."""
        data = form.encode() if form is not None else None
        try:
            with urllib.request.urlopen(self.web + path, data, timeout=60) as r:
                return r.status, r.read()
        except urllib.error.HTTPError as e:
            return e.code, e.read()

    def restart(self):
        self._send("R")

    def stop(self):
        """Switches the board off and returns its flash."""
        self._qemu.terminate()
        self._qemu.wait(10)
        flash = self._flash.read_bytes()
        self._flash.unlink()
        return flash


def run(board, step):
    verb, _, rest = step.partition(" ")
    if verb == "log":       board.wait_log(rest)
    elif verb == "wait":    time.sleep(float(rest))
    elif verb == "shot":    board.shot(rest)
    elif verb == "tap":     board.tap(*map(int, rest.split()))
    elif verb == "mem":     print(board.mem())
    elif verb == "restart": board.restart()
    elif verb in ("get", "post"):
        path, _, form = rest.partition(" ")
        status, body = board.get(path, form if verb == "post" else None)
        print(verb, path, status, len(body), "bytes")
    else:
        raise SystemExit(f"unknown step: {step}\n{__doc__}")


if __name__ == "__main__":
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    b = Board()
    try:
        for s in sys.argv[1:]:
            run(b, s)
    finally:
        b.stop()
        (OUT / "serial.log").write_text(b.log)
