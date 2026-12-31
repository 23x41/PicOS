"""picos.iso boots by itself in QEMU, as a CD and as a USB stick, on BIOS and UEFI PCs, and
Doom runs there with sound. The UEFI PC has no VGA, PS/2 keyboard or Sound Blaster: only a
framebuffer, USB and Intel's HD Audio. Needs qemu-system-x86 and ovmf."""
import array, os, shutil, socket, subprocess, sys, tempfile, time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from PIL import Image, ImageChops

SLOW = float(os.environ.get("PICOS_SLOW", 1))  # multiplies timeouts, for a busy computer

ISO = Path(__file__).resolve().parent.parent / "dist" / ("picos-full.iso" if "full" in sys.argv[1:] else "picos.iso")


class Machine:
    def __init__(self, tmp, drive, serial=True, uefi=False):
        self.tmp = Path(tmp)
        kind = ["qemu-system-i386", "-device", "sb16,audiodev=a"]
        if uefi:
            shutil.copy("/usr/share/OVMF/OVMF_VARS_4M.fd", self.tmp / "vars")
            kind = ["qemu-system-x86_64", "-machine", "q35,i8042=off", "-device", "intel-hda", "-device", "hda-output,audiodev=a",
                    "-drive", "if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd",
                    "-drive", f"if=pflash,format=raw,file={tmp}/vars",
                    "-device", "qemu-xhci,id=usb", "-device", "usb-kbd,bus=usb.0", "-device", "usb-mouse,bus=usb.0"]
        args = [*kind, "-display", "none", "-m", "256", *drive, "-no-reboot",
                "-audiodev", f"wav,id=a,path={tmp}/sound.wav,out.frequency=22050",
                "-monitor", f"unix:{tmp}/monitor,server,nowait", "-serial", f"unix:{tmp}/serial,server,nowait" if serial else "none"]
        self.process = subprocess.Popen(args)
        self.monitor = self.connect("monitor")
        self.serial = self.connect("serial") if serial else None

    def connect(self, name):
        end = time.time() + 10 * SLOW
        while True:
            s = socket.socket(socket.AF_UNIX)
            try:
                s.connect(str(self.tmp / name))
                s.settimeout(0.3)
                return s
            except OSError:
                assert time.time() < end and self.process.poll() is None, "QEMU did not start"
                time.sleep(0.1)

    def wait_serial(self, wanted, timeout=50):
        text, end = "", time.time() + timeout * SLOW
        while wanted not in text:
            assert time.time() < end, f"{wanted!r} never came: {text[-1500:]}"
            try:
                text += self.serial.recv(4096).decode("latin-1")
            except TimeoutError:
                pass
        return text

    def ask(self, command):
        self.monitor.sendall(command.encode() + b"\n")
        time.sleep(0.15)

    def type(self, text):
        for c in text:
            self.ask("sendkey " + {" ": "spc", "\n": "ret", "-": "minus"}.get(c, c))

    def screen(self, name):
        path = self.tmp / f"{name}.ppm"
        self.ask(f"screendump {path}")
        time.sleep(0.5)
        picture = Image.open(path).convert("RGB")
        if os.environ.get("SHOTS"):
            picture.save(f"{os.environ['SHOTS']}/disc-{name}.png")
        return picture

    def close(self):
        self.ask("quit")
        try:
            self.process.wait(10)
        except subprocess.TimeoutExpired:
            self.process.kill()


def same(a, b):
    """Equal, but for the blinking cursor."""
    box = ImageChops.difference(a, b).getbbox()
    return a.size == b.size and (not box or box[2] - box[0] <= 9 and box[3] - box[1] <= 16)


def cd():
    with tempfile.TemporaryDirectory() as tmp:
        m = Machine(tmp, ["-cdrom", str(ISO), "-boot", "d"])
        try:
            start = time.time()
            m.wait_serial("~% ")
            took = time.time() - start
            m.serial.sendall(b"uname -s; expr 1800 - 36; mount | grep -c 9p\n")
            text = m.wait_serial("1764")
            assert "Linux" in text, text
            time.sleep(2)
            m.screen("menu")
            m.type("q")  # leave the menu for the shell
            time.sleep(1)
            m.type("clear\n")
            time.sleep(1)
            before = m.screen("clear").crop((0, 0, 720, 16))
            m.type("doom -warp 1 1\n")
            time.sleep(8)
            game = m.screen("doom")
            colours = len(game.getcolors(1 << 20))
            assert colours > 30, f"no game picture: {game.size}, {colours} colours"
            m.ask("sendkey f10")
            time.sleep(0.5)
            m.type("y")
            time.sleep(1.5)
            m.type("clear\n")
            time.sleep(1)
            after = m.screen("after").crop((0, 0, 720, 16))
            assert same(before, after), "the text screen came back damaged"
        finally:
            m.close()
        peak = loudest(tmp)
        assert peak > 500, f"no sound, peak {peak}"
        return f"PASS CD: shell after {took:.1f}s, Doom drew {colours} colours, sound peak {peak}, quit cleanly"


def usb():
    with tempfile.TemporaryDirectory() as tmp:
        stick = shutil.copy(ISO, tmp)
        m = Machine(tmp, ["-device", "usb-ehci", "-drive", f"if=none,id=stick,format=raw,file={stick}",
                          "-device", "usb-storage,drive=stick,bootindex=0"])
        try:
            m.wait_serial("~% ")
        finally:
            m.close()
        return "PASS USB stick: reached the shell"


def loudest(tmp):
    # QEMU does not always finish the WAV header, so skip its 44 bytes.
    raw = Path(tmp, "sound.wav").read_bytes()[44:]
    return max(map(abs, array.array("h", raw[:len(raw) // 2 * 2])), default=0)


def uefi(drive):
    with tempfile.TemporaryDirectory() as tmp:
        disc = shutil.copy(ISO, tmp)
        m = Machine(tmp, ["-cdrom", disc] if drive == "CD" else
                    ["-drive", f"if=none,id=stick,format=raw,file={disc}", "-device", "usb-storage,bus=usb.0,drive=stick,bootindex=0"],
                    uefi=True)
        try:
            start = time.time()
            m.wait_serial("~% ")
            took = time.time() - start
            m.serial.sendall(b"cat /proc/fb; expr 1800 - 36\n")
            text = m.wait_serial("1764")
            assert "EFI VGA" in text, text
            time.sleep(2)
            m.type("q")
            time.sleep(1)
            m.type("clear\n")
            time.sleep(1)
            before = m.screen(f"uefi-{drive}-clear")
            m.type("doom -warp 1 1\n")
            time.sleep(8)
            colours = len(m.screen(f"uefi-{drive}-doom").getcolors(1 << 20))
            assert colours > 30, f"no game picture: {colours} colours"
            m.ask("sendkey f10")
            time.sleep(0.5)
            m.type("y")
            time.sleep(1.5)
            m.type("clear\n")
            time.sleep(1)
            top = (0, 0, before.width, 16)
            assert same(before.crop(top), m.screen(f"uefi-{drive}-after").crop(top)), "the text screen came back damaged"
            m.type("desktop\n")
            time.sleep(4)
            still = m.screen(f"uefi-{drive}-desktop")
            assert len(still.getcolors(1 << 20)) >= 8, "no desktop"
            m.ask("mouse_move 60 40")
            assert still.tobytes() != m.screen(f"uefi-{drive}-moved").tobytes(), "the USB mouse does nothing"
        finally:
            m.close()
        peak = loudest(tmp)
        assert peak > 500, f"no sound, peak {peak}"
        return f"PASS UEFI, from a {drive}: shell after {took:.1f}s, Doom with sound (peak {peak}), desktop, USB keyboard and mouse"


def no_serial():
    """No serial port: the screen must not fill with init's complaints."""
    with tempfile.TemporaryDirectory() as tmp:
        m = Machine(tmp, ["-cdrom", str(ISO), "-boot", "d"], serial=False)
        try:
            time.sleep(20)
            first = m.screen("noserial")
            time.sleep(4)
            m.ask("sendkey shift")
            second = m.screen("noserial2")
            assert same(first, second), "the screen keeps changing"
            assert len(first.getcolors(1 << 20)) > 1, "blank screen"
        finally:
            m.close()
        return "PASS no serial port: screen stays quiet"


if __name__ == "__main__":
    with ThreadPoolExecutor() as pool:
        for line in pool.map(lambda f: f(), (cd, usb, no_serial, lambda: uefi("CD"), lambda: uefi("stick"))):
            print(line)
