#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Install the Frodhes module on the Move (M1-19), with the previous one kept and a rollback. DRY RUN by default:
it prints every command; --go runs them.

    tools/move_install.py [--go] install [--src DIR]    build/move/frodhes/ (dsp.so, engine.so, module.json, help.json, screen.js, canvas.js) -> the Move
    tools/move_install.py [--go] rollback               the previous module back (the current one kept aside)
    tools/move_install.py --go reload                   slot 1 emptied and Frodhes loaded again (a new instance: it copies
                                                        the installed engine.so), then a boot.txt with its CRC awaited
    tools/move_install.py info                          the installed version, dsp.so's and engine.so's sha256, the kept
                                                        modules, each instance's boot.txt (inst/<k>)
    --host USER@HOST (default $MOVE_HOST, else ableton@move.local); --target-dir DIR: a local folder stands in for
    the Move's sound generator folder (the tests; nothing goes over the network)

How an install switches (never a loaded dsp.so overwritten in place: scp truncates the mapped file and the host
process crashes; the probe's install.sh found the same rule):
  1. the files go into a staging folder beside the module (.frodhes.staging-<time>), and their sha256 is checked
     there against the local files;
  2. files the running module keeps in its own folder that are not part of the package (a settings or pattern file,
     if the data folder turns out to be the module's: D1) are copied into the staging folder;
  3. two renames: frodhes -> .frodhes.prev-<time>, the staging folder -> frodhes. A running instance keeps its
     mapping of the old file (the inode lives on in the kept folder); the next load takes the new one;
  4. kept folders beyond --keep (default 2; 0 keeps none) are deleted, oldest first.
dsp.so is the loader and engine.so the plugin (move/move_loader.c): each slot's instance runs its own copy of
engine.so, DATA/inst/<k>/dsp-<crc>.so, made at the instance's create and made again when engine.so changes (size, CRC). A
running instance keeps its copy; the next load copies the new engine.so. The data folder (DATA: store.bin, the copies)
is outside the module folder, so an install never touches it.
A rollback is the same two renames the other way: frodhes -> .frodhes.rolledback-<time>, the newest kept -> frodhes.
Unload Frodhes from every slot before an install or a rollback (the device checklist says so too)."""
import argparse
import hashlib
import json
import os
import shlex
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def move_lock(why=""):
    """the MOVE lock (tools/lock.py, build/locks/MOVE.lockdir in the main checkout): one owner drives the Move at a
    time, as DEVICE for the FM-1. Never waited for: held by another session, the tool stops at once (SystemExit,
    naming the holder); held by our caller (its FRODHES_LOCK_MOVE token, e.g. tools/release_devices.py), it goes on.
    Every tool that sends something to the Move or reads it while a test may run takes it: move_install, move_hil
    (the usb-* / d2 / usb-levels runs off the fake, facts / install / rollback / logs / cpu), move_ws, the probe"""
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import lock
    return lock.Lock("MOVE", who=os.path.basename(sys.argv[0] or "python"), why=why, wait_s=0, poll_s=0,
                     say=lambda m: print(m, file=sys.stderr, flush=True))
MODS = "/data/UserData/schwung/modules/sound_generators"
MODULE_ID = "frodhes"
PACKAGE = ("dsp.so", "engine.so", "module.json", "help.json", "screen.js", "canvas.js", "ui_chain.js")
RETIRED = ("sustain.js",)     # files an older package had: not carried over (0.9.8: the PEDAL screen is gone)
REQUIRED = ("dsp.so", "engine.so", "module.json")
DATA = "/data/UserData/schwung/module_data/" + MODULE_ID      # the data folder: store.bin, inst/<k>/ per instance
INST = DATA + "/inst"


def inst_glob(name):
    """a shell word list: name in every instance's folder (inst/<k>/name), then the data folder's own (a build before
    the loader wrote there)"""
    return "%s/*/%s %s/%s" % (INST, name, DATA, name)
SSH_OPTS = ["-o", "BatchMode=yes", "-o", "ConnectTimeout=5"]


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


class Target:
    """where the commands go: the Move over ssh / scp, or a local folder (--target-dir). run(cmd) runs a POSIX shell
    command there; put(local, remote) copies a file there; in a dry run both only print"""

    def __init__(self, host=None, local_dir=None, go=False, out=print):
        self.host, self.local, self.go, self.out = host, local_dir, go, out
        self.mods = local_dir if local_dir else MODS
        self.log = []

    def _exec(self, argv):
        self.log.append(argv)
        self.out("+ " + " ".join(shlex.quote(a) for a in argv))
        if not self.go:
            return 0, ""
        r = subprocess.run(argv, capture_output=True, text=True)
        if r.returncode:
            self.out("  (exit %d) %s" % (r.returncode, (r.stderr or r.stdout).strip()[-500:]))
        return r.returncode, r.stdout

    def run(self, cmd):
        if self.local:
            return self._exec(["sh", "-c", cmd])
        return self._exec(["ssh", *SSH_OPTS, self.host, cmd])

    def put(self, local, remote):
        if self.local:
            return self._exec(["cp", local, remote])
        return self._exec(["scp", *SSH_OPTS, "-q", local, "%s:%s" % (self.host, remote)])

    def need(self, cmd, what):
        code, out = self.run(cmd)
        if code:
            raise SystemExit("move_install: %s failed: stop (nothing switched)" % what)
        return out


def q(p):
    return shlex.quote(p)


def check_src(src):
    for f in REQUIRED:
        if not os.path.isfile(os.path.join(src, f)):
            raise SystemExit("move_install: %s missing: build first (make move)" % os.path.join(src, f))
    mod = json.load(open(os.path.join(src, "module.json")))
    if mod.get("id") != MODULE_ID:
        raise SystemExit("move_install: module.json id is %r, not %r" % (mod.get("id"), MODULE_ID))
    return mod, [f for f in PACKAGE if os.path.isfile(os.path.join(src, f))]


def install(t, src, keep=2, stamp=None):
    mod, files = check_src(src)
    stamp = stamp or time.strftime("%Y%m%d-%H%M%S")
    m, cur = t.mods, t.mods + "/" + MODULE_ID
    stage, prev = "%s/.%s.staging-%s" % (m, MODULE_ID, stamp), "%s/.%s.prev-%s" % (m, MODULE_ID, stamp)
    t.out("install %s %s (%s) -> %s" % (MODULE_ID, mod.get("version"), ", ".join(files), cur))
    t.need("test -d %s && mkdir %s" % (q(m), q(stage)), "the staging folder")
    for f in files:
        if t.put(os.path.join(src, f), stage + "/" + f)[0]:
            t.run("rm -rf %s" % q(stage))
            raise SystemExit("move_install: copying %s failed: stop (staging removed, nothing switched)" % f)
    check = "cd %s && " % q(stage) + " && ".join(
        '[ "$(sha256sum %s | cut -d" " -f1)" = %s ]' % (q(f), sha256(os.path.join(src, f))) for f in files)
    if t.run(check)[0]:
        t.run("rm -rf %s" % q(stage))
        raise SystemExit("move_install: the staged files' sha256 differ: stop (staging removed, nothing switched)")
    pkg = " ".join(q(f) for f in tuple(files) + RETIRED)
    t.need("if [ -d %s ]; then cd %s && for f in * .[!.]*; do [ -e \"$f\" ] || continue; case \" %s \" in "
           "*\" $f \"*) ;; *) cp -pR \"$f\" %s/ ;; esac; done; fi" % (q(cur), q(cur), pkg, q(stage)),
           "carrying the module folder's own files over")
    t.need("cd %s && if [ -d %s ]; then mv %s %s; fi && mv %s %s" % (
        q(m), MODULE_ID, MODULE_ID, q(os.path.basename(prev)), q(os.path.basename(stage)), MODULE_ID), "the switch")
    if keep >= 0:                                  # (POSIX tail +N: the Move's busybox and macOS alike; 0 keeps none)
        t.run("cd %s && ls -1d .%s.prev-* 2>/dev/null | sort -r | tail -n +%d | while read d; do rm -rf \"$d\"; done"
              % (q(m), MODULE_ID, keep + 1))
    return cur, prev


def rollback(t, stamp=None):
    stamp = stamp or time.strftime("%Y%m%d-%H%M%S")
    m = t.mods
    t.need("cd %s && p=$(ls -1d .%s.prev-* 2>/dev/null | sort | tail -n 1) && [ -n \"$p\" ] && "
           "if [ -d %s ]; then mv %s .%s.rolledback-%s; fi && mv \"$p\" %s" % (
               q(m), MODULE_ID, MODULE_ID, MODULE_ID, MODULE_ID, stamp, MODULE_ID),
           "the rollback (is there a kept module?)")


def info(t):
    m, cur = t.mods, t.mods + "/" + MODULE_ID
    data = t.local + "/.data" if t.local else DATA
    code, out = t.run("cd %s 2>/dev/null && { cat %s/module.json 2>/dev/null | grep '\"version\"'; "
                      "sha256sum %s/dsp.so %s/engine.so 2>/dev/null; ls -1d .%s.* 2>/dev/null; "
                      "for f in %s/inst/*/boot.txt; do [ -f \"$f\" ] && echo \"$f: $(cat \"$f\")\"; done; true; } "
                      "|| echo 'not installed'" % (q(m), MODULE_ID, MODULE_ID, MODULE_ID, MODULE_ID, q(data)))
    if out:
        t.out(out.rstrip())
    return out


def reload(host, slot=0, src=None, wait=20.0):
    """slot (0-based) emptied and Frodhes loaded again over the WebSocket (move_multi_cpu.load_fresh), then a boot.txt
    whose dsp_crc32 is the installed engine.so's awaited: a module write of the name a slot already holds reloads
    nothing, and the instance keeps the engine.so copy made at its create (0.9.17: the release plan's MT1 ran the
    engine of an earlier install after the new one went in)"""
    import zlib
    import move_multi_cpu as mm
    import move_ws
    src = src or os.path.join(ROOT, "build", "move", MODULE_ID)
    crc = "%08x" % (zlib.crc32(open(os.path.join(src, "engine.so"), "rb").read()) & 0xFFFFFFFF)
    with move_ws.Remote(mm.URL, timeout=mm.WS_TIMEOUT_S) as w:
        bad = mm.load_fresh(w, [slot], [slot])
    if bad:
        raise SystemExit("move_install: Schwung did not confirm slot(s) %s" % bad)
    t0 = time.monotonic()
    while time.monotonic() - t0 < wait:
        r = subprocess.run(["ssh", *SSH_OPTS, host, "grep -l 'dsp_crc32=%s' %s/inst/*/boot.txt" % (crc, DATA)],
                           capture_output=True, text=True)
        if r.returncode == 0 and r.stdout.strip():
            print("reload: slot %d runs engine.so crc %s (%s)" % (slot + 1, crc, r.stdout.split()[0]))
            return crc
        time.sleep(1.0)
    raise SystemExit("move_install: no instance runs the installed engine.so (crc %s) after the reload" % crc)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("cmd", choices=("install", "rollback", "info", "reload"))
    ap.add_argument("--go", action="store_true", help="run the commands (default: print them)")
    ap.add_argument("--src", default=os.path.join(ROOT, "build", "move", MODULE_ID))
    ap.add_argument("--host", default=os.environ.get("MOVE_HOST", "ableton@move.local"))
    ap.add_argument("--target-dir", help="a local folder in place of the Move's sound generator folder (tests)")
    ap.add_argument("--keep", type=int, default=2, help="previous modules kept (default 2)")
    a = ap.parse_args(argv)
    go = a.go or a.cmd == "info"                       # (info only reads)
    t = Target(host=None if a.target_dir else a.host, local_dir=a.target_dir, go=go)
    if not go:
        print("(dry run: add --go to execute; %s)" % (a.target_dir or a.host))
    import contextlib
    with (move_lock("move_install " + a.cmd) if go and not a.target_dir else contextlib.nullcontext()):
        if a.cmd == "install":
            install(t, a.src, a.keep)
        elif a.cmd == "rollback":
            rollback(t)
        elif a.cmd == "reload":
            if go:
                reload(a.host, src=a.src)
        else:
            info(t)
    return 0


if __name__ == "__main__":
    sys.exit(main())
