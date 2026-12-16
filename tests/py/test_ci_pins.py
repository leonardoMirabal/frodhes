# SPDX-License-Identifier: GPL-3.0-only
"""Nothing in .github/workflows floats, so CI cannot break by chance on someone else's release:
- every `pip install` pins each package to an exact version (name==version), its dependencies included (a pip line
  is closed under DEPS below; where the running environment has the pinned versions, as in CI and tools/ci_local.sh,
  their real metadata checks DEPS), and a package has one version everywhere: on every workflow line and in
  tools/ci-requirements.txt (the list tools/ci_local.sh installs, the same set as ci.yml's host-pytest line). The one
  deliberate exception: ci.yml's move job (Debian bookworm's Python 3.11) keeps the older numpy and scipy;
- no runner label ends in -latest (ubuntu-latest moved to 26.04 and macos-latest to macOS 26 under us);
- every action is pinned to a commit SHA with its `# vX.Y.Z` beside it (a tag can move);
- every container image is pinned by digest (name:tag@sha256:...), every node-version is exact (X.Y.Z)."""
import glob
import os
import re

import pytest
import yaml

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
WORKFLOWS = os.path.join(ROOT, ".github", "workflows")
REQS = os.path.join(ROOT, "tools", "ci-requirements.txt")
# (workflow file, job) -> the packages that job deliberately pins to another version than the rest
EXCEPTIONS = {("ci.yml", "move"): {"numpy", "scipy"}}
# what each pinned package pulls in on Linux / macOS with Python >= 3.11 (pip's resolution, 2026-12-14); a package not
# listed has no dependencies there
DEPS = {"pytest": {"iniconfig", "packaging", "pluggy", "pygments"}, "pytest-xdist": {"execnet", "pytest"},
        "mido": {"packaging"}, "scipy": {"numpy"}, "playwright": {"greenlet", "pyee"},
        "pyee": {"typing-extensions"}}
NODEPS = {"pillow", "numpy", "websockets", "pyyaml", "iniconfig", "packaging", "pluggy", "pygments", "execnet",
          "greenlet", "typing-extensions", "ziglang"}

PIP = re.compile(r"(?:^|[\s;&|(])(?:\S*/)?(?:pip3?|python3?(?:\.\d+)? -m pip) install\b([^\n;&|#]*)")
PIN = re.compile(r"^([A-Za-z0-9][A-Za-z0-9._-]*)(\[[A-Za-z0-9,._-]+\])?==([0-9][0-9A-Za-z.+!-]*)$")


def norm(name):
    return re.sub(r"[-_.]+", "-", name).lower()


def pip_args(run):
    """the argument lists of every `pip install` in a step's shell text"""
    return [m.group(1).split() for m in PIP.finditer(run)]


def check_args(args):
    """(pins {name: version}, problems [str]) of one pip install's arguments"""
    pins, bad = {}, []
    for a in args:
        if a.startswith("-"):
            if a in ("-q", "-qq", "--quiet", "--no-cache-dir", "--disable-pip-version-check"):
                continue
            bad.append(f"option {a} (packages must be pinned inline: no -r/-c/-U/-e)")
            continue
        m = PIN.match(a)
        if not m:
            bad.append(f"{a} is not pinned (name==version)")
            continue
        pins[norm(m.group(1))] = m.group(3)
    if not args:
        bad.append("pip install with no package")
    return pins, bad


def workflow_pins():
    """[(file, job, {name: version})] of every pip install in every workflow, and the problems found"""
    out, bad = [], []
    for path in sorted(glob.glob(os.path.join(WORKFLOWS, "*.yml")) + glob.glob(os.path.join(WORKFLOWS, "*.yaml"))):
        f = os.path.basename(path)
        with open(path) as fh:
            jobs = (yaml.safe_load(fh) or {}).get("jobs", {}) or {}
        for jname, job in jobs.items():
            for step in (job or {}).get("steps", []) or []:
                for args in pip_args(step.get("run", "") or ""):
                    pins, problems = check_args(args)
                    bad += [f"{f} job {jname}: {p}" for p in problems]
                    out.append((f, jname, pins))
    return out, bad


def req_pins():
    pins, bad = {}, []
    with open(REQS) as fh:
        for line in fh:
            line = line.split("#", 1)[0].strip()
            if not line:
                continue
            p, problems = check_args([line])
            pins.update(p)
            bad += problems
    return pins, bad


def test_parser_catches_unpinned_and_options():
    assert check_args("Pillow==13.0.0 pytest==9.2.0".split()) == ({"pillow": "13.0.0", "pytest": "9.2.0"}, [])
    for args in (["Pillow"], ["pytest>=9"], ["numpy~=2.5"], ["-r", "x.txt"], ["-U", "pip"], []):
        assert check_args(args)[1], args
    text = "python3 -m venv v\n/opt/v/bin/pip install -q a==1 b\npython3 -m pip install c==2 && echo ok"
    assert pip_args(text) == [["-q", "a==1", "b"], ["c==2"]]


def test_every_workflow_pip_package_is_pinned():
    found, bad = workflow_pins()
    assert found, "no pip install found in .github/workflows: the parser is broken"
    assert not bad, "\n".join(bad)


def test_one_version_per_package_across_workflows_and_requirements():
    found, _ = workflow_pins()
    req, bad = req_pins()
    assert not bad, bad
    versions = {}                        # name -> {version: [where]}
    for f, job, pins in found:
        skip = EXCEPTIONS.get((f, job), set())
        for name, v in pins.items():
            if name not in skip:
                versions.setdefault(name, {}).setdefault(v, []).append(f"{f}:{job}")
    for name, v in req.items():
        versions.setdefault(name, {}).setdefault(v, []).append("tools/ci-requirements.txt")
    drift = {n: w for n, w in versions.items() if len(w) > 1}
    assert not drift, f"one version per package (tools/ci-requirements.txt and every workflow): {drift}"
    for (f, job), names in EXCEPTIONS.items():          # (each exception still names a real pin)
        pins = [p for ff, j, p in found if (ff, j) == (f, job)]
        assert pins and all(n in pins[0] for n in names), (f, job, names)


def test_requirements_file_is_the_host_pytest_line():
    """tools/ci_local.sh installs tools/ci-requirements.txt: exactly ci.yml host-pytest's packages"""
    found, _ = workflow_pins()
    req, _ = req_pins()
    host = [p for f, j, p in found if (f, j) == ("ci.yml", "host-pytest")]
    assert len(host) == 1 and host[0] == req, (host, req)


def test_every_pip_line_pins_its_dependencies():
    """each pip line holds the whole closure of its packages (DEPS): no dependency left for pip to choose"""
    found, _ = workflow_pins()
    req, _ = req_pins()
    bad = []
    for f, job, pins in found + [("tools/ci-requirements.txt", "", req)]:
        for name in pins:
            assert name in DEPS or name in NODEPS, f"{name} ({f} {job}): add its dependencies to DEPS or NODEPS"
            bad += [f"{f} {job}: {name} needs {d}" for d in DEPS.get(name, ()) if d not in pins]
    assert not bad, "\n".join(bad)


def test_deps_table_matches_the_installed_metadata():
    """where this environment has a pinned version installed (CI, tools/ci_local.sh), its real requirements (markers
    evaluated, no extras) are exactly DEPS's entry: a new dependency of a bumped package fails here"""
    from importlib import metadata
    from packaging.markers import default_environment
    from packaging.requirements import Requirement
    env = dict(default_environment(), extra="")
    req, _ = req_pins()
    checked = 0
    for name, v in req.items():
        try:
            if metadata.version(name) != v:
                continue
        except metadata.PackageNotFoundError:
            continue
        reqs = {norm(r.name) for r in map(Requirement, metadata.requires(name) or [])
                if r.marker is None or r.marker.evaluate(env)}
        assert reqs == DEPS.get(name, set()), (name, v, reqs)
        checked += 1
    if os.environ.get("CI") and checked < len(req):
        pytest.fail(f"CI installs tools/ci-requirements.txt, but only {checked} of {len(req)} pins are installed")


def _workflows():
    for path in sorted(glob.glob(os.path.join(WORKFLOWS, "*.yml"))):
        with open(path) as fh:
            text = fh.read()
        yield os.path.basename(path), text, yaml.safe_load(text) or {}


def test_no_latest_runner_label():
    bad = []
    for f, _, wf in _workflows():
        for jname, job in (wf.get("jobs") or {}).items():
            labels = [job.get("runs-on", "")]
            for row in (((job.get("strategy") or {}).get("matrix") or {}).get("include") or []):
                labels += [v for v in row.values() if isinstance(v, str)]
            bad += [f"{f} {jname}: {l}" for l in labels if isinstance(l, str) and l.endswith("-latest")]
    assert not bad, bad


def test_actions_pinned_to_a_commit_with_the_version_beside_it():
    bad = []
    for f, text, _ in _workflows():
        for n, line in enumerate(text.splitlines(), 1):
            m = re.match(r"\s*(?:-\s*)?uses:\s*(\S+)(.*)", line)
            if not m or m.group(1).startswith("./"):
                continue
            if not re.fullmatch(r"[\w.-]+/[\w./-]+@[0-9a-f]{40}", m.group(1)) or \
                    not re.match(r"\s+#\s*v\d+\.\d+\.\d+\b", m.group(2)):
                bad.append(f"{f}:{n}: {line.strip()}")
    assert not bad, "pin actions as owner/repo@<40-hex sha>  # vX.Y.Z:\n" + "\n".join(bad)


def test_containers_by_digest_and_node_exact():
    bad = []
    for f, text, wf in _workflows():
        for jname, job in (wf.get("jobs") or {}).items():
            c = job.get("container")
            img = c.get("image") if isinstance(c, dict) else c
            if img and not re.search(r"@sha256:[0-9a-f]{64}$", img):
                bad.append(f"{f} {jname}: container {img}")
            for st in job.get("steps") or []:
                nv = (st.get("with") or {}).get("node-version")
                if nv is not None and not re.fullmatch(r"\d+\.\d+\.\d+", str(nv)):
                    bad.append(f"{f} {jname}: node-version {nv}")
    assert not bad, bad
