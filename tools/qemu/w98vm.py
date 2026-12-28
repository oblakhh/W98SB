#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 W98SB contributors
"""w98vm.py - the Windows 98 SE test VM of W98SB (docs/testing.md).

    w98vm.py golden [--base IMAGE]      make golden.img from the base image (once)
    w98vm.py run OUT [options]          one unattended test run, results in OUT
    w98vm.py start OUT [options]        the same VM left running (interactive)
    w98vm.py key OUT KEY [KEY ...]      QEMU sendkey names to a started VM
    w98vm.py type OUT TEXT              type plain text
    w98vm.py shot OUT FILE.png          screenshot of a started VM
    w98vm.py click OUT X Y [left|right|none]   move the mouse to that pixel of the
                                        screenshot and click there (default left)
    w98vm.py hmp OUT COMMAND            any monitor command
    w98vm.py stop OUT [--commit NAME]   quit a started VM, read C:\\SB\\RES back;
                                        --commit: its disk becomes $SBVM_DIR/NAME

Options of run/start:
    --stage DIR      files copied to C:\\SB (several allowed; RUN.TXT among them
                     drives the run, see win98/w98run/w98run.c)
    --vxd NAME       add "device=C:\\SB\\NAME" to SYSTEM.INI [386Enh] (several)
    --ini SEC:K=V    set a SYSTEM.INI entry (several), e.g. W98SB:Irq=7
    --ini-tail TEXT  end SYSTEM.INI with TEXT, without a line end
    --sound sb16|sb16-240|hda|none  QEMU's sb16 (220h/IRQ 5/DMA 1/5, or 240h/IRQ 10/
                     DMA 3/7) for Windows' own sound driver, or QEMU's Intel HD Audio
                     (ICH6, 8086:2668) for a WDM driver, writing OUT/out.wav
    --retrace dumb|precise  QEMU's VGA retrace bit (port 3DAh): dumb (QEMU's
                     default) flips on every read, precise follows a frame
    --pci BDF        hand a host PCI device to the guest (vfio-pci,host=BDF; the
                     device is bound to vfio-pci and /dev/vfio/<group> is yours).
                     Shut Windows down before "stop": a QEMU that quits with the
                     device's interrupt pending can upset the host's interrupt line
    --seconds N      give up after N seconds (default 240) and quit QEMU
    --shot-every S   screenshot period (default 10 s; OUT/shotNNN.png)
    --keys "T:key key;T:key"   sendkey at T seconds after start (key/MS holds it
                     that long: a game that reads the keyboard once a frame)
    --mem MB         default 256
    --golden NAME    the image a run starts from (default golden.img; golden-snd.img
                     has Windows' SB16 driver for QEMU's sb16 at 220h)
    --keep           reuse OUT/c.img as it is
    --keep-disk      run: leave OUT/c.img (640 MB) instead of deleting it

The VM: i440FX, KVM, 1 vCPU, std VGA, no network, nice 19. Disk C: is a raw
copy of golden.img (FAT32 at 1 MiB, edited with mtools while the VM is off).
The guest's WIN.INI runs C:\\SB\\W98RUN.EXE, which executes RUN.TXT and shuts
Windows down; QEMU exits and C:\\SB\\RES is copied to OUT/res. Port E9h output
(the VxD's log) lands in OUT/debugcon.log.

Images live in $SBVM_DIR (default: build/vm in the repository). The base image
is a Windows 98 SE installation you supply (not part of the repository):
$SBVM_BASE or --base (default $SBVM_DIR/win98-sb-base.qcow2), any format
qemu-img reads, C: one FAT32 partition starting at 1 MiB, a display driver that
runs on QEMU's std VGA without prompts, no sound driver. `golden` converts it to
a raw golden.img (MSDOS.SYS without boot menu and scan, WIN.INI run= for the
runner build/win98/W98RUN.EXE, so build that first) and never writes the base.
A second image with Windows' own SB16 driver for QEMU's sb16: `start` a VM with
--golden golden.img, install the driver, `stop --commit golden-snd.img`.
Needs qemu-system-x86_64 with KVM, qemu-img, mtools, setsid, python3 with
Pillow (screenshots).
"""
import argparse, os, shutil, socket, subprocess, sys, time

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
VMDIR = os.path.abspath(os.environ.get("SBVM_DIR", os.path.join(REPO, "build", "vm")))
BASE = os.environ.get("SBVM_BASE", os.path.join(VMDIR, "win98-sb-base.qcow2"))
GOLDEN = os.path.join(VMDIR, "golden.img")
RUNNER = os.path.join(REPO, "build", "win98", "W98RUN.EXE")
ENV = dict(os.environ, MTOOLS_SKIP_CHECK="1")


def run(cmd, **kw):
    kw.setdefault("check", True)
    kw.setdefault("env", ENV)
    return subprocess.run(cmd, **kw)


def mt(img):
    return img + "@@1M"


def mread(img, path):
    return run(["mtype", "-i", mt(img), "::" + path], capture_output=True).stdout


def mwrite(img, path, data, attr=None):
    tmp = os.path.join(VMDIR, ".mwrite.%d.tmp" % os.getpid())   # runs side by side
    open(tmp, "wb").write(data)
    if attr:
        run(["mattrib", "-i", mt(img), "-r", "-s", "-h", "::" + path], check=False, stderr=subprocess.DEVNULL)
    run(["mcopy", "-o", "-i", mt(img), tmp, "::" + path])
    if attr:
        run(["mattrib", "-i", mt(img)] + attr + ["::" + path])
    os.remove(tmp)


def ini_set(text, section, key, value, append=False):
    """Set key=value in [section] of an INI text (bytes, CR LF). append: add a
    further line (device=) unless that exact line exists."""
    lines = text.replace(b"\r\n", b"\n").split(b"\n")
    sec = b"[" + section.encode().lower() + b"]"
    line = key.encode() + b"=" + value.encode()
    start = end = None
    for i, l in enumerate(lines):
        if l.strip().lower() == sec:
            start = i
        elif start is not None and end is None and l.strip().startswith(b"["):
            end = i
    if start is None:
        lines += [b"[" + section.encode() + b"]", line, b""]
        return b"\r\n".join(lines)
    if end is None:
        end = len(lines)
    for i in range(start + 1, end):
        k = lines[i].split(b"=")[0].strip().lower()
        if k == key.encode().lower():
            if append:
                if lines[i].strip().lower() == line.lower():
                    return b"\r\n".join(lines)
                continue
            lines[i] = line
            return b"\r\n".join(lines)
    lines.insert(start + 1, line)
    return b"\r\n".join(lines)


def golden(a):
    base = a.base or BASE
    if not os.path.exists(base):
        sys.exit("missing %s (a Windows 98 SE image: --base, $SBVM_BASE; docs/testing.md \"The test bed\")" % base)
    if not os.path.exists(RUNNER):
        sys.exit("missing %s: run make first" % RUNNER)
    os.makedirs(VMDIR, exist_ok=True)
    tmp = GOLDEN + ".new"
    run(["qemu-img", "convert", "-O", "raw", base, tmp])
    ms = mread(tmp, "/MSDOS.SYS")
    for k, v in (("AutoScan", "0"), ("BootMenu", "0"), ("BootWarn", "0"), ("BootDelay", "0"), ("Logo", "0")):
        ms = ini_set(ms, "Options", k, v)
    mwrite(tmp, "/MSDOS.SYS", ms, ["+r", "+s", "+h"])
    wi = ini_set(mread(tmp, "/WINDOWS/WIN.INI"), "windows", "run", "C:\\SB\\W98RUN.EXE")
    mwrite(tmp, "/WINDOWS/WIN.INI", wi)
    run(["mmd", "-i", mt(tmp), "::/SB"], check=False, stderr=subprocess.DEVNULL)
    run(["mcopy", "-o", "-i", mt(tmp), RUNNER, "::/SB/"])
    os.replace(tmp, GOLDEN)
    print("w98vm: %s ready" % GOLDEN)


class Mon:
    def __init__(self, path):
        # QEMU creates the socket file a moment before it accepts connections
        # (more so under nice 19 on a busy host): retry for up to 10 s
        for i in range(100):
            self.s = socket.socket(socket.AF_UNIX)
            try:
                self.s.connect(path)
                break
            except (ConnectionRefusedError, FileNotFoundError):
                self.s.close()
                if i == 99:
                    raise
                time.sleep(0.1)
        self.s.settimeout(0.5)
        self.drain()

    def drain(self):
        out = b""
        try:
            while True:
                d = self.s.recv(65536)
                if not d:
                    break
                out += d
        except OSError:
            pass
        return out

    def cmd(self, c):
        self.s.sendall((c + "\n").encode())
        time.sleep(0.15)
        return self.drain()

    def send(self, c, wait=0.02):
        """a command whose answer nobody reads (the mouse's many small steps)"""
        self.s.sendall((c + "\n").encode())
        time.sleep(wait)
        try:
            self.s.setblocking(False)
            while self.s.recv(65536):
                pass
        except OSError:
            pass
        finally:
            self.s.settimeout(0.5)


def click(m, x, y, button):
    """The guest has a PS/2 mouse, which only moves relatively: into the top
    left corner first, then out to the pixel in steps of 2, which Windows 98
    does not accelerate (a step of 30 moves the pointer further than 30)."""
    for _ in range(60):
        m.send("mouse_move -30 -30")
    time.sleep(0.2)
    cx = cy = 0
    while cx < x or cy < y:
        dx, dy = min(2, x - cx), min(2, y - cy)
        m.send("mouse_move %d %d" % (dx, dy))
        cx += dx
        cy += dy
    time.sleep(0.2)
    if button != "none":
        m.send("mouse_button %d" % (2 if button == "right" else 1), 0.1)
        m.send("mouse_button 0", 0.1)


def to_png(ppm, png):
    from PIL import Image
    for _ in range(20):
        try:
            Image.open(ppm).save(png)
            os.remove(ppm)
            return True
        except Exception:
            time.sleep(0.1)
    return False


def prepare(a, out):
    os.makedirs(out, exist_ok=True)
    c = os.path.join(out, "c.img")
    if not (a.keep and os.path.exists(c)):
        g = os.path.join(VMDIR, a.golden)
        if not os.path.exists(g):
            sys.exit("no %s: run `w98vm.py golden` first" % g)
        run(["cp", "--sparse=always", g, c])
    for n in ("debugcon.log", "serial.log", "out.wav", "qemu.log", "mon.sock"):
        try:
            os.remove(os.path.join(out, n))
        except OSError:
            pass
    shutil.rmtree(os.path.join(out, "res"), ignore_errors=True)
    for n in os.listdir(out):
        if n.startswith("shot") and n.endswith((".png", ".ppm")):
            os.remove(os.path.join(out, n))
    run(["mmd", "-i", mt(c), "::/SB"], check=False, stderr=subprocess.DEVNULL)
    run(["mdeltree", "-i", mt(c), "::/SB/RES"], check=False, stderr=subprocess.DEVNULL)
    run(["mmd", "-i", mt(c), "::/SB/RES"], check=False, stderr=subprocess.DEVNULL)
    run(["mdel", "-i", mt(c), "::/SB/RUN.TXT"], check=False, stderr=subprocess.DEVNULL)
    run(["mdel", "-i", mt(c), "::/WINDOWS/WNBOOTNG.STS"], check=False, stderr=subprocess.DEVNULL)
    run(["mcopy", "-o", "-i", mt(c), RUNNER, "::/SB/"])
    for d in a.stage:
        names = [os.path.join(d, n) for n in sorted(os.listdir(d)) if os.path.isfile(os.path.join(d, n))]
        if names:
            run(["mcopy", "-o", "-i", mt(c)] + names + ["::/SB/"])
    si = mread(c, "/WINDOWS/SYSTEM.INI")
    keep = []
    for l in si.replace(b"\r\n", b"\n").split(b"\n"):       # drop earlier device=C:\SB\ lines
        if l.strip().lower().startswith(b"device=c:\\sb\\"):
            continue
        keep.append(l)
    si = b"\r\n".join(keep)
    for v in a.vxd:
        si = ini_set(si, "386Enh", "device", "C:\\SB\\" + v, append=True)
    for e in a.ini:
        sec, _, kv = e.partition(":")
        k, _, v = kv.partition("=")
        si = ini_set(si, sec, k, v)
    if si and not si.endswith(b"\r\n"):    # setupx's UpdateInis moves an unterminated last line
        si += b"\r\n"                       # into the section it adds (docs/build.md "The installer and the kit")
    if a.ini_tail:                         # a last line without a line end, as Windows itself writes it
        si += a.ini_tail.encode()
    mwrite(c, "/WINDOWS/SYSTEM.INI", si)
    return c


def qemu(a, out, c):
    mon = os.path.join(out, "mon.sock")
    q = ["qemu-system-x86_64", "-machine", "pc,accel=kvm", "-cpu", "pentium3,+sse2", "-smp", "1",
         "-m", str(a.mem), "-rtc", "base=localtime", "-nodefaults",
         "-vga", "std" + (",retrace=precise" if a.retrace == "precise" else ""), "-display", "none",
         "-drive", "file=%s,format=raw,if=ide,index=0" % c,
         "-monitor", "unix:%s,server,nowait" % mon,
         "-debugcon", "file:%s" % os.path.join(out, "debugcon.log"),
         "-serial", "file:%s" % os.path.join(out, "serial.log"),
         "-usb", "-device", "usb-tablet"]
    if a.sound != "none":
        q += ["-audiodev", "wav,id=snd,path=%s" % os.path.join(out, "out.wav")]
    if a.sound == "hda":
        q += ["-device", "intel-hda", "-device", "hda-duplex,audiodev=snd"]
    elif a.sound != "none":
        q += ["-device", "sb16,audiodev=snd" + (",iobase=0x240,irq=10,dma=3,dma16=7" if a.sound == "sb16-240" else "")]
    for host in a.pci:      # a host PCI device handed to the guest (bound to vfio-pci on the host)
        q += ["-device", "vfio-pci,host=%s" % host]
    if a.trace:
        q += ["-trace", "enable=%s,file=%s" % (a.trace, os.path.join(out, "trace.log"))]
    log = open(os.path.join(out, "qemu.log"), "w")
    p = subprocess.Popen(["nice", "-n", "19", "setsid"] + q, stdout=log, stderr=log, stdin=subprocess.DEVNULL)
    for _ in range(100):
        if os.path.exists(mon):
            break
        time.sleep(0.1)
    return p


def collect(out):
    c = os.path.join(out, "c.img")
    res = os.path.join(out, "res")
    os.makedirs(res, exist_ok=True)
    lst = run(["mdir", "-b", "-i", mt(c), "::/SB/RES/"], capture_output=True, text=True, check=False).stdout.split()
    for path in lst:
        run(["mcopy", "-o", "-i", mt(c), path, os.path.join(res, os.path.basename(path))],
            check=False, stderr=subprocess.DEVNULL)
    return sorted(os.listdir(res))


def cmd_run(a):
    out = os.path.abspath(a.out)
    c = prepare(a, out)
    p = qemu(a, out, c)
    try:
        m = Mon(os.path.join(out, "mon.sock"))
    except OSError:
        p.kill()            # never leave a QEMU behind that holds the disk
        raise
    keys = []
    for part in [k for k in a.keys.split(";") if k.strip()]:
        t, _, ks = part.partition(":")
        keys.append((float(t), ks.split()))
    keys.sort()
    t0 = time.time()
    nshot = 0
    next_shot = a.shot_every
    while time.time() - t0 < a.seconds and p.poll() is None:
        now = time.time() - t0
        while keys and keys[0][0] <= now:
            for k in keys.pop(0)[1]:
                m.cmd("sendkey " + k.replace("/", " "))
        if now >= next_shot:
            ppm = os.path.join(out, "shot%03d.ppm" % nshot)
            m.cmd("screendump " + ppm)
            to_png(ppm, ppm[:-4] + ".png")
            nshot += 1
            next_shot += a.shot_every
        time.sleep(0.2)
    timed_out = p.poll() is None
    if timed_out:
        ppm = os.path.join(out, "shot-timeout.ppm")
        m.cmd("screendump " + ppm)
        to_png(ppm, ppm[:-4] + ".png")
        m.cmd("quit")
    p.wait(timeout=20)
    files = collect(out)
    if not a.keep_disk:
        os.remove(c)                    # 640 MB per run otherwise
    print("w98vm: %s after %.0f s; res: %s" % ("TIMEOUT" if timed_out else "guest powered off",
                                                time.time() - t0, ", ".join(files) or "-"))
    return 1 if timed_out else 0


def cmd_start(a):
    out = os.path.abspath(a.out)
    c = prepare(a, out)
    qemu(a, out, c)
    print("w98vm: started, monitor %s" % os.path.join(out, "mon.sock"))


def cmd_stop(a):
    out = os.path.abspath(a.out)
    try:
        m = Mon(os.path.join(out, "mon.sock"))
        m.cmd("quit")
    except OSError:
        pass
    time.sleep(1.5)
    files = collect(out)
    print("w98vm: stopped; res: %s" % (", ".join(files) or "-"))
    if a.commit:
        c = os.path.join(out, "c.img")
        run(["mdel", "-i", mt(c), "::/WINDOWS/WNBOOTNG.STS"], check=False, stderr=subprocess.DEVNULL)
        g = os.path.join(VMDIR, a.commit)
        run(["cp", "--sparse=always", c, g + ".new"])
        os.replace(g + ".new", g)
        print("w98vm: committed to %s" % g)


KEYMAP = {" ": "spc", "\n": "ret", ".": "dot", ",": "comma", "-": "minus", "/": "slash", "\\": "backslash",
          ":": "shift-semicolon", ";": "semicolon", "=": "equal", "_": "shift-minus", "*": "shift-8",
          "'": "apostrophe", "\"": "shift-apostrophe", "&": "shift-7", ">": "shift-dot", "<": "shift-comma",
          "(": "shift-9", ")": "shift-0", "!": "shift-1", "+": "shift-equal", "?": "shift-slash", "%": "shift-5",
          "~": "shift-grave_accent", "$": "shift-4", "#": "shift-3", "@": "shift-2", "[": "bracket_left",
          "]": "bracket_right", "|": "shift-backslash"}


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("golden")
    s.add_argument("--base", default="", metavar="IMAGE")
    for n in ("run", "start"):
        s = sub.add_parser(n)
        s.add_argument("out")
        s.add_argument("--stage", action="append", default=[])
        s.add_argument("--vxd", action="append", default=[])
        s.add_argument("--ini", action="append", default=[])
        s.add_argument("--ini-tail", default="", metavar="TEXT")
        s.add_argument("--sound", default="sb16", choices=["sb16", "sb16-240", "hda", "none"])
        s.add_argument("--retrace", default="dumb", choices=["dumb", "precise"])
        s.add_argument("--seconds", type=float, default=240)
        s.add_argument("--shot-every", type=float, default=10)
        s.add_argument("--keys", default="")
        s.add_argument("--trace", default="")
        s.add_argument("--pci", action="append", default=[], metavar="BDF")
        s.add_argument("--mem", type=int, default=256)
        s.add_argument("--keep", action="store_true")
        s.add_argument("--golden", default="golden.img")
        s.add_argument("--keep-disk", action="store_true")
    for n in ("key", "type", "shot", "hmp", "click"):
        s = sub.add_parser(n)
        s.add_argument("out")
        s.add_argument("args", nargs="+")
    s = sub.add_parser("stop")
    s.add_argument("out")
    s.add_argument("--commit", default="", metavar="NAME")
    a = ap.parse_args()
    if a.cmd == "golden":
        return golden(a)
    if a.cmd == "run":
        return cmd_run(a)
    if a.cmd == "start":
        return cmd_start(a)
    if a.cmd == "stop":
        return cmd_stop(a)
    out = os.path.abspath(a.out)
    m = Mon(os.path.join(out, "mon.sock"))
    if a.cmd == "key":
        for k in a.args:
            m.cmd("sendkey " + k.replace("/", " "))
    elif a.cmd == "type":
        for ch in " ".join(a.args):
            if ch in KEYMAP:
                k = KEYMAP[ch]
            elif ch.isupper():
                k = "shift-" + ch.lower()
            else:
                k = ch
            m.cmd("sendkey " + k.replace("/", " "))
    elif a.cmd == "shot":
        ppm = os.path.abspath(a.args[0]) + ".ppm"
        m.cmd("screendump " + ppm)
        to_png(ppm, os.path.abspath(a.args[0]))
    elif a.cmd == "click":
        if len(a.args) not in (2, 3) or (a.args[2:] or ["left"])[0] not in ("left", "right", "none"):
            sys.exit("usage: w98vm.py click OUT X Y [left|right|none]")
        click(m, int(a.args[0]), int(a.args[1]), (a.args[2:] or ["left"])[0])
    elif a.cmd == "hmp":
        sys.stdout.write(m.cmd(" ".join(a.args)).decode(errors="replace"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
