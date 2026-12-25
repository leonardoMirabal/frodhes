# SPDX-License-Identifier: GPL-3.0-only
"""M7-02 (private plan 05): the Move package in the release, without network or device. tools/release.py builds it
in step 3 (make move MOVE_VER=X.Y.Z, after the Move's MT0), checks the --device-done record's "move" section in step
4 (its sha256 = the tarball's, its tiers MIN when an engine / the DSP changed, + MT1 when Move-only code changed;
no device run when neither did, 2026-11-29: the shared code is checked by the FM-1 run and the host), records "Move package sha256" in
the release commit only when it passed, compares the published asset after the merge, and step 9 expects it only
then. release.yml builds the tarball from the tag (the job move) and tools/move_asset.sh attaches it only when the
release commit records that exact sha256; a different one stops the release."""
import hashlib
import json
import os
import subprocess
import sys

import pytest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools"))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import release as rel  # noqa: E402
import test_release_tool as trt  # noqa: E402
from test_release_tool import tree  # noqa: E402,F401  (the fixture)

FW, TAR = hashlib.sha256(b"fw").hexdigest(), hashlib.sha256(b"tar").hexdigest()


def move_shell(root, calls, changed=("docs/MANUAL.md", "firmware/src/usb.c"), commits=None):
    """test_release_tool's fake shell; make move writes the tarball (b"tar"); git commit's message kept"""
    base = trt.fake_shell(root, calls, changed=changed)

    def sh(cmd, check=True, input=None, timeout=None, quiet=False):
        s = cmd if isinstance(cmd, str) else " ".join(cmd)
        if s.startswith("make -s move MOVE_VER="):
            os.makedirs(os.path.join(root, "build", "move"), exist_ok=True)
            open(os.path.join(root, rel.MOVE_BUILT), "wb").write(b"tar")
        if s.startswith("git commit") and commits is not None:
            commits.append(input)
        if s.startswith("git diff --cached"):
            calls.append(s)
            return 0, "docs/releases/v0.9.3.md\n"
        return base(cmd, check=check, input=input, timeout=timeout, quiet=quiet)
    return sh


@pytest.fixture
def mtree(tree):  # noqa: F811
    (tree / "move").mkdir()
    (tree / "move" / "move_plugin.c").write_text("/* the plugin */\n")
    return tree


def done(path, fm1=FW, move=TAR, mtiers=("MIN",), flat=False, nomove=False, ftiers=("T1",)):
    f = dict(sha256=fm1, tiers=list(ftiers), runs=["hil_scan --tier must"])
    m = dict(sha256=move, tiers=list(mtiers), runs=["move_hil cpu + crackle", "device_null"])
    rec = f if flat else dict(fm1=f, **({} if nomove else dict(move=m)))
    path.write_text(json.dumps(rec))
    return str(path)


def test_dry_run_builds_the_move_and_lists_its_tiers(mtree, monkeypatch, capsys):
    calls = []
    monkeypatch.setattr(rel, "sh", move_shell(str(mtree), calls))
    assert rel.main(["patch", "--dry-run", "--no-device", "--no-emulator"]) == 0
    o = capsys.readouterr().out
    assert f"env PY={rel.PY} sh tools/ci_move.sh" in calls and "make -s move MOVE_VER=0.9.3" in calls
    assert calls.index("./build.sh --c1 --release 0.9.3") < calls.index("make -s move MOVE_VER=0.9.3")
    assert (mtree / "build" / "frodhes-0.9.3-move.tar.gz").read_bytes() == b"tar"
    assert f"build/frodhes-0.9.3-move.tar.gz 3 B sha256 {TAR}" in o
    assert "the Move: tiers needed none (no Move device run: no Move-only code and no engine / DSP change" in o
    assert "the Move: NOT cleared (--no-device without --device-done)" in o
    assert not [c for c in calls if " push" in c or "tag -a" in c or "gh release" in c]


def test_host_ci_runs_gate_m_and_gate_h_here(mtree, monkeypatch, capsys):
    """--host-ci leaves make test / make pytest / ci_move.sh to the PR's CI, but Gate M and Gate H run here after the
    Move build (0.9.18: the PR went red on Gate M after a sound change)"""
    calls = []
    monkeypatch.setattr(rel, "sh", move_shell(str(mtree), calls))
    assert rel.main(["patch", "--dry-run", "--host-ci", "--no-device", "--no-emulator"]) == 0
    gm, gh = " ".join([rel.PY, "tools/gate_m.py"]), " ".join([rel.PY, "tools/gate_h.py"])
    assert gm in calls and gh in calls and calls.index("make -s move MOVE_VER=0.9.3") < calls.index(gm)
    assert f"env PY={rel.PY} sh tools/ci_move.sh" not in calls


def test_dry_run_checks_the_move_record(mtree, monkeypatch, capsys, tmp_path):
    monkeypatch.setattr(rel, "sh", move_shell(str(mtree), []))
    assert rel.main(["patch", "--dry-run", "--no-device", "--no-emulator", "--device-done", done(tmp_path / "d.json")]) == 0
    o = capsys.readouterr().out
    assert " 4  FM-1           done" in o and "tiers T1 (needed T1)" in o
    assert "the Move: no Move device run: no Move-only code and no engine / DSP change" in o
    # a wrong sha256 stops it (step 4 FAILED, nothing after it)
    assert rel.main(["patch", "--dry-run", "--no-device", "--no-emulator", "--device-done",
                     done(tmp_path / "d.json", move="e" * 64)]) == 1
    o = capsys.readouterr().out
    assert " 4  FM-1           FAILED" in o and f"the Move's sha256 {'e' * 64} is not the release's" in o
    assert " 5  docs           not run" in o
    # Move-only code changed: MT1 needed too
    monkeypatch.setattr(rel, "sh", move_shell(str(mtree), [], changed=["move/move_bridge.h"]))
    assert rel.main(["patch", "--dry-run", "--no-device", "--no-emulator", "--device-done", done(tmp_path / "d.json")]) == 1
    o = capsys.readouterr().out
    assert "missing MT1; MT1: Move-only code changed (move/move_bridge.h)" in o
    assert rel.main(["patch", "--dry-run", "--no-device", "--no-emulator", "--device-done",
                     done(tmp_path / "d.json", mtiers=("MIN", "MT1"))]) == 0
    assert "tiers MIN+MT1 (needed MIN+MT1)" in capsys.readouterr().out


def test_device_done_forms(mtree, monkeypatch, tmp_path):
    """the old flat record is the FM-1's; a record without "move": fine when the Move needs no device run (the
    package ships), a Stop when it needs one (Move-only code changed): never a release without the Move package"""
    monkeypatch.setattr(rel, "sh", move_shell(str(mtree), []))
    r = rel.Release(rel.parse_args(["0.9.3", "--no-device", "--device-done", done(tmp_path / "d.json", nomove=True)]))
    r.ver, r.prev, r.sha, r.move_sha = "0.9.3", "v0.9.2", FW, TAR
    r.device_done()
    assert r.move_ok is True and "no Move device run" in r.move_line
    monkeypatch.setattr(rel, "sh", move_shell(str(mtree), [], changed=["move/move_bridge.h"]))
    for kw in (dict(flat=True), dict(nomove=True)):       # (a needed Move run missing stops, as the FM-1's would)
        r = rel.Release(rel.parse_args(["0.9.3", "--no-device", "--device-done", done(tmp_path / "d.json", **kw)]))
        r.ver, r.prev, r.sha, r.move_sha = "0.9.3", "v0.9.2", FW, TAR
        with pytest.raises(rel.Stop, match="there is no \"move\" section"):
            r.device_done()
    monkeypatch.setattr(rel, "sh", move_shell(str(mtree), []))
    with pytest.raises(rel.Stop, match="sha256"):                      # the FM-1's section still checked
        r = rel.Release(rel.parse_args(["0.9.3", "--no-device", "--device-done",
                                        done(tmp_path / "d.json", fm1="0" * 64)]))
        r.ver, r.prev, r.sha, r.move_sha = "0.9.3", "v0.9.2", FW, TAR
        r.device_done()


def test_release_commit_records_the_move_only_when_tested(mtree, monkeypatch, tmp_path):
    """the release commit records the Move package; a needed Move run missing stops step 5 (every release ships
    every firmware, 2026-11-29: never a release without the Move package)"""
    for passed in (True, False):
        commits = []
        monkeypatch.setattr(rel, "sh", move_shell(str(mtree), [], changed=["move/move_bridge.h"], commits=commits))
        r = rel.Release(rel.parse_args(["0.9.3", "--no-device", "--device-done",
                                        done(tmp_path / "d.json", mtiers=("MIN", "MT1"), nomove=not passed),
                                        "--plugin-tested", " ".join(rel.PLUGIN_PLATFORMS)]))
        r.ver, r.prev, r.sha, r.move_sha = "0.9.3", "v0.9.2", FW, TAR
        r.frags = rel.changes.load(str(mtree))
        if not passed:
            with pytest.raises(rel.Stop, match="there is no \"move\" section"):
                r.s_docs()
            assert not commits
            continue
        r.s_docs()
        msg = commits[-1]
        assert f"{rel.MOVE_RECORD} {TAR} (tested on this exact tarball" in msg
        for f in ("a-other.md", "b-thing.md"):                        # (put back for the next round)
            (mtree / "docs" / "changes" / f).write_text("## Changes\n- x.\n")
        (mtree / "docs" / "releases" / "v0.9.3.md").unlink()


def test_move_host_only(mtree, monkeypatch, tmp_path):
    """--move-host-only REASON (2026-12-10, the Move device unavailable): the Move package ships on the host's Move
    tests, as the SMK-37 and MPC packages do; the release commit names the reason and the device tiers not run. A
    "move" record, when given, still wins; without the flag a needed Move run still stops"""
    monkeypatch.setattr(rel, "sh", move_shell(str(mtree), [], changed=["firmware/src/rhodes.c"]))

    def mk(*extra, nomove=True):
        r = rel.Release(rel.parse_args(["0.9.3", "--no-device", "--device-done", done(tmp_path / "d.json", nomove=nomove,
                                                                                    ftiers=("T1", "T2")), *extra]))
        r.ver, r.prev, r.sha, r.move_sha = "0.9.3", "v0.9.2", FW, TAR
        return r
    with pytest.raises(rel.Stop, match="there is no \"move\" section"):
        mk().device_done()
    r = mk("--move-host-only", "no Move device")
    r.device_done()
    assert r.move_ok is True and r.move_line.startswith("host only (no Move device): ci_move.sh, make test-move, "
                                                        "Gate M; device tiers MIN not run (MIN: ")
    r = mk("--move-host-only", "no Move device", nomove=False)
    r.device_done()
    assert r.move_line.startswith("tested on this exact tarball")
    assert rel.main(["patch", "--dry-run", "--no-device", "--no-emulator", "--move-host-only", "no Move device"]) == 0


def test_verify_expects_the_move_always(monkeypatch):
    good = f"[`frodhes.fwsc`]({rel.LATEST_DL})"
    base = ["frodhes-0.9.3.fwsc", "frodhes.fwsc", "frodhes-c1.fwsc", "frodhes-0.9.3-c1.fwsc", *rel.SMK_ASSETS, *[rel.smk_versioned(n, "0.9.3") for n in rel.SMK_ASSETS],
            rel.LICENCE_ASSET, *rel.PLUGIN_ASSETS, *(n.format(v="0.9.3") for n in rel.MPC_ASSETS)]
    mv = ["frodhes-0.9.3-move.tar.gz", rel.MOVE_STABLE]
    tagged = "https://github.com/leonardoMirabal/frodhes/releases/download/v0.9.3/frodhes.fwsc"
    monkeypatch.setattr(rel, "resolve", lambda url: (tagged, "a" * 64))

    def verify(assets, recorded, verify_only=False):
        r = rel.Release(rel.parse_args(["0.9.3"] + (["--verify-only"] if verify_only else [])))
        r.ver, r.sha, r.move_recorded = "0.9.3", None if verify_only else "a" * 64, recorded
        monkeypatch.setattr(rel, "sh", trt.verify_shell(assets, good))
        return r.s_verify()
    assert "frodhes-0.9.3-move.tar.gz" in verify(base + mv, TAR)
    for rec in (TAR, None):                            # (every release ships the Move: never optional)
        with pytest.raises(rel.Stop, match=r"missing \['frodhes-0.9.3-move.tar.gz', 'frodhes-module.tar.gz'\]"):
            verify(base, rec)
    with pytest.raises(rel.Stop, match=r"missing \['frodhes-module.tar.gz'\]"):
        verify(base + mv[:1], None, verify_only=True)
    assert "frodhes-module.tar.gz" in verify(base + mv, None, verify_only=True)


def test_verify_only_stops_while_main_release_json_is_old(monkeypatch):
    """1.0.0: step 10 never ran (the tag job was rerun, then only --verify-only) and the release passed as verified"""
    good = f"[`frodhes.fwsc`]({rel.LATEST_DL})"
    assets = ["frodhes-0.9.3.fwsc", "frodhes.fwsc", "frodhes-c1.fwsc", "frodhes-0.9.3-c1.fwsc", *rel.SMK_ASSETS,
              *[rel.smk_versioned(n, "0.9.3") for n in rel.SMK_ASSETS], rel.LICENCE_ASSET, *rel.PLUGIN_ASSETS,
              *(n.format(v="0.9.3") for n in rel.MPC_ASSETS), "frodhes-0.9.3-move.tar.gz", rel.MOVE_STABLE]
    tagged = "https://github.com/leonardoMirabal/frodhes/releases/download/v0.9.3/frodhes.fwsc"
    monkeypatch.setattr(rel, "resolve", lambda url: (tagged, "a" * 64))
    r = rel.Release(rel.parse_args(["0.9.3", "--verify-only"]))
    r.ver, r.sha, r.move_recorded = "0.9.3", None, None
    monkeypatch.setattr(rel, "sh", trt.verify_shell(assets, good, main_json="0.9.2"))
    with pytest.raises(rel.Stop, match=r"release.json names 0.9.2, not 0.9.3"):
        r.s_verify()
    monkeypatch.setattr(rel, "sh", trt.verify_shell(assets, good))
    assert "main's release.json names 0.9.3" in r.s_verify()


# ---- release.yml and tools/move_asset.sh ----

def git(d, *a, **kw):
    env = dict(os.environ, GIT_AUTHOR_NAME="t", GIT_AUTHOR_EMAIL="t@t", GIT_COMMITTER_NAME="t",
               GIT_COMMITTER_EMAIL="t@t", GIT_CONFIG_GLOBAL="/dev/null", GIT_CONFIG_NOSYSTEM="1")
    return subprocess.run(["git", "-C", str(d), *a], env=env, check=True, capture_output=True, text=True, **kw)


def asset(d, tarball):
    return subprocess.run(["sh", os.path.join(ROOT, "tools", "move_asset.sh"), "0.9.9", str(tarball), "out"], cwd=d,
                          capture_output=True, text=True, timeout=30)


@pytest.mark.parametrize("recorded, built, code, attached", [
    (TAR, b"tar", 0, True),                        # recorded and this tarball: both names
    (TAR, b"other", 1, False),                     # recorded, another tarball: stop
    (None, b"tar", 1, False)])                     # nothing recorded: stop (every release ships the Move)
def test_move_asset_sh(tmp_path, recorded, built, code, attached):
    git(tmp_path, "init", "-q")
    (tmp_path / "docs" / "releases").mkdir(parents=True)
    (tmp_path / "docs" / "releases" / "v0.9.9.md").write_text("notes\n")
    git(tmp_path, "add", ".")
    body = (f"Tested by tools/release.py: host (...); FM-1: ...; the Move: {rel.MOVE_RECORD} {recorded} (tested on "
            f"this exact tarball ...)" if recorded else "Tested by tools/release.py: the Move: NOT tested")
    git(tmp_path, "commit", "-q", "-m", "Release 0.9.9: the notes", "-m", body)
    (tmp_path / "x.txt").write_text("a later commit\n")
    git(tmp_path, "add", ".")
    git(tmp_path, "commit", "-q", "-m", "later")
    (tmp_path / "t.tar.gz").write_bytes(built)
    p = asset(tmp_path, tmp_path / "t.tar.gz")
    assert p.returncode == code, p.stdout + p.stderr
    out = tmp_path / "out"
    names = sorted(os.listdir(out)) if out.exists() else []
    assert names == (["frodhes-0.9.9-move.tar.gz", "frodhes-module.tar.gz"] if attached else [])
    if attached:
        assert all((out / n).read_bytes() == b"tar" for n in names)
    if code:
        assert ("is not the recorded Move package's" if recorded else "records no Move package: stop") in p.stderr


def test_release_yml_builds_the_move_package():
    import yaml                          # (PyYAML, installed in CI: a missing module fails, never skips)
    j = yaml.safe_load(open(os.path.join(ROOT, ".github", "workflows", "release.yml")))["jobs"]
    mv = j["move"]
    assert mv["runs-on"] == "ubuntu-24.04-arm" and mv["container"].startswith("debian:bookworm@sha256:")   # (ci.yml's move job)
    runs = " ".join(s.get("run", "") for s in mv["steps"])
    assert 'make move MOVE_RUN= MOVE_VER="${GITHUB_REF_NAME#v}"' in runs and "make test" not in runs
    up = [s for s in mv["steps"] if s.get("uses", "").startswith("actions/upload-artifact")][0]["with"]
    assert up == {"name": "move-package", "path": rel.MOVE_BUILT.replace(os.sep, "/"), "if-no-files-found": "error"}
    st = j["release"]["steps"]
    names = [s.get("name") or s.get("uses") for s in st]
    a, b, c = (names.index(n) for n in ("the Move package built by the job move", "the Move package, if tested",
                                        "draft release"))
    assert a < b < c and st[a]["with"] == {"name": "move-package", "path": "build/move-ci"}
    assert " ".join(st[b]["run"].split()) == ('sh tools/move_asset.sh "${GITHUB_REF_NAME#v}" '
                                              'build/move-ci/frodhes-module.tar.gz build/publish/move')
    assert st[0]["uses"].startswith("actions/checkout@") and st[0]["with"]["fetch-depth"] == 0     # (the release commit)


def test_release_publish_step_attaches_the_move_when_there(tmp_path):
    import yaml                          # (PyYAML, installed in CI: a missing module fails, never skips)
    steps = yaml.safe_load(open(os.path.join(ROOT, ".github", "workflows", "release.yml")))["jobs"]["release"]["steps"]
    run = [s for s in steps if s.get("name") == "draft release"][0]["run"]
    (tmp_path / "bin").mkdir()
    (tmp_path / "bin" / "gh").write_text('#!/bin/sh\n[ "$2" = view ] && exit 1\n'
                                         'for a in "$@"; do echo "$a"; done > "$GH_LOG"\n')
    (tmp_path / "bin" / "gh").chmod(0o755)
    (tmp_path / "build" / "publish" / "move").mkdir(parents=True)
    for n in ("frodhes-0.9.9.fwsc", "frodhes-0.9.9-c1.fwsc", "frodhes-0.9.9-smk37.fwsc", "frodhes-0.9.9-smk37-elite.fwsc",
              "frodhes-0.9.9-smk37-mke.fwsc"):
        (tmp_path / "build" / n).write_bytes(b"x")
    for n in ("frodhes-0.9.9-move.tar.gz", "frodhes-module.tar.gz"):
        (tmp_path / "build" / "publish" / "move" / n).write_bytes(b"tar")
    env = dict(os.environ, PATH=f"{tmp_path / 'bin'}:{os.environ['PATH']}", GITHUB_REF_NAME="v0.9.9",
               GH_LOG=str(tmp_path / "gh.log"))
    p = subprocess.run(["sh", "-e", "-c", run], cwd=tmp_path, env=env, capture_output=True, text=True, timeout=30)
    assert p.returncode == 0, p.stderr
    args = (tmp_path / "gh.log").read_text().splitlines()
    assert args[13].split("#")[0] == "LICENSES/Apache-2.0.txt"
    assert args[14:17] == ["build/publish/move/frodhes-0.9.9-move.tar.gz", "build/publish/move/frodhes-module.tar.gz",
                          "--title"]
