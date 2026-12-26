# SPDX-License-Identifier: GPL-3.0-only
"""tools/release.py without network or device: the version logic, the argument parsing, the HIL checks, the notes
assembled from docs/changes/ (nothing bumped in README / MANUAL), the verify step, and a whole --dry-run with git /
gh / make replaced by a fake shell (it must stop before any push)."""
import hashlib
import json
import os
import sys

import pytest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import release as rel  # noqa: E402


def test_next_version():
    assert rel.next_version("v0.9.2", "patch") == "0.9.3"
    assert rel.next_version("v0.9.2", "minor") == "0.10.0"
    assert rel.next_version("v0.9.2", "1.0.0") == "1.0.0"
    assert rel.next_version(None, "patch") == "0.0.1"
    for bad in ("0.9.2", "0.9.1", "1.0", "x"):
        with pytest.raises(ValueError):
            rel.next_version("v0.9.2", bad)


def test_parse_args():
    a = rel.parse_args([])
    assert (a.version, a.dry_run, a.no_device, a.no_emulator, a.yes) == ("patch", False, False, False, False)
    a = rel.parse_args(["minor", "--dry-run", "--no-device", "--no-emulator", "--yes"])
    assert (a.version, a.dry_run, a.no_device, a.no_emulator, a.yes) == ("minor", True, True, True, True)
    assert rel.parse_args(["0.9.7"]).version == "0.9.7"
    with pytest.raises(SystemExit):
        rel.parse_args(["0.9"])


def test_cpu_bar_follows_the_image(monkeypatch):
    """the FM-1 package (two cores, 128-frame interrupts): hil_cpu's worst is per interrupt, the bar 2250 us; a run
    without FRODHES_LAT_HALF must not be judged on the 256-frame 4500 (0.9.12: the storms / CPU were)"""
    monkeypatch.delenv("FRODHES_LAT_HALF", raising=False)
    monkeypatch.delenv("FRODHES_IMAGE", raising=False)
    ok = "a   voices shed 0\n\nworst 2240 us with 14 voices; design target 2250 us"
    assert "<= 2250" in rel.check_cpu("rhodes", ok)
    with pytest.raises(rel.Stop):
        rel.check_cpu("rhodes", ok.replace("2240", "4321"))
    monkeypatch.setenv("FRODHES_IMAGE", "one")
    assert rel.cpu_limit_us() == 4500


def test_cpu_and_jack_checks(monkeypatch):
    monkeypatch.setenv("FRODHES_IMAGE", "one")
    ok = "a   voices shed 0\nb   voices shed 0\n\nworst 4321 us with 9 voices (74 %); design target 4500 us"
    assert "4321" in rel.check_cpu("rhodes", ok)
    with pytest.raises(rel.Stop):
        rel.check_cpu("rhodes", ok.replace("4321", "4600"))
    with pytest.raises(rel.Stop):
        rel.check_cpu("vibes", ok.replace("shed 0\nb", "shed 2\nb"))
    with pytest.raises(rel.Stop):
        rel.check_cpu("vibes", "no output")
    assert "SNR 80.0" in rel.check_jack("rhodes", dict(loud=dict(jack_peak_db=-15.2), snr_db=80.0))
    with pytest.raises(rel.Stop):
        rel.check_jack("rhodes", dict(loud=dict(jack_peak_db=-60.0), snr_db=20.0))


def fake_shell(root, calls, notes_draft=False, changed=("docs/MANUAL.md", "firmware/src/usb.c"), branch="main"):
    def sh(cmd, check=True, input=None, timeout=None, quiet=False):
        s = cmd if isinstance(cmd, str) else " ".join(cmd)
        calls.append(s)
        replies = {
            "git tag --sort=-v:refname --list v*": "v0.9.2\nv0.9.1\n",
            "git rev-parse --abbrev-ref HEAD": branch + "\n",
            "git status --porcelain --untracked-files=no": "",
            "git tag --list v0.9.3": "",
            "git ls-remote --tags origin refs/tags/v0.9.3": "",
            "git rev-parse HEAD": "abcdef1234567890\n",
            "git rev-list --count HEAD..origin/main": "0\n",
            "git rev-list --count origin/main..HEAD": "1\n",
            "git log --oneline origin/main..HEAD": "abcdef1 something\n",
            "git diff --name-only v0.9.2..HEAD": "".join(f + "\n" for f in changed),
        }
        if s.startswith("./build.sh --c1 --release"):
            os.makedirs(os.path.join(root, "build"), exist_ok=True)
            open(os.path.join(root, "build", f"frodhes-{cmd[-1]}-c1.fwsc"), "wb").write(b"fw")
        return 0, replies.get(s, "1 passed\n")
    return sh


MANUAL = ("# Frodhes: user manual\n\n**A physically modelled electric piano and a test bar for the M-VAVE FM-1.**\n\n"
          f"1. Download [`frodhes.fwsc`]({rel.LATEST_DL}).\n")
FRAG = "## New\n- **A new thing.**\n  Its second line.\n\n## Fixed\n- A fix, as in 0.9.2.\n"


@pytest.fixture
def tree(tmp_path, monkeypatch):
    (tmp_path / "docs" / "releases").mkdir(parents=True)
    (tmp_path / "docs" / "changes").mkdir(parents=True)
    (tmp_path / "docs" / "img").mkdir(parents=True)
    (tmp_path / "docs" / "img" / "a.png").write_bytes(b"png")
    h = rel.doc_links.short_hash(str(tmp_path / "docs" / "img" / "a.png"))
    (tmp_path / "README.md").write_text("Latest release: [the release page](https://github.com/leonardoMirabal/frodhes/releases/latest) "
                                        f"[`frodhes.fwsc`]({rel.LATEST_DL}) ![p](docs/img/a.png?v={h})\n")
    (tmp_path / "docs" / "MANUAL.md").write_text(MANUAL)
    (tmp_path / "docs" / "changes" / "b-thing.md").write_text(FRAG)
    (tmp_path / "docs" / "changes" / "a-other.md").write_text("## Changes\n- Another change.\n\n## Fixed\n- Fix A.\n")
    monkeypatch.setattr(rel, "ROOT", str(tmp_path))
    return tmp_path



@pytest.mark.parametrize("branch,ok", [("rel-0.9.3", True), ("release-0.9.3", True), ("rel-0.9.4", False),
                                       ("rel-093", True), ("release-093", True), ("rel-094", False),
                                       ("ship-1c", False)])
def test_preconditions_take_the_release_branch(tree, monkeypatch, capsys, branch, ok):
    """the release commit can be made on the release's own test branch (the local main may hold another session's
    work); any other branch, or another version's, stops at step 2"""
    calls = []
    monkeypatch.setattr(rel, "sh", fake_shell(str(tree), calls, branch=branch))
    monkeypatch.setattr("builtins.input", lambda *_: pytest.fail("--dry-run must not prompt"))
    rel.main(["patch", "--dry-run", "--no-device", "--no-emulator"])
    o = capsys.readouterr().out
    assert (f"PROBLEM: on branch '{branch}', not main or rel-0.9.3 / release-0.9.3" in o) != ok, o
    assert ("preconditions: PASS" in o) == ok, o

def test_dry_run_stops_before_push(tree, monkeypatch, capsys):
    calls = []
    monkeypatch.setattr(rel, "sh", fake_shell(str(tree), calls))
    monkeypatch.setattr("builtins.input", lambda *_: pytest.fail("--dry-run must not prompt"))
    assert rel.main(["patch", "--dry-run", "--no-device", "--no-emulator"]) == 0
    o = capsys.readouterr().out
    assert not [c for c in calls if " push" in c or "tag -a" in c or "git commit" in c or "gh release" in c
                or "git rm" in c or "git add" in c]
    assert "make test" in calls and "./build.sh --c1 --release 0.9.3" in calls
    assert not (tree / "docs" / "releases" / "v0.9.3.md").exists()       # nothing is written in a dry run
    assert sorted(os.listdir(tree / "docs" / "changes")) == ["a-other.md", "b-thing.md"]
    assert "--no-device: the FM-1 is NOT tested" in o and "stopped before any push" in o
    assert "docs/changes/: 2 fragment(s), well formed (a-other.md, b-thing.md)" in o
    # the assembled notes, shown in full: head, sections in order, the fragments in file-name order, foot
    shown = o[o.index("-" * 30 + " docs/releases/v0.9.3.md"):]
    notes = "\n".join(l[3:] for l in shown.splitlines())                 # (the log indents by 3)
    assert "**Frodhes 0.9.3**: a physically modelled electric piano and a test bar for the M-VAVE FM-1." in notes
    assert "python3 tools/fm1_install.py frodhes.fwsc" in notes
    assert f"the newest is always at {rel.LATEST_DL})" in notes and "`frodhes-smk37-pro.fwsc`, `frodhes-smk37-elite.fwsc`" in notes
    assert "**Move**" not in notes                                        # no move/ here: no Move package, no route
    assert "**Computer (plugin)**" in notes                              # the plugin ships on every release
    i = [notes.index(s) for s in ("### New in 0.9.3\n- **A new thing.**\n  Its second line.",
                                  "### Changes\n- Another change.", "### Fixed\n- Fix A.\n- A fix, as in 0.9.2.",
                                  "Full manual:")]
    assert i == sorted(i) and "### Tools" not in notes
    for line in (" 4  FM-1           skipped  --no-device", " 7  publish        skipped  --dry-run",
                 " 8  emulator       skipped  --no-emulator", " 3  host           done", " 5  docs           done"):
        assert line in o


def test_bad_fragment_hand_notes_and_existing_tag(tree, monkeypatch, capsys):
    (tree / "docs" / "changes" / "c.md").write_text("> **DRAFT**\n## New\n- x\n")
    calls = []
    monkeypatch.setattr(rel, "sh", fake_shell(str(tree), calls))
    assert rel.main(["patch", "--no-device", "--no-emulator", "--yes"]) == 1      # a real run stops at step 2
    o = capsys.readouterr().out
    assert "malformed fragment" in o and "docs/changes/c.md:1: a DRAFT line" in o
    assert " 3  host           not run" in o and not [c for c in calls if "make" in c or "push" in c]
    (tree / "docs" / "changes" / "c.md").unlink()
    (tree / "docs" / "releases" / "v0.9.3.md").write_text("notes by hand\n")
    assert rel.main(["patch", "--no-device", "--no-emulator", "--yes"]) == 1
    assert "never written by hand" in capsys.readouterr().out

    def tagged(cmd, **kw):
        s = " ".join(cmd) if not isinstance(cmd, str) else cmd
        return 0, ("v0.9.3\n" if s == "git tag --list v0.9.3" else "v0.9.2\n" if "sort" in s else "")
    monkeypatch.setattr(rel, "sh", tagged)
    assert rel.main(["patch", "--dry-run"]) == 1
    assert "v0.9.3 already exists locally" in capsys.readouterr().out


def test_no_fragments_stops(tree, monkeypatch, capsys):
    for f in os.listdir(tree / "docs" / "changes"):
        (tree / "docs" / "changes" / f).unlink()
    calls = []
    monkeypatch.setattr(rel, "sh", fake_shell(str(tree), calls))
    assert rel.main(["patch", "--no-device", "--no-emulator", "--yes"]) == 1
    assert "no release-note fragments in docs/changes/" in capsys.readouterr().out
    assert not (tree / "docs" / "releases" / "v0.9.3.md").exists()


def release_at_docs(tree, monkeypatch, calls, dry=False):
    monkeypatch.setattr(rel, "sh", fake_shell(str(tree), calls))
    r = rel.Release(rel.parse_args(["patch", "--no-device", "--plugin-tested", " ".join(rel.PLUGIN_PLATFORMS)]
                                   + (["--dry-run"] if dry else [])))
    r.ver, r.prev, r.sha = "0.9.3", "v0.9.2", "f" * 64
    r.frags = rel.changes.load(str(tree))
    return r


def test_docs_step_writes_the_notes_and_removes_the_fragments(tree, monkeypatch):
    calls = []
    r = release_at_docs(tree, monkeypatch, calls)
    ev = r.s_docs()
    notes = (tree / "docs" / "releases" / "v0.9.3.md").read_text()
    assert notes.startswith("**Frodhes 0.9.3**") and "### New in 0.9.3" in notes and "Fix A." in notes
    assert "git rm -q docs/changes/a-other.md docs/changes/b-thing.md" in calls
    assert "git add docs/releases/v0.9.3.md" in calls and any(c.startswith("git commit") for c in calls)
    assert not [c for c in calls if c.startswith("git add") and ("README" in c or "MANUAL" in c)]   # nothing bumped
    assert "doc_links: %s, 0 problem(s)" % " / ".join(rel.doc_links.DOCS) in ev   # (the list: doc_links.DOCS)
    assert "docs/PLUGIN.md" in rel.doc_links.DOCS


def test_scrub_paths():
    root = "/Users/someone/dev/frodhes"
    t = (f"build {root}/build/frodhes-0.9.3-c1.fwsc sha 12; log /Users/someone/.cache/x/run.log, "
         "tmp /private/var/folders/ab/T/tmpq1/out.json and (/tmp/a b) ok; url https://x.org/Users/no stays; ~/a stays")
    got = rel.scrub_paths(t, root)
    assert "/Users/" not in got.replace("https://x.org/Users/no", "") and "/private/" not in got and "/tmp/" not in got
    assert "build build/frodhes-0.9.3-c1.fwsc sha 12" in got and "log run.log," in got and "tmp out.json and" in got
    assert "(a b) ok" in got and "https://x.org/Users/no stays" in got and "~/a stays" in got


def test_release_commit_body_has_no_local_paths(tree, monkeypatch):
    """the release commit is public: an evidence line with an absolute path (the build, a log) goes in relative to the
    checkout, or as its file name"""
    calls, inputs = [], []
    r = release_at_docs(tree, monkeypatch, calls)
    sh0 = rel.sh

    def sh(cmd, check=True, input=None, timeout=None, quiet=False):
        if input is not None:
            inputs.append(input)
        if cmd[:2] == ["git", "diff"]:
            return 0, "docs/releases/v0.9.3.md\n"
        return sh0(cmd, check=check, input=input, timeout=timeout, quiet=quiet)
    monkeypatch.setattr(rel, "sh", sh)
    r.results = {"3 host": ("done", f"build {tree}/build/frodhes-0.9.3-c1.fwsc sha256 ff\nmore"),
                 "4 device": ("skipped", "no device; report /Users/someone/Desktop/x/build/hil/report.txt")}
    r.s_docs()
    body = next(i for i in inputs if i.startswith("Release 0.9.3"))
    assert "/Users/" not in body and str(tree) not in body, body
    assert "build build/frodhes-0.9.3-c1.fwsc sha256 ff" in body and "report report.txt" in body, body


def test_docs_step_refuses_stale_links_and_the_next_version(tree, monkeypatch):
    (tree / "docs" / "img" / "a.png").write_bytes(b"a new picture")          # its link's ?v= is now stale
    calls = []
    with pytest.raises(rel.Stop, match=r"README.md:1: docs/img/a.png\?v=[0-9a-f]{8}, the file's hash is"):
        release_at_docs(tree, monkeypatch, calls).s_docs()
    st = release_at_docs(tree, monkeypatch, calls, dry=True).s_docs()           # a dry run warns
    assert st[1] == "warn" and "PROBLEM: README.md:1" in st[0]
    rel.doc_links.fix(str(tree))
    (tree / "docs" / "changes" / "b-thing.md").write_text("## New\n- New in 0.9.3: a thing.\n")
    with pytest.raises(rel.Stop, match="names 0.9.3, the coming release"):
        release_at_docs(tree, monkeypatch, calls).s_docs()
    assert not [c for c in calls if c.startswith("git rm") or c.startswith("git commit")]


def verify_shell(assets, readme, draft=False, digests=None, main_json="0.9.3"):
    def sh(cmd, check=True, input=None, timeout=None, quiet=False):
        s = cmd if isinstance(cmd, str) else " ".join(cmd)
        if s.startswith("git show origin/main:release.json"):
            return 0, json.dumps({"version": main_json})
        if s.startswith("gh release view"):
            return 0, json.dumps({"assets": [{"name": a, "digest": (digests or {}).get(a, "sha256:fw")} for a in assets],
                                  "isDraft": draft, "url": "https://r/v0.9.3"})
        if s.startswith("gh api"):
            return 0, readme
        if s.startswith("git tag --sort"):
            return 0, "v0.9.3\nv0.9.2\n"
        return 0, ""
    return sh


def test_verify(monkeypatch, capsys):
    good = f"[`frodhes.fwsc`]({rel.LATEST_DL}) settings saved by 0.9.2 are read as they are"
    both = ["frodhes-0.9.3.fwsc", "frodhes.fwsc", "frodhes-c1.fwsc", "frodhes-0.9.3-c1.fwsc", *rel.SMK_ASSETS,
            rel.LICENCE_ASSET,
            *[rel.smk_versioned(n, "0.9.3") for n in rel.SMK_ASSETS],
            *rel.PLUGIN_ASSETS, "frodhes-0.9.3-move.tar.gz", rel.MOVE_STABLE, "Frodhes-0.9.3-mpc-armv7.zip", "Frodhes-0.9.3-mpc-aarch64.zip", "frodhes-mpc.zip",
            "frodhes-0.9.3-mpc.zip"]
    tagged = "https://github.com/leonardoMirabal/frodhes/releases/download/v0.9.3/frodhes.fwsc"
    hits = []

    def resolve(url):
        hits.append(url)
        return (tagged if url == rel.LATEST_DL else None), "a" * 64
    monkeypatch.setattr(rel, "resolve", resolve)
    r = rel.Release(rel.parse_args(["0.9.3"]))
    r.ver, r.sha = "0.9.3", "a" * 64
    monkeypatch.setattr(rel, "sh", verify_shell(both, good))
    assert "README at v0.9.3 names no version" in r.s_verify() and hits == [rel.LATEST_DL]
    for assets, readme, sha, msg in ((both[:1] + both[2:], good, "a" * 64, r"missing \['frodhes.fwsc'\]"),
                                     (both[:6] + both[7:], good, "a" * 64, r"missing \['frodhes-mke-p37.fwsc'\]"),
                                     (both[:2] + both[3:], good, "a" * 64, r"missing \['frodhes-c1.fwsc'\]"),
                                     (both[:3] + both[4:], good, "a" * 64, r"missing \['frodhes-0.9.3-c1.fwsc'\]"),
                                     (both[:10] + both[11:], good, "a" * 64, r"missing \['frodhes-0.9.3-mke-p37.fwsc'\]"),
                                     (both[:-1], good, "a" * 64, r"missing \['frodhes-0.9.3-mpc.zip'\]"),
                                     ([n for n in both if n != "Frodhes-0.9.3-mpc-aarch64.zip"], good, "a" * 64,
                                      r"missing \['Frodhes-0.9.3-mpc-aarch64.zip'\]"),
                                     ([n for n in both if n != "frodhes-plugin-windows.zip"], good, "a" * 64,
                                      r"missing \['frodhes-plugin-windows.zip'\]"),
                                     ([n for n in both if n != rel.MOVE_STABLE], good, "a" * 64,   # (every release
                                      r"missing \['" + rel.MOVE_STABLE + r"'\]"),                  # ships the Move)
                                     (both, good, "b" * 64, "the build's bbbb"),
                                     (both, good.replace(rel.LATEST_DL, "frodhes-0.9.3.fwsc"), "a" * 64,
                                      "versions named")):
        monkeypatch.setattr(rel, "sh", verify_shell(assets, readme))
        r.sha = sha
        with pytest.raises(rel.Stop, match=msg):
            r.s_verify()
    # the hub's name must carry the FM-1 package itself, byte for byte
    monkeypatch.setattr(rel, "sh", verify_shell(both, good, digests={"frodhes-c1.fwsc": "sha256:other"}))
    with pytest.raises(rel.Stop, match="not byte for byte frodhes.fwsc"):
        r.s_verify()
    monkeypatch.setattr(rel, "resolve", lambda url: ("https://github.com/x/releases/download/v0.9.2/frodhes.fwsc",
                                                     "a" * 64))
    monkeypatch.setattr(rel, "sh", verify_shell(both, good))
    r.sha = "a" * 64
    with pytest.raises(rel.Stop, match="not to v0.9.3's frodhes.fwsc"):
        r.s_verify()
    # --verify-only: step 9 alone, the latest tag, the versioned asset as the reference; nothing else runs
    monkeypatch.setattr(rel, "resolve", resolve)
    hits.clear()
    assert rel.main(["--verify-only"]) == 0
    o = capsys.readouterr().out
    assert "(VERIFY-ONLY): summary" in o and " 9  verify         done" in o and " 3  host           skipped" in o
    assert hits == ["https://github.com/leonardoMirabal/frodhes/releases/download/v0.9.3/frodhes-0.9.3.fwsc",
                    rel.LATEST_DL]


@pytest.mark.parametrize("changed, extra, need, why", [
    (["firmware/src/usb.c", "docs/MANUAL.md"], [], "T0 + T1", "T2: the map: no engine / DSP file changed"),
    (["firmware/src/ui.c"], [], "T0 + T1", "T2: the map: no engine / DSP file changed"),
    (["docs/MANUAL.md", "tools/hil_scan.py"], [], "T0 + T1", "T2: the map: no engine / DSP file changed"),
    (["firmware/src/rhodes.c", "firmware/src/ui.c"], [], "T0 + T1 + T2", "T2: the map: engine:rhodes changed"),
    (["firmware/src/ui.c"], ["--full"], "T0 + T1 + T2", "T2: --full (the map: no engine / DSP file changed)")])
def test_dry_run_lists_the_device_plan(tree, monkeypatch, capsys, changed, extra, need, why):
    """--no-device lists the tiers from the diff since the last tag (tools/test_map.py), why, and step 4's commands
    for them: T1 (hil_scan --tier must) on every release, T2 (today's full plan) only when the map or --full asks"""
    monkeypatch.setattr(rel, "sh", fake_shell(str(tree), [], changed=changed))
    assert rel.main(["patch", "--dry-run", "--no-device", "--no-emulator"] + extra) == 0
    o = capsys.readouterr().out
    assert f"tiers needed: {need} (git diff v0.9.2..HEAD, {len(changed)} file(s); T1 on every release; {why})" in o
    for f in changed:
        assert f in o[o.index("tiers needed:"):]                        # each file, with its group and why
    full = "T2" in need
    plan = rel.device_plan("0.9.3", ["T0", "T1"] + (["T2"] if full else []))
    for line in plan:
        assert line in o
    py = rel.PY
    t1 = [f"echo y | {py} tools/fm1_install.py build/frodhes-0.9.3-c1.fwsc", f"{py} tools/hil_scan.py --tier must"]
    t2 = [f"{py} tools/hil_cpu.py --worst",
          f"{py} tools/hil_cpu.py --worst --engine vibes",
          f"{py} tools/hil_cpu.py --worst --engine marimba",
          f"{py} tools/hil_scan.py --only {rel.SCAN_SET}",
          f"{py} tools/hil_scan.py --only vibes_vel --source both",
          f"{py} tools/hil_scan.py --marimba --source both",
          f"{py} tools/hil_jack.py --engine rhodes",
          f"{py} tools/hil_jack.py --engine vibes",
          f"{py} tools/hil_jack.py --engine marimba",
          f"{py} tools/vib_sampleback.py --engine marimba",
          f"{py} tools/hil_c1_soak.py --row 277 --minutes 6 --stop-on-fail"]
    assert [p.split("   (")[0] for p in plan] == t1 + (t2 if full else [])
    if not full:
        assert "hil_cpu.py --worst" not in o


def fake_fm1(hil, calls, changed):
    jack = dict(loud=dict(jack_peak_db=-15.0), snr_db=80.0)
    for n in ("jack.json", "jack-vibes.json"):
        (hil / n).write_text(json.dumps(jack))
    (hil / "jack-marimba.json").write_text(json.dumps(dict(marimba=dict(loud=dict(jack_peak_db=-15.3), snr_db=70.5),
                                                          snr_vs_st77_db=-3.8, tails={"C4": dict(ok=True)},
                                                          idle_ok=True, idle={})))

    def sh(cmd, check=True, input=None, timeout=None, quiet=False):
        s = cmd if isinstance(cmd, str) else " ".join(cmd)
        if s.startswith("git diff --name-only"):
            return 0, changed
        calls.append(s)
        if "hil_cpu" in s:
            return 0, "a   voices shed 0\n\nworst 1700 us with 14 voices"
        if "--marimba" in s:
            (hil / "marimba-report.json").write_text(json.dumps(m_report()))
            return 1, "FAIL  marimba_jump"                        # (exits 1 on any FAIL row: judged by the report)
        if "vib_sampleback" in s:
            return 0, "61 notes, 0 outside Gate VD-M."
        if "--tier must" in s:
            return 0, "T1 must-pass: 6 scenarios, every counter 0"
        return 0, "ok\n"
    return sh


@pytest.mark.parametrize("changed, full", [("firmware/src/bars.c\n", True), ("firmware/src/usb.c\n", False),
                                           ("docs/MANUAL.md\n", False)])
def test_device_step_runs_the_plan(tree, monkeypatch, changed, full):
    """s_device with a fake FM-1: T1 every time, then the T2 commands only when the diff needs them, in device_plan's
    order, and every check passes"""
    hil = tree / "build" / "hil"
    hil.mkdir(parents=True)
    calls = []
    monkeypatch.setattr(rel, "sh", fake_fm1(hil, calls, changed))
    r = rel.Release(rel.parse_args(["0.9.3"]))
    r.ver, r.prev = "0.9.3", "v0.9.2"
    ev = r.s_device()
    need = ["T0", "T1"] + (["T2"] if full else [])
    assert calls == [p.split("   (")[0] for p in rel.device_plan("0.9.3", need)]
    assert ev.startswith(f"tiers needed: {' + '.join(need)}") and "T1 hil_scan --tier must: exit 0" in ev
    if full:
        assert "hil_cpu --worst marimba: worst 1700" in ev and "vib_sampleback marimba: 61 keys" in ev
        assert "hil_jack marimba: SNR 70.5" in ev and "every row ok" in ev
    else:
        assert "T2 not run (the map: no engine / DSP file changed; --full forces it)" in ev
        assert not [c for c in calls if "hil_cpu" in c or "hil_jack" in c]
    assert not (hil / "DEVICE.lockdir").exists()


def m_row(check, ok=True, known=None, setting=""):
    r = dict(check=check, setting=setting, usb="1", jack="1", crit="c", status="ok" if ok else "FAIL", ok=ok)
    if known:
        r.update(status="KNOWN", ok=True, known=known)
    return r


def m_report(**extra):
    s = {n: [m_row("x")] for n in rel.MARIMBA_MUST + rel.MARIMBA_FX}
    s["marimba_jump"] += [m_row("comp (-20 dB 4:1, MKUP 15): on vs off", ok=False),       # a stale effect limit
                          m_row("MARIMBA re ST77, A3-E4-A4 v100")]
    s["marimba_roll"].append(m_row("pumping", known="USER DECISION"))
    s["marimba_vel"].append(m_row("keys C2..C7: level span", ok=False))
    for n, rows in extra.items():
        s[n] = s[n] + rows
    return dict(suites=s, takes=[])


def test_marimba_scan_gate():
    ev = rel.check_marimba_scan(m_report())
    assert "1 KNOWN" in ev and "1 other row(s) failed (not gating)" in ev and "level span" in ev
    for suite, row in (("marimba_voice", m_row("STRIKE (CC 28) 0 vs 64", ok=False, setting="key 60 v100")),
                       ("marimba_fx", m_row("takes: full scale / clicks", ok=False)),
                       ("marimba_jump", m_row("drive (DRV ON, DRIVE 40): clicks at the switches", ok=False)),
                       ("marimba_jump", m_row("MARIMBA re ST77, A3-E4-A4 v100", ok=False)),
                       ("marimba_jump", m_row("FX bypass (CC 111) with everything on", ok=False)),
                       ("marimba_fx", m_row("suite error", ok=False))):
        with pytest.raises(rel.Stop, match="must pass"):
            rel.check_marimba_scan(m_report(**{suite: [row]}))
    rep = m_report()
    del rep["suites"]["marimba_decay"]
    with pytest.raises(rel.Stop, match="missing"):
        rel.check_marimba_scan(rep)


def test_marimba_jack_and_sampleback_checks():
    rep = dict(marimba=dict(loud=dict(jack_peak_db=-15.3), snr_db=70.5), snr_vs_st77_db=-3.8,
               tails={"C4": dict(ok=True)}, idle_ok=True, idle={})
    assert "SNR 70.5" in rel.check_jack_marimba(rep)
    for bad in (dict(tails={"C7 v8": dict(ok=False)}), dict(idle_ok=False),
                dict(marimba=dict(loud=dict(jack_peak_db=-60.0), snr_db=20.0))):
        with pytest.raises(rel.Stop):
            rel.check_jack_marimba(dict(rep, **bad))
    assert "61 keys, 0 outside" in rel.check_sampleback("...\n61 notes, 0 outside Gate VD-M. Recordings: x")
    for bad in ("61 notes, 2 outside Gate VD-M.", "Traceback"):
        with pytest.raises(rel.Stop):
            rel.check_sampleback(bad)


def test_device_done_needs_the_same_build(tmp_path, monkeypatch):
    """--no-device --device-done: the commit says the FM-1 tests ran on this exact build only when the sha256 matches
    (0.9.4's release commit read "NOT tested" although the full FM-1 scan had run on the same binary) and the tiers
    that ran cover the ones the diff needs"""
    changed = ["firmware/src/ui.c"]
    monkeypatch.setattr(rel, "sh", lambda cmd, **kw: (0, "".join(f + "\n" for f in changed)))
    monkeypatch.setattr(rel.Release, "has_move", lambda self: False)   # (the FM-1's section here: test_release_move)
    j = tmp_path / "done.json"

    def release(tiers, sha="ab" * 32, extra=()):
        d = dict(sha256="ab" * 32, runs=["hil_scan --tier must", "hil_cpu"])
        if tiers is not None:
            d["tiers"] = tiers
        j.write_text(json.dumps(d))
        r = rel.Release(rel.parse_args(["0.9.9", "--no-device", "--device-done", str(j)] + list(extra)))
        r.sha, r.prev = sha, "v0.9.8"
        return r
    assert release(["T1"]).device_done() == ("FM-1: tested before the release on this exact build (sha256 equal), "
                                             "tiers T1 (needed T1): hil_scan --tier must; hil_cpu")
    assert "tiers T1+T2 (needed T1)" in release(["T1", "T2"]).device_done()
    with pytest.raises(rel.Stop, match="sha256"):
        release(["T1"], sha="cd" * 32).device_done()
    with pytest.raises(rel.Stop, match=r"tiers \(none recorded\) do not cover the needed \['T1'\]"):
        release(None).device_done()                                    # the old format: no tiers recorded
    with pytest.raises(rel.Stop, match=r"missing T2.*T2: --full"):
        release(["T1"], extra=["--full"]).device_done()
    changed[:] = ["firmware/src/rhodes.c"]
    with pytest.raises(rel.Stop, match=r"missing T2.*T2: the map: engine:rhodes changed"):
        release(["T1"]).device_done()
    assert "needed T1+T2" in release(["T1", "T2"]).device_done()
    assert rel.Release(rel.parse_args(["0.9.9", "--no-device"])).device_done() is None


def test_device_done_is_checked_at_step_4(tree, monkeypatch, capsys):
    """a dry run with --device-done checks it at step 4, once the build's sha256 is known (not skipped)"""
    import hashlib
    j = tree / "done.json"
    sha = hashlib.sha256(b"fw").hexdigest()                           # (the fake build writes b"fw")
    j.write_text(json.dumps(dict(sha256=sha, tiers=["T1"], runs=["hil_scan --tier must"])))
    monkeypatch.setattr(rel, "sh", fake_shell(str(tree), []))
    assert rel.main(["patch", "--dry-run", "--no-device", "--device-done", str(j), "--no-emulator"]) == 0
    o = capsys.readouterr().out
    assert " 4  FM-1           done     tiers needed: T0 + T1" in o and "tiers T1 (needed T1)" in o
    monkeypatch.setattr(rel, "sh", fake_shell(str(tree), [], changed=["firmware/src/fx.c"]))
    assert rel.main(["patch", "--dry-run", "--no-device", "--device-done", str(j), "--no-emulator"]) == 1
    o = capsys.readouterr().out
    assert " 4  FM-1           FAILED" in o and "missing T2" in o and " 5  docs           not run" in o


def test_no_session_links_in_the_repo():
    """the repo is public: no Claude session links, 'Generated with' footers or Co-Authored-By trailers in any tracked
    file (the user, 2026-10-20)"""
    import subprocess
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    files = subprocess.run(["git", "ls-files"], cwd=root, capture_output=True, text=True).stdout.split("\n")
    bad = []
    for f in files:
        if not f or f == "CLAUDE.md":
            continue
        try:
            t = open(os.path.join(root, f), encoding="utf-8").read()
        except (UnicodeDecodeError, IsADirectoryError, FileNotFoundError):
            continue
        if "claude.ai/" + "code/session" in t or "Generated with [" + "Claude" in t or "Co-Authored-By: " + "Claude" in t:
            bad.append(f)
    assert not bad, bad


# ---- step 7: a green ci.yml run on a commit with the identical git tree is reused (no second ~38 min run) ----

M, Q, OTHER = "m" * 40, "a" * 40, "b" * 40      # main's merge commit M has the PR head Q's tree
TREE = "7" * 40
GREEN_JOBS = [{"name": "host", "conclusion": "success"}, {"name": "mpc", "conclusion": "success"}]


def gh_shell(trees, runs, views, calls):
    """git rev-parse <sha>^{tree} / gh api commits/<sha> answer from trees (local: only M), gh run list --status
    success answers runs, gh run view <id> answers views[id]; gh run watch must not be reached for a reused run"""
    def fake(cmd, check=True, input=None, timeout=None, quiet=False):
        calls.append(cmd)
        if cmd[:2] == ["git", "rev-parse"]:
            sha = cmd[-1].split("^")[0]
            return (0, trees[sha] + "\n") if sha == M else (128, "")
        if cmd[:2] == ["gh", "api"]:
            sha = cmd[2].rsplit("/", 1)[1]
            return (0, trees[sha] + "\n") if sha in trees else (1, "HTTP 404")
        if cmd[:3] == ["gh", "run", "list"]:
            assert "--status" in cmd and cmd[cmd.index("--workflow") + 1] == "ci.yml"
            return 0, json.dumps(runs)
        if cmd[:3] == ["gh", "run", "view"]:
            return 0, json.dumps(views[cmd[3]])
        pytest.fail(f"unexpected command {cmd}")
    return fake


def ci_row(i, sha, conclusion="success", status="completed"):
    return {"databaseId": i, "headSha": sha, "headBranch": "release-095", "status": status,
            "conclusion": conclusion, "event": "pull_request"}


def test_same_tree_ci_run_is_reused(monkeypatch, capsys):
    calls = []
    runs = [ci_row(5, OTHER), ci_row(4, Q)]
    views = {"4": {"conclusion": "success", "jobs": GREEN_JOBS, "url": "https://github.com/x/actions/runs/4"}}
    monkeypatch.setattr(rel, "sh", gh_shell({M: TREE, Q: TREE, OTHER: "8" * 40}, runs, views, calls))
    ev = rel.same_tree_run("ci.yml", M)
    assert ev and "runs/4: success on aaaaaaaaaa (pull_request, release-095)" in ev
    assert f"git tree {TREE[:10]} is identical to {M[:10]}'s" in ev and "reused" in ev
    assert "reused" in capsys.readouterr().out                       # printed: which run and why
    assert not any(c[:3] == ["gh", "run", "watch"] for c in calls)


def test_different_tree_waits_for_a_run_on_the_sha(monkeypatch):
    calls = []
    runs = [ci_row(4, Q)]
    monkeypatch.setattr(rel, "sh", gh_shell({M: TREE, Q: "9" * 40}, runs, {}, calls))
    assert rel.same_tree_run("ci.yml", M) is None
    assert not any(c[:3] == ["gh", "run", "view"] for c in calls)
    # step 7 then falls back to wait_run on M itself
    waited = []
    monkeypatch.setattr(rel, "wait_run", lambda wf, sha, **kw: waited.append((wf, sha)) or f"{wf} waited on {sha}")
    assert (rel.same_tree_run("ci.yml", M) or rel.wait_run("ci.yml", M)) == f"ci.yml waited on {M}"
    assert waited == [("ci.yml", M)]


@pytest.mark.parametrize("runs,views,trees", [
    ([ci_row(4, Q, conclusion="failure")], {}, {M: TREE, Q: TREE}),                 # not success
    ([ci_row(4, Q, status="in_progress")], {}, {M: TREE, Q: TREE}),                 # not finished
    ([ci_row(4, M)], {}, {M: TREE}),                                                # the sha itself: wait_run's job
    ([ci_row(4, Q)], {}, {M: TREE}),                                                # Q's tree unknown
    ([ci_row(4, Q)], {"4": {"conclusion": "success", "url": "u", "jobs": [GREEN_JOBS[0], {
        "name": "mpc", "conclusion": "skipped"}]}}, {M: TREE, Q: TREE}),  # a job not green
    ([ci_row(4, Q)], {"4": {"conclusion": "success", "url": "u", "jobs": []}}, {M: TREE, Q: TREE}),  # no jobs
])
def test_same_tree_needs_everything_green(monkeypatch, runs, views, trees):
    monkeypatch.setattr(rel, "sh", gh_shell(trees, runs, views, []))
    assert rel.same_tree_run("ci.yml", M) is None


def test_same_tree_a_skipped_docs_job_is_reused(monkeypatch):
    # ci.yml skips docs on a code change: v0.9.12's step 7 waited (and stopped) on it; required jobs must still succeed
    jobs = [{"name": "host", "conclusion": "success"}, {"name": "mpc", "conclusion": "success"},
            {"name": "docs", "conclusion": "skipped"}]
    assert rel.jobs_green([(j["name"], j["conclusion"]) for j in jobs], rel.CI_NEED)
    assert not rel.jobs_green([("host", "success"), ("mpc", "skipped")], rel.CI_NEED)
    assert not rel.jobs_green([("host", "success"), ("docs", "failure"), ("mpc", "success")], rel.CI_NEED)
    assert not rel.jobs_green([("host", "success")], rel.CI_NEED)                       # a required job missing


# ---- step 8: the emulator ----

def test_release_yml_deploys_the_emulator(tmp_path):
    assert rel.workflow_deploys_pages()                      # this repo's release.yml has the pages deploy
    (tmp_path / "old.yml").write_text("jobs: {release: {steps: [{run: gh release create}]}}\n")
    assert not rel.workflow_deploys_pages(str(tmp_path / "old.yml"))
    assert not rel.workflow_deploys_pages(str(tmp_path / "missing.yml"))


def test_emulator_step_picks_verify_or_the_local_fallback(monkeypatch):
    r = rel.Release(rel.parse_args(["0.9.9"]))
    monkeypatch.setattr(r, "emulator_verify", lambda: "verified")
    monkeypatch.setattr(r, "emulator_local", lambda: "local")
    monkeypatch.setattr(rel, "workflow_deploys_pages", lambda: True)
    assert r.s_emulator() == "verified"
    monkeypatch.setattr(rel, "workflow_deploys_pages", lambda: False)
    assert r.s_emulator() == "local"


def g(cwd, *a):
    import subprocess
    return subprocess.run(["git", "-C", str(cwd), "-c", "user.name=t", "-c", "user.email=t@t", *a], check=True,
                          capture_output=True, text=True).stdout.strip()


@pytest.fixture
def pages_origin(tmp_path, monkeypatch):
    """ROOT: a clone whose origin has the tag v0.9.9 (web/index.html, web/app.js) and gh-pages (that emulator)"""
    import subprocess
    src = tmp_path / "src"
    (src / "web").mkdir(parents=True)
    g(src, "init", "-q", "-b", "main")
    for f in ("index.html", "app.js"):
        (src / "web" / f).write_text("page " + f)
    g(src, "add", "-A")
    g(src, "commit", "-q", "-m", "main")
    g(src, "tag", "v0.9.9")
    g(src, "checkout", "-q", "--orphan", "gh-pages")
    g(src, "rm", "-r", "-q", "-f", ".")
    pages = {"index.html": "page index.html", "app.js": "page app.js", "frodhes.js": "js", "frodhes.wasm": "wasm",
             "version.js": 'window.FRODHES_VERSION = "0.9.9";\n', ".nojekyll": ""}
    for f, t in pages.items():
        (src / f).write_text(t)
    g(src, "add", "-A")
    g(src, "commit", "-q", "-m", "Emulator 0.9.9")
    g(src, "checkout", "-q", "main")
    subprocess.run(["git", "clone", "-q", str(src), str(tmp_path / "root")], check=True)
    g(tmp_path / "root", "fetch", "-q", "--tags")
    monkeypatch.setattr(rel, "ROOT", str(tmp_path / "root"))
    monkeypatch.setattr(rel.time, "sleep", lambda s: None)
    live = {f: __import__("hashlib").sha256(t.encode()).hexdigest() for f, t in pages.items()}
    monkeypatch.setattr(rel, "fetch_sha", lambda url: live.get(url.rsplit("/", 1)[1]))
    return src, live


def test_emulator_verify_checks_gh_pages_and_the_live_files(pages_origin, monkeypatch):
    src, live = pages_origin
    r = rel.Release(rel.parse_args(["0.9.9"]))
    r.ver = "0.9.9"
    ev = r.emulator_verify()
    assert "verify only" in ev and "Emulator 0.9.9" in ev and "version.js says 0.9.9" in ev
    assert "every file's sha256 = the expected one" in ev
    live["frodhes.wasm"] = "0" * 64                                  # the CDN serves something else
    with pytest.raises(rel.Stop, match="still differs.*frodhes.wasm"):
        r.emulator_verify()
    r.ver = "0.9.10"                                                 # gh-pages has another version's page
    with pytest.raises(rel.Stop):
        r.emulator_verify()


def test_emulator_verify_refuses_a_page_not_from_the_tag(pages_origin):
    src, _ = pages_origin
    g(src, "checkout", "-q", "gh-pages")
    (src / "app.js").write_text("something else")
    g(src, "commit", "-qam", "Emulator 0.9.9")
    g(src, "checkout", "-q", "main")
    r = rel.Release(rel.parse_args(["0.9.9"]))
    r.ver = "0.9.9"
    with pytest.raises(rel.Stop, match="app.js is not v0.9.9's web/app.js"):
        r.emulator_verify()


def test_dist_version_and_the_selftest_version_gate(tmp_path, monkeypatch):
    assert rel.dist_version(str(tmp_path)) is None
    (tmp_path / "version.js").write_text('window.FRODHES_VERSION = "0.9.9";\n')
    assert rel.dist_version(str(tmp_path)) == "0.9.9"
    (tmp_path / "version.js").write_text('window.FRODHES_VERSION = "dev";\n')
    assert rel.dist_version(str(tmp_path)) == "dev"
    with pytest.raises(rel.Stop, match="says 'dev', not '0.9.9'"):            # before any browser starts
        rel.web_selftest(str(tmp_path), "0.9.9")
    (tmp_path / "version.js").write_text("window.FRODHES_VERSION = 0;\n")
    with pytest.raises(rel.Stop, match="malformed"):
        rel.web_selftest(str(tmp_path))


def test_main_web_selftest(monkeypatch, capsys):
    seen = []
    monkeypatch.setattr(rel, "web_selftest", lambda d, v=None: seen.append((d, v)) or "selftest ok")
    assert rel.main(["--web-selftest", "web/dist", "0.9.9"]) == 0
    assert seen == [(os.path.abspath("web/dist"), "0.9.9")] and "selftest ok" in capsys.readouterr().out

    def bad(d, v=None):
        raise rel.Stop("no sound")
    monkeypatch.setattr(rel, "web_selftest", bad)
    assert rel.main(["--web-selftest", "web/dist"]) == 1 and "FAIL: no sound" in capsys.readouterr().out


# ---- main is protected (enforce_admins): the release goes in through a PR, release.py never pushes main ----

def test_real_run_hands_off_the_pr_and_pushes_nothing(tree, monkeypatch, capsys):
    calls = []
    monkeypatch.setattr(rel, "sh", fake_shell(str(tree), calls))
    assert rel.main(["patch", "--no-device", "--no-emulator", "--yes",
                     "--plugin-tested", "macos windows linux-x86_64 linux-aarch64"]) == 3   # 3: handed off
    o = capsys.readouterr().out
    assert any(c.startswith("git commit") for c in calls)                           # the release commit, local
    assert not [c for c in calls if " push" in c or "tag -a" in c or "gh pr" in c or "gh release" in c], calls
    assert "git push origin HEAD:refs/heads/release-0.9.3" in o and "--after-merge" in o
    assert "gh pr create --base main --head release-0.9.3" in o
    assert " 7  publish        handoff" in o and " 8  emulator       not run" in o and " 9  verify         not run" in o


def merged_shell(root, calls, tree_rc="T1", tree_head="T1", ahead="0", recorded=None, later=""):
    base = fake_shell(root, calls)
    recorded = recorded or hashlib.sha256(b"fw").hexdigest()              # (fake_shell's build writes b"fw")

    def sh(cmd, check=True, input=None, timeout=None, quiet=False):
        s = cmd if isinstance(cmd, str) else " ".join(cmd)
        replies = {"git log -1 --format=%H --diff-filter=A -- docs/releases/v0.9.3.md": "rc0123456789\n",
                   "git rev-parse rc0123456789^{tree}": tree_rc + "\n", "git rev-parse HEAD^{tree}": tree_head + "\n",
                   "git log -1 --format=%B rc0123456789": f"Release 0.9.3 ... the release build sha256 {recorded}); x\n",
                   "git rev-list --count origin/main..HEAD": ahead + "\n", "git tag --list v0.9.3": "",
                   "git diff --name-only rc0123456789 HEAD": later}
        if s in replies:
            calls.append(s)
            return 0, replies[s]
        if s.startswith("gh release download"):
            calls.append(s)
            d = cmd[cmd.index("-D") + 1]
            open(os.path.join(d, "frodhes-0.9.3.fwsc"), "wb").write(b"fw")
            return 0, ""
        return base(cmd, check, input, timeout, quiet)
    return sh


def after_merge_tree(tree):
    for f in os.listdir(tree / "docs" / "changes"):
        (tree / "docs" / "changes" / f).unlink()
    (tree / "docs" / "releases" / "v0.9.3.md").write_text("**Frodhes 0.9.3**\n")


def test_after_merge_tags_main_without_pushing_it(tree, monkeypatch, capsys):
    after_merge_tree(tree)
    calls = []
    monkeypatch.setattr(rel, "sh", merged_shell(str(tree), calls))
    monkeypatch.setattr(rel, "same_tree_run", lambda wf, sha: "ci.yml: the PR's green run on the same tree, reused")
    monkeypatch.setattr(rel, "wait_run", lambda wf, sha, **kw: f"{wf} green")
    rel.main(["0.9.3", "--after-merge", "--no-emulator", "--yes"])
    o = capsys.readouterr().out
    assert "git tag -a v0.9.3 -m Frodhes 0.9.3" in calls and "git push origin v0.9.3" in calls
    assert not [c for c in calls if "HEAD:main" in c or "push origin main" in c]
    assert not [c for c in calls if c in ("make test",) or c.startswith("make pytest")]   # tested before the PR
    assert "./build.sh --c1 --release 0.9.3" in calls
    assert " 7  publish        done" in o and " 4  FM-1           skipped  --after-merge" in o
    assert "release asset sha256" in o


def test_after_merge_tags_only_after_every_package_built(tree, monkeypatch, capsys):
    """0.9.18: tagged, then release.yml's MPC build never got a runner. The tag waits for ci.yml (its mpc job:
    RUN_NEED) and plugin.yml (the four platforms) green on the release's tree; a plugin run not green: no tag"""
    assert rel.RUN_NEED["ci.yml"] == ("host", "mpc")
    assert rel.RUN_NEED["plugin.yml"] == ("macos", "windows", "linux x86_64", "linux aarch64")
    after_merge_tree(tree)
    calls, seen = [], []
    monkeypatch.setattr(rel, "sh", merged_shell(str(tree), calls))
    monkeypatch.setattr(rel, "same_tree_run", lambda wf, sha: seen.append(wf) or None)

    def wait(wf, sha, **kw):
        seen.append((wf, kw.get("need")))
        if wf == "plugin.yml":
            raise rel.Stop("plugin.yml run: macos cancelled")
        return f"{wf} green"
    monkeypatch.setattr(rel, "wait_run", wait)
    assert rel.main(["0.9.3", "--after-merge", "--no-emulator", "--yes"]) == 1
    assert ("plugin.yml", rel.PLUGIN_NEED) in seen and ("ci.yml", rel.CI_NEED) in seen
    assert not [c for c in calls if "tag -a" in c or "push origin v0.9.3" in c]
    assert "plugin.yml run: macos cancelled" in capsys.readouterr().out


@pytest.mark.parametrize("kw,why", [(dict(tree_head="T2"), "is not the release commit"),
                                    (dict(tree_head="T2", later="firmware/src/fx.c\ntools/ci_gate.sh\n"),
                                     "is not the release commit"),
                                    (dict(ahead="1"), "not on origin/main"),
                                    (dict(recorded="e" * 64), "not the one the release commit records")])
def test_after_merge_refuses_another_tree_or_build(tree, monkeypatch, capsys, kw, why):
    after_merge_tree(tree)
    calls = []
    monkeypatch.setattr(rel, "sh", merged_shell(str(tree), calls, **kw))
    assert rel.main(["0.9.3", "--after-merge", "--no-emulator", "--yes"]) == 1
    assert why in capsys.readouterr().out
    assert not [c for c in calls if "tag -a" in c or " push" in c]


def test_after_merge_allows_only_release_machinery_after_the_release_commit(tree, monkeypatch, capsys):
    # v0.9.12: tools/ci_gate.sh, release.yml and release.py were fixed after the release commit; nothing that ships
    after_merge_tree(tree)
    calls = []
    later = ".github/workflows/release.yml\ntools/ci_gate.sh\ntools/release.py\ntests/py/test_release_tool.py\n"
    monkeypatch.setattr(rel, "sh", merged_shell(str(tree), calls, tree_head="T2", later=later))
    monkeypatch.setattr(rel, "same_tree_run", lambda wf, sha: "ci.yml: green on this tree")
    monkeypatch.setattr(rel, "wait_run", lambda wf, sha, **kw: f"{wf} green")
    rel.main(["0.9.3", "--after-merge", "--no-emulator", "--yes"])
    o = capsys.readouterr().out
    assert "only the release machinery changed" in o and "git tag -a v0.9.3 -m Frodhes 0.9.3" in calls
    assert "./build.sh --c1 --release 0.9.3" in calls                      # the build's sha256 is still checked


def test_after_merge_allows_host_tests_after_the_release_commit(tree, monkeypatch, capsys):
    # v0.9.17: the release PR's CI fix touched a host test and two tools no build reads; nothing that ships
    after_merge_tree(tree)
    calls = []
    later = "tools/gen_ext_vel.py\ntools/test_map.py\ntests/py/test_cc79_selectors.py\n"
    monkeypatch.setattr(rel, "sh", merged_shell(str(tree), calls, tree_head="T2", later=later))
    monkeypatch.setattr(rel, "same_tree_run", lambda wf, sha: "ci.yml: green on this tree")
    monkeypatch.setattr(rel, "wait_run", lambda wf, sha, **kw: f"{wf} green")
    rel.main(["0.9.3", "--after-merge", "--no-emulator", "--yes"])
    assert "git tag -a v0.9.3 -m Frodhes 0.9.3" in calls and "./build.sh --c1 --release 0.9.3" in calls
    assert not rel.release_infra("tools/build.py") and not rel.release_infra("firmware/src/ext_vel.h")
    assert rel.release_infra("tools/plugin_pack.sh") and rel.release_infra("docs/PLUGIN.md")   # packaging, no code
    assert not rel.release_infra("plugin/src/bridge.c") and not rel.release_infra("docs/MANUAL.md")


def test_after_merge_needs_a_version():
    with pytest.raises(SystemExit):
        rel.parse_args(["patch", "--after-merge"])
    with pytest.raises(SystemExit):
        rel.parse_args(["0.9.3", "--after-merge", "--dry-run"])


def test_release_commit_records_the_plugin_platforms(tree, monkeypatch, capsys):
    """release.yml attaches only the plugin packages the release commit's "Plugin tested:" line names and
    tools/release_assets.sh requires all of them: step 5 refuses to commit without all four platforms"""
    msgs = []
    for plug, ok in (("", False), ("macos windows", False), ("macos,windows,linux-x86_64,linux-arm", False),
                     ("macos windows linux-x86_64 linux-aarch64", True)):
        calls = []
        base = fake_shell(str(tree), calls)

        def sh(cmd, check=True, input=None, timeout=None, quiet=False, base=base):
            if isinstance(cmd, list) and cmd[:2] == ["git", "commit"]:
                msgs.append(input)
            return base(cmd, check=check, input=input, timeout=timeout, quiet=quiet)
        monkeypatch.setattr(rel, "sh", sh)
        code = rel.main(["patch", "--no-device", "--no-emulator", "--yes", "--plugin-tested", plug])
        o = capsys.readouterr().out
        assert (code == 3) == ok, o
        assert ("--plugin-tested" in o and "FAIL" in o) != ok, o
    rel.main(["patch", "--dry-run", "--no-device", "--no-emulator"])           # a dry run warns, still shows the notes
    o = capsys.readouterr().out
    assert "WARNING, a real run stops here: --plugin-tested lacks" in o and "docs/releases/v0.9.3.md -----" in o, o
    assert len(msgs) == 1 and "\nPlugin tested: macos windows linux-x86_64 linux-aarch64\n" in msgs[0], msgs


def test_step3_is_reused_on_the_same_head(tree, monkeypatch, capsys):
    """a passed step 3 (a clean tree) is recorded; the next run of the version on the same HEAD runs only the builds,
    and they must give the recorded sha256; another HEAD, a dirty tree or --no-step3-cache runs the tests again"""
    monkeypatch.setattr(rel, "step3_cache_dir", lambda: str(tree / "build" / "release-step3"))

    def run(extra=(), head="abcdef1234567890", dirty=""):
        calls = []
        base = fake_shell(str(tree), calls)

        def sh(cmd, check=True, input=None, timeout=None, quiet=False):
            s = cmd if isinstance(cmd, str) else " ".join(cmd)
            if s == "git rev-parse HEAD":
                calls.append(s)
                return 0, head + "\n"
            if s == "git status --porcelain --untracked-files=no":
                calls.append(s)
                return 0, dirty
            return base(cmd, check=check, input=input, timeout=timeout, quiet=quiet)
        monkeypatch.setattr(rel, "sh", sh)
        rel.main(["patch", "--dry-run", "--no-device", "--no-emulator", *extra])
        return calls, capsys.readouterr().out

    calls, o = run()
    assert "make test" in calls and (tree / "build" / "release-step3" / "0.9.3-abcdef1234567890.json").exists()
    calls, o = run()
    assert "make test" not in calls and "./build.sh --c1 --release 0.9.3" in calls, calls
    assert "step 3's record" in o and "the builds' sha256 = the recorded run's" in o
    for extra, head, dirty in ((["--no-step3-cache"], "abcdef1234567890", ""), ((), "1234567890abcdef", ""),
                               ((), "abcdef1234567890", " M tools/x.py\n")):
        calls, o = run(extra, head, dirty)
        assert "make test" in calls, (extra, head, dirty)
    rec = tree / "build" / "release-step3" / "0.9.3-abcdef1234567890.json"
    d = json.loads(rec.read_text())
    d["sha256"] = "0" * 64                                      # a different build than the recorded one: stop
    rec.write_text(json.dumps(d))
    calls, o = run()
    assert "make test" not in calls and "not reproducible" in o and "FAIL" in o


def test_device_done_refuses_a_pending_record(tmp_path, monkeypatch):
    """a draft --device-done (verdict PENDING, written while the device runs go on) passes a dry run with a warning
    and stops a real run"""
    monkeypatch.setattr(rel, "sh", lambda *a, **k: (0, "firmware/src/usb.c\n"))
    f = tmp_path / "d.json"
    f.write_text(json.dumps({"fm1": {"sha256": "ab" * 32, "tiers": ["T1", "T2"], "verdict": "PENDING", "runs": []}}))

    def release(extra):
        r = rel.Release(rel.parse_args(["0.9.9", "--no-device", "--device-done", str(f), "--full", *extra]))
        r.ver, r.prev, r.sha = "0.9.9", "v0.9.8", "ab" * 32
        monkeypatch.setattr(r, "has_move", lambda: False)
        return r
    assert "a real run stops here: the record is not passed (fm1: verdict 'PENDING')" in release(["--dry-run"]).device_done()
    with pytest.raises(rel.Stop, match="not passed"):
        release([]).device_done()


def test_step3_is_reused_on_a_tools_only_descendant(tree, monkeypatch, capsys):
    """a passed step 3 on an ancestor of HEAD is reused when only tools/*.py and tests/py/test_*.py changed since:
    only their tests run (the changed test, every test naming a changed tool), then the builds; a firmware file,
    tools/build.py or a non-ancestor runs everything"""
    cdir = tree / "build" / "release-step3"
    monkeypatch.setattr(rel, "step3_cache_dir", lambda: str(cdir))
    (tree / "tests" / "py").mkdir(parents=True)
    (tree / "tests" / "py" / "test_move_hil.py").write_text("import move_hil\n")
    (tree / "tests" / "py" / "test_other.py").write_text("from move_hil import x\n")
    (tree / "tests" / "py" / "test_unrelated.py").write_text("import gate_r\n")

    def run(head, diff="", ancestor=True):
        calls = []
        base = fake_shell(str(tree), calls)

        def sh(cmd, check=True, input=None, timeout=None, quiet=False):
            s = cmd if isinstance(cmd, str) else " ".join(cmd)
            calls.append(s)
            if s == "git rev-parse HEAD":
                return 0, head + "\n"
            if s.startswith("git merge-base --is-ancestor"):
                return (0 if ancestor else 1), ""
            if s.startswith("git diff --name-only aaaa"):
                return 0, diff
            return base(cmd, check=check, input=input, timeout=timeout, quiet=quiet)
        monkeypatch.setattr(rel, "sh", sh)
        rel.main(["patch", "--dry-run", "--no-device", "--no-emulator"])
        return calls, capsys.readouterr().out

    calls, o = run("aaaa000000000000")                                  # the full step 3, recorded
    assert "make test" in calls and (cdir / "0.9.3-aaaa000000000000.json").exists()
    calls, o = run("bbbb000000000000", "tools/move_hil.py\ntests/py/test_move_hil.py\n")
    py = [c for c in calls if " -m pytest " in c]
    assert "make test" not in calls and "make pytest PY=" + rel.PY not in calls, calls
    assert py and py[0].endswith("tests/py/test_move_hil.py tests/py/test_other.py"), py
    assert "an ancestor of this HEAD bbbb000000" in o and (cdir / "0.9.3-bbbb000000000000.json").exists()
    for head, diff, anc in (("cccc000000000000", "tools/move_hil.py\nfirmware/src/fx.c\n", True),
                            ("dddd000000000000", "tools/build.py\n", True),
                            ("eeee000000000000", "tools/move_hil.py\n", False)):
        calls, o = run(head, diff, anc)
        assert "make test" in calls, (head, diff)


def test_step3_keeps_what_passed_and_a_gate_r_baseline_reruns_gate_r(tree, monkeypatch, capsys):
    """a step 3 that stops at Gate R keeps make test and make pytest; a descendant that only re-saves the Gate R
    baseline runs Gate R (and nothing it already passed), then the builds"""
    cdir = tree / "build" / "release-step3"
    monkeypatch.setattr(rel, "step3_cache_dir", lambda: str(cdir))

    def run(head, diff="", gate_r_fails=False):
        calls = []
        base = fake_shell(str(tree), calls)

        def sh(cmd, check=True, input=None, timeout=None, quiet=False):
            s = cmd if isinstance(cmd, str) else " ".join(cmd)
            calls.append(s)
            if s == "git rev-parse HEAD":
                return 0, head + "\n"
            if s.startswith("git merge-base --is-ancestor"):
                return 0, ""
            if s.startswith("git diff --name-only aaaa"):
                return 0, diff
            if s.endswith("tools/gate_r.py") and gate_r_fails:
                raise rel.Stop("Gate R: 7 of 130 renders differ")
            return base(cmd, check=check, input=input, timeout=timeout, quiet=quiet)
        monkeypatch.setattr(rel, "sh", sh)
        rel.main(["patch", "--dry-run", "--no-device", "--no-emulator"])
        return calls, capsys.readouterr().out

    calls, o = run("aaaa000000000000", gate_r_fails=True)
    rec = json.loads((cdir / "0.9.3-aaaa000000000000.json").read_text())
    assert rec["passed"] == ["make test", "make pytest"] and "sha256" not in rec, rec
    calls, o = run("bbbb000000000000", rel.GATE_R_BASE + "\n")
    assert "make test" not in calls and "make pytest PY=" + rel.PY not in calls, calls
    assert any(c.endswith("tools/gate_r.py") for c in calls) and "./build.sh --c1 --release 0.9.3" in calls, calls
    rec = json.loads((cdir / "0.9.3-bbbb000000000000.json").read_text())
    assert rec["passed"] == ["make test", "make pytest", "gate_r"] and rec["sha256"], rec
    calls, o = run("aaaa000000000000")                  # the same HEAD again: Gate R still to run there
    assert "make test" not in calls and any(c.endswith("tools/gate_r.py") for c in calls), calls


# ---- step 10: main's release.json (Schwung Manager's update check) through a PR ----
def relj_shell(calls, assets, main_versions, written):
    """git / gh for step 10: main's release.json answers main_versions in turn (None: no file), the temporary worktree
    is made for real (the step writes into it), what was committed is kept in written"""
    seq = list(main_versions)

    def sh(cmd, check=True, input=None, timeout=None, quiet=False):
        s = cmd if isinstance(cmd, str) else " ".join(cmd)
        calls.append(s)
        if s.startswith("gh release view"):
            return 0, json.dumps({"assets": [{"name": a} for a in assets]})
        if s.startswith("git show origin/main:release.json"):
            v = seq.pop(0) if len(seq) > 1 else seq[0]
            return (1, "fatal: no such path") if v is None else (0, json.dumps(rel.move_catalog.release_json(
                v, rel.REPO, rel.MOVE_STABLE)))
        if s.startswith("git worktree add"):
            os.makedirs(cmd[-2])
            return 0, ""
        if s.startswith("git -C") and " commit " in s:
            written.append(open(os.path.join(cmd[2], "release.json")).read())
            return 0, ""
        if s.startswith("git -C") and s.endswith("rev-parse HEAD"):
            return 0, "abc1234567890\n"
        if s.startswith("gh pr create"):
            return 0, "https://github.com/leonardoMirabal/frodhes/pull/99\n"
        return 0, ""
    return sh


def relj_release(monkeypatch, tmp_path, calls, assets, main_versions, written, downloads=True):
    monkeypatch.setattr(rel, "ROOT", str(tmp_path))
    os.makedirs(tmp_path / "build", exist_ok=True)
    monkeypatch.setattr(rel, "sh", relj_shell(calls, assets, main_versions, written))
    monkeypatch.setattr(rel, "resolve", lambda url: (None, "a" * 64 if downloads else None))
    waited = []
    monkeypatch.setattr(rel, "wait_run", lambda wf, sha, **kw: waited.append((wf, sha, kw)) or f"{wf} green")
    r = rel.Release(rel.parse_args(["0.9.3", "--after-merge"]))
    r.ver = "0.9.3"
    return r, waited


def test_release_json_goes_in_through_a_pr(monkeypatch, tmp_path):
    calls, written = [], []
    r, waited = relj_release(monkeypatch, tmp_path, calls, [rel.MOVE_STABLE, "frodhes.fwsc"], ["0.9.2", "0.9.3"],
                             written)
    ev = r.s_release_json()
    assert json.loads(written[0]) == {"version": "0.9.3", "download_url":
                                      f"https://github.com/{rel.REPO}/releases/download/v0.9.3/{rel.MOVE_STABLE}"}
    order = [next(i for i, c in enumerate(calls) if c.startswith(p)) for p in
             ("git worktree add", "git -C", "gh pr create", "gh pr merge")]
    assert order == sorted(order)
    assert any(c.endswith("push origin HEAD:refs/heads/release-json-0.9.3") for c in calls)
    assert not [c for c in calls if "HEAD:main" in c or c.endswith("push origin main")]   # main only through the PR
    assert any(c.startswith("git worktree remove") and "--force" not in c for c in calls)
    assert waited == [("ci.yml", "abc1234567890", dict(ok=("success", "skipped"), need=rel.CI_NEED))]
    assert "gh pr merge https://github.com/leonardoMirabal/frodhes/pull/99 -R leonardoMirabal/frodhes --merge " \
           "--delete-branch" in calls
    assert "merged: main's release.json names 0.9.3" in ev


@pytest.mark.parametrize("assets, main_versions, says", [
    (["frodhes.fwsc"], ["0.9.2"], "carries no Move package"),
    ([rel.MOVE_STABLE], ["0.9.3"], "already names 0.9.3"),
    ([rel.MOVE_STABLE], ["0.9.4"], "newer than 0.9.3: left alone")])
def test_release_json_nothing_to_do(monkeypatch, tmp_path, assets, main_versions, says):
    calls, written = [], []
    r, waited = relj_release(monkeypatch, tmp_path, calls, assets, main_versions, written)
    assert says in r.s_release_json()
    assert not written and not waited and not [c for c in calls if " push" in c or c.startswith("gh pr")]


def test_release_json_stops(monkeypatch, tmp_path):
    calls, written = [], []
    r, _ = relj_release(monkeypatch, tmp_path, calls, [rel.MOVE_STABLE], [None], written, downloads=False)
    with pytest.raises(rel.Stop, match="does not download"):
        r.s_release_json()
    assert not [c for c in calls if " push" in c or c.startswith("gh pr")]
    calls.clear()
    r, _ = relj_release(monkeypatch, tmp_path, calls, [rel.MOVE_STABLE], ["0.9.2"], written)   # main never changes
    with pytest.raises(rel.Stop, match="after the merge, main's release.json"):
        r.s_release_json()


def test_release_json_is_step_10_after_verify():
    assert rel.STEPS[-2:] == ["verify", "release.json"]


def test_wait_run_dispatches_plugin_yml_when_path_filters_skip_main(monkeypatch):
    # 0.9.20: a main commit touching none of plugin.yml's paths got no run, and step 7 stopped after 300 s
    M = "a" * 40
    calls, clock = [], [0.0]
    monkeypatch.setattr(rel.time, "time", lambda: clock[0])
    monkeypatch.setattr(rel.time, "sleep", lambda s: clock.__setitem__(0, clock[0] + s))

    def fake_out(cmd, **kw):
        if cmd[:2] == ["git", "rev-parse"]:
            return M
        if cmd[:3] == ["gh", "run", "list"]:
            return json.dumps([{"databaseId": 7, "headSha": M, "status": "completed", "conclusion": "success",
                                "event": "workflow_dispatch"}]) if any(c[:3] == ["gh", "workflow", "run"]
                                                                        for c in calls) else "[]"
        if cmd[:3] == ["gh", "run", "view"]:
            return json.dumps({"conclusion": "success", "url": "u", "jobs": [{"name": n, "conclusion": "success"}
                                                                            for n in rel.PLUGIN_NEED]})
        return ""

    def fake_sh(cmd, check=True, **kw):
        calls.append(cmd)
        return 0, ""

    monkeypatch.setattr(rel, "out", fake_out)
    monkeypatch.setattr(rel, "sh", fake_sh)
    got = rel.wait_run("plugin.yml", M, ok=("success", "skipped"), need=rel.PLUGIN_NEED)
    assert "success" in got
    assert sum(c[:3] == ["gh", "workflow", "run"] for c in calls) == 1
    # ci.yml is never dispatched: no run there is a real stop
    calls.clear(); clock[0] = 0.0
    with pytest.raises(rel.Stop):
        rel.wait_run("ci.yml", M)
    assert not any(c[:3] == ["gh", "workflow", "run"] for c in calls)


def test_pr_url_taken_from_gh_output():
    # 0.9.20 step 10: gh printed a tip after the URL, and the output's last line went to `gh pr merge`
    import re
    src = open(os.path.join(os.path.dirname(rel.__file__), "release.py")).read()
    create = src[src.index('"gh", "pr", "create", "-R"'):]
    create = create[:create.index('"gh", "pr", "merge"')]
    assert "splitlines()[-1]" not in create and 'pull/\\d+' in create
    printed = ("https://github.com/leonardoMirabal/frodhes/pull/85\n"
               "  - See `gh event listen --help` for other event types.")
    assert re.search(r"https://github\.com/\S+/pull/\d+", printed).group(0).endswith("/pull/85")


def test_jload_skips_gh_hint_lines():
    """gh may print a hint on stderr (merged by sh) around the JSON value: 1.0.1's step 10 stopped on it"""
    hint = ("hint: if you need to wait for the checks of this pull request to finish before continuing, use this:\n"
            "    gh event listen --resource https://github.com/o/r/pull/1 --event x\n"
            "  - It prints the first event as a JSON line on stdout and exits.\n")
    assert rel.jload(hint + '{"conclusion": "success", "jobs": []}\n') == {"conclusion": "success", "jobs": []}
    assert rel.jload('[{"databaseId": 1}]\n' + hint) == [{"databaseId": 1}]
    assert rel.jload("[]") == []


def test_pictures_problem_needs_both_manuals_when_the_shared_window_changes():
    """1.0.1 changed plugin/ui (the keys) and shipped the iOS manual's old pictures: step 5 stops on that now"""
    ui = ["plugin/ui/frui.c", "docs/manual/img/plugin/plugin-main.png"]
    p = rel.pictures_problem(ui)
    assert p and "docs/manual/img/ios/" in p and "docs/manual/img/plugin/" not in p.split("did not:")[1].split("(the")[0]
    assert rel.pictures_problem(ui + ["docs/manual/img/ios/ipad-classic.png"]) is None
    assert rel.pictures_problem(["plugin/ui/tools/frui_render.c", "README.md"]) is None
    assert rel.pictures_problem(["src/rhodes.c"]) is None
