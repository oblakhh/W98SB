#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 W98SB contributors
"""dosvm.py - run DOS programs under FreeDOS in a throwaway QEMU, with sound.

    tools/qemu/dosvm.py OUTDIR --copy SRC[=DESTDIR] ... --config FILE --autoexec FILE
        [--sound sb16|ac97|hda|none] [--seconds N] [--shot-every S]
        [--keys "T:key key ...;T:key ..."] [--trace PATTERN] [--mem MB]

Builds a 256 MB FAT16 disk in OUTDIR with FreeDOS 1.3's kernel and FreeCOM
(kept in build/dos/freedos/, fetched once from ibiblio), the given
FDCONFIG.SYS and AUTOEXEC.BAT (written with CR LF) and the copied files
(SRC a file or a directory; DESTDIR a DOS directory, default the root), boots
it through GRUB's freedos loader on an i440FX PC, records the sound device's
output to OUTDIR/out.wav, takes a screendump every --shot-every seconds
(OUTDIR/shotNNN.png), sends the --keys at their times (seconds after start;
QEMU sendkey names), quits after --seconds and copies the disk's *.TXT/*.LOG
files back to OUTDIR/files/. --trace passes QEMU trace events (e.g.
'sb16_*' or 'ac97_*') into OUTDIR/trace.log.

Nothing here runs a DOS program on the host: everything runs in the guest.
Needs qemu-system-i386, grub-mkrescue, xorriso, sfdisk, mkfs.fat, mtools,
curl, unzip, python3 with Pillow.
"""
import argparse, os, shutil, socket, subprocess, sys, time

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
FD = os.path.join(REPO, "build", "dos", "freedos")
URL = "https://www.ibiblio.org/pub/micro/pc-stuff/freedos/files/repositories/1.3/base"


def run(cmd, **kw):
    kw.setdefault("check", True)
    return subprocess.run(cmd, **kw)


def freedos():
    os.makedirs(FD, exist_ok=True)
    for p in ("kernel", "freecom"):
        z = os.path.join(FD, p + ".zip")
        if not os.path.exists(z):
            run(["curl", "-sSfL", "-o", z, "%s/%s.zip" % (URL, p)])
    x = os.path.join(FD, "x", "BIN")
    if not (os.path.exists(os.path.join(x, "KERNL386.SYS")) and os.path.exists(os.path.join(x, "COMMAND.COM"))):
        shutil.rmtree(os.path.join(FD, "x"), ignore_errors=True)
        run(["unzip", "-q", "-o", os.path.join(FD, "kernel.zip"), "BIN/KERNL386.SYS", "-d", os.path.join(FD, "x")])
        run(["unzip", "-q", "-o", os.path.join(FD, "freecom.zip"), "BIN/COMMAND.COM", "-d", os.path.join(FD, "x")])
    return x


def crlf(path):
    data = open(path, "rb").read().replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
    return data


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("--copy", action="append", default=[])
    ap.add_argument("--config", required=True)
    ap.add_argument("--autoexec", required=True)
    ap.add_argument("--sound", default="sb16", choices=["sb16", "ac97", "hda", "none"])
    ap.add_argument("--seconds", type=float, default=60)
    ap.add_argument("--shot-every", type=float, default=2)
    ap.add_argument("--keys", default="")
    ap.add_argument("--keys-start", default="", choices=["", "blue"],
                    help="key times count from the first screendump that is mostly blue "
                         "(a text-mode setup program's background) instead of from start")
    ap.add_argument("--trace", default="")
    ap.add_argument("--mem", type=int, default=64)
    ap.add_argument("--machine", default="pc", choices=["pc", "q35"],
                    help="pc: i440FX/PIIX3; q35: ICH9 with an LPC bridge at 00:1F.0")
    a = ap.parse_args()

    out = os.path.abspath(a.out)
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(os.path.join(out, "iso", "boot", "grub"))
    os.makedirs(os.path.join(out, "files"))
    x = freedos()
    with open(os.path.join(out, "iso", "boot", "grub", "grub.cfg"), "w") as f:
        f.write("set timeout=0\ninsmod part_msdos\ninsmod fat\ninsmod freedos\n"
                "set root=(hd0,msdos1)\nfreedos /KERNEL.SYS\nboot\n")
    run(["grub-mkrescue", "-d", "/usr/lib/grub/i386-pc", "-o", os.path.join(out, "grub.iso"),
         os.path.join(out, "iso")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    disk = os.path.join(out, "disk.img")
    size_mb = 256
    with open(disk, "wb") as f:
        f.truncate(size_mb << 20)
    run(["sfdisk", "-q", disk], input=b"start=2048, type=6, bootable\n")
    run(["mkfs.fat", "-F", "16", "--offset", "2048", "-h", "2048", "-g", "16/63", "-n", "DOSVM",
         disk, str(size_mb * 1024 - 1024)], stdout=subprocess.DEVNULL)
    img = disk + "@@1M"
    stage = os.path.join(out, "stage")
    os.makedirs(stage)
    shutil.copy(os.path.join(x, "KERNL386.SYS"), os.path.join(stage, "KERNEL.SYS"))
    shutil.copy(os.path.join(x, "COMMAND.COM"), os.path.join(stage, "COMMAND.COM"))
    cfg = crlf(a.config)
    if b"SHELL=" not in cfg.upper():
        cfg += b"SHELL=C:\\COMMAND.COM C:\\ /E:1024 /P=C:\\AUTOEXEC.BAT\r\n"
    open(os.path.join(stage, "FDCONFIG.SYS"), "wb").write(cfg)
    open(os.path.join(stage, "AUTOEXEC.BAT"), "wb").write(crlf(a.autoexec))
    run(["mcopy", "-i", img] + [os.path.join(stage, n) for n in os.listdir(stage)] + ["::"])
    for c in a.copy:
        src, _, dest = c.partition("=")
        dest = dest.strip("\\/").upper()
        if dest:
            run(["mmd", "-i", img, "::" + dest], stderr=subprocess.DEVNULL, check=False)
        if os.path.isdir(src):
            names = [os.path.join(src, n) for n in sorted(os.listdir(src))
                     if os.path.isfile(os.path.join(src, n))]
        else:
            names = [src]
        if names:
            run(["mcopy", "-o", "-i", img] + names + ["::" + (dest + "/" if dest else "")])

    mon = os.path.join(out, "mon.sock")
    wav = os.path.join(out, "out.wav")
    q = ["qemu-system-i386", "-machine", a.machine + (",accel=kvm" if os.access("/dev/kvm", os.W_OK) else ""),
         "-smp", "1", "-m", str(a.mem), "-nodefaults", "-vga", "std", "-display", "none",
         "-drive", "file=%s,format=raw,if=ide,index=0" % disk,
         "-drive", "file=%s,format=raw,if=ide,index=2,media=cdrom" % os.path.join(out, "grub.iso"),
         "-boot", "d", "-monitor", "unix:%s,server,nowait" % mon]
    if a.sound != "none":
        q += ["-audiodev", "wav,id=snd,path=%s" % wav]
        q += {"sb16": ["-device", "sb16,audiodev=snd"],
              "ac97": ["-device", "AC97,audiodev=snd"],
              "hda": ["-device", "ich9-intel-hda" if a.machine == "q35" else "intel-hda",
                      "-device", "hda-output,audiodev=snd"]}[a.sound]
    if a.trace:
        q += ["-trace", "enable=%s,file=%s" % (a.trace, os.path.join(out, "trace.log"))]
    log = open(os.path.join(out, "qemu.log"), "w")
    p = subprocess.Popen(["nice", "-n", "19"] + q, stdout=log, stderr=log)
    for _ in range(100):
        if os.path.exists(mon):
            break
        time.sleep(0.1)
    s = socket.socket(socket.AF_UNIX)
    s.connect(mon)
    s.settimeout(1)

    def cmd(c):
        s.sendall((c + "\n").encode())
        time.sleep(0.15)
        try:
            s.recv(65536)
        except OSError:
            pass

    keys = []
    for part in [k for k in a.keys.split(";") if k.strip()]:
        t, _, ks = part.partition(":")
        keys.append((float(t), ks.split()))
    keys.sort()
    t0 = time.time()
    nshot = 0
    next_shot = 0.0
    tk = None if a.keys_start else t0           # time base of the keys

    def mostly_blue(path):
        try:
            from PIL import Image
            im = Image.open(path).convert("RGB").resize((80, 50))
            px = list(im.getdata())
            return sum(1 for r, g, b in px if b > 120 and r < 80 and g < 80) > len(px) * 0.3
        except Exception:
            return False

    while time.time() - t0 < a.seconds and p.poll() is None:
        now = time.time() - t0
        while tk is not None and keys and keys[0][0] <= time.time() - tk:
            for k in keys.pop(0)[1]:
                cmd("sendkey " + k)
                time.sleep(0.1)
        if now >= next_shot:
            ppm = os.path.join(out, "shot%03d.ppm" % nshot)
            cmd("screendump " + ppm)
            if tk is None and a.keys_start == "blue":
                time.sleep(0.2)
                if mostly_blue(ppm):
                    tk = time.time()
                    print("dosvm: blue screen at %.1f s, keys start" % (tk - t0), flush=True)
            nshot += 1
            next_shot += a.shot_every
        time.sleep(0.05)
    cmd("quit")
    p.wait(timeout=20)
    try:
        from PIL import Image
        for n in sorted(os.listdir(out)):
            if n.endswith(".ppm"):
                pp = os.path.join(out, n)
                try:
                    Image.open(pp).save(pp[:-4] + ".png")
                    os.remove(pp)
                except Exception:
                    pass
    except ImportError:
        pass
    lst = subprocess.run(["mdir", "-b", "-/", "-i", img, "::"], capture_output=True, text=True).stdout.split()
    for path in lst:
        if path.upper().endswith((".TXT", ".LOG")):
            dst = os.path.join(out, "files", path.replace("::/", "").replace("/", "_"))
            subprocess.run(["mcopy", "-o", "-i", img, path, dst], stderr=subprocess.DEVNULL)
    shutil.rmtree(stage, ignore_errors=True)
    print("dosvm: %d shots, wav %s, files %s" % (nshot, wav if os.path.exists(wav) else "-",
                                                 ", ".join(sorted(os.listdir(os.path.join(out, "files"))))))


if __name__ == "__main__":
    main()
