"""Keeping files on the USB stick: nothing is written without a yes, files last until the next
start, by BIOS and by UEFI, and still when a newer PicOS is written to the stick.
Needs qemu-system-x86, ovmf, mtools and dosfstools."""
import hashlib, os, re, shutil, subprocess, sys, tempfile
from pathlib import Path

from test_9_disc import ISO, Machine

FIRST = 256 << 20


def session(folder, stick, uefi, steps):
    """Starts PicOS from the stick, sends each command and waits for its answer, then switches off."""
    bus = "usb.0" if uefi else "ehci.0"
    m = Machine(folder, [*([] if uefi else ["-device", "usb-ehci,id=ehci"]), "-drive", f"if=none,id=stick,format=raw,file={stick}",
                         "-device", f"usb-storage,bus={bus},drive=stick,bootindex=0"], uefi=uefi)
    try:
        seen = [m.wait_serial("~% ")]
        for command, wanted in steps:
            m.serial.sendall(command.encode() + b"\n")
            seen.append(m.wait_serial(wanted))
        m.serial.sendall(b"\nswitch-off\n")
        m.process.wait(30)
        return seen
    finally:
        if m.process.poll() is None:
            m.close()


def digest(path):
    with open(path, "rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def check(uefi):
    kind = "UEFI" if uefi else "BIOS"
    with tempfile.TemporaryDirectory() as tmp:
        stick = Path(tmp, "stick.img")
        shutil.copy(ISO, stick)
        os.truncate(stick, 1 << 30)
        new = digest(stick)
        session(tmp, stick, uefi, [("stick", "Type yes: "), ("no", "Nothing was changed.")])
        assert digest(stick) == new, "the stick changed without a yes"

        session(tmp, stick, uefi, [("mkdir -p '/mnt/a b'; echo made before > '/mnt/a b/one.txt'; stick", "Type yes: "), ("yes", "Done. "),
                                   ("echo made after > /mnt/two.txt; stick; expr 1800 - 36", "1764")])
        with open(stick, "rb") as f, open(ISO, "rb") as g:
            now, before = f.read(ISO.stat().st_size), g.read()
        assert now[:478] + now[494:] == before[:478] + before[494:], "PicOS itself changed"
        listing = subprocess.run(["fdisk", "-l", stick], capture_output=True, text=True, check=True).stdout
        assert re.search(r"img3 +524288 .* c W95 FAT32", listing), listing
        part = Path(tmp, "part.img")

        def outside():
            """Another computer finds the files, and nothing wrong with the disk."""
            with open(stick, "rb") as f, open(part, "wb") as g:
                f.seek(FIRST)
                shutil.copyfileobj(f, g, 1 << 20)
            fsck = subprocess.run(["/usr/sbin/fsck.fat", "-n", part], capture_output=True, text=True)
            assert fsck.returncode == 0, fsck.stdout + fsck.stderr
            for name, text in (("a b/one.txt", "made before\n"), ("two.txt", "made after\n")):
                assert subprocess.run(["mtype", "-i", part, "::" + name], capture_output=True, text=True).stdout == text, name

        outside()
        seen = session(tmp, stick, uefi, [("cat '/mnt/a b/one.txt' /mnt/two.txt; expr 1800 - 36", "1764")])
        assert "kept on this USB stick" in seen[0], seen[0]
        assert "made before" in seen[1] and "made after" in seen[1], seen[1]

        with open(stick, "r+b") as f:  # a newer PicOS comes with a partition table of its own
            f.write(ISO.read_bytes())
        seen = session(tmp, stick, uefi, [("stick", "Type yes: "), ("yes", "Done. "), ("cat /mnt/two.txt; expr 1800 - 36", "1764")])
        assert "files on it that PicOS kept before" in seen[1] and "made after" in seen[3], seen
        outside()

        # A stick with somebody else's partition is left alone
        with open(stick, "r+b") as f:
            f.write(ISO.read_bytes())
            f.seek(478)
            f.write(bytes([0, 0, 0, 0, 0x83, 0, 0, 0]) + (600000).to_bytes(4, "little") + (100000).to_bytes(4, "little"))
        theirs = digest(stick)
        session(tmp, stick, uefi, [("stick", "leaves it alone")])
        assert digest(stick) == theirs, "somebody else's stick changed"
    return f"PASS stick, {kind}: asked first, files kept, and kept under a newer PicOS; other partitions left alone"


if __name__ == "__main__":
    from concurrent.futures import ThreadPoolExecutor
    with ThreadPoolExecutor() as pool:
        for line in pool.map(check, (False, True)):
            print(line)
