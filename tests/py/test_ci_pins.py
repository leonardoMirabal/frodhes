# SPDX-License-Identifier: GPL-3.0-only
"""Every `pip install` in .github/workflows pins each package to an exact version (name==version), and a package
has one version everywhere: on every workflow line and in tools/ci-requirements.txt (the list tools/ci_local.sh
installs, the same set as ci.yml's host-pytest line). An unpinned package floats to whatever PyPI has that day, so
a new release breaks CI by chance (Pillow, pytest until 2026-12). The one deliberate exception: ci.yml's move job
(Debian bookworm's Python 3.11) keeps the older numpy and scipy that still support it."""
import glob
import os
import re

import yaml

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
WORKFLOWS = os.path.join(ROOT, ".github", "workflows")
REQS = os.path.join(ROOT, "tools", "ci-requirements.txt")
# (workflow file, job) -> the packages that job deliberately pins to another version than the rest
EXCEPTIONS = {("ci.yml", "move"): {"numpy", "scipy"}}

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
