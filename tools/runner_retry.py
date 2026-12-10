#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""runner-retry's decision (.github/workflows/runner-retry.yml): rerun a failed run's jobs only when GitHub never
started them.

    tools/runner_retry.py JOBS.json [--run-conclusion C] [--workflow W]
                                         (the run attempt's jobs, gh api .../attempts/N/jobs) -> exit 0 and "rerun"
                                         when the failed jobs should run again, exit 0 and "no rerun: <why>" otherwise
GitHub sometimes never starts a job ("The job was not acquired by Runner of type hosted even after multiple attempts":
macOS arm64 capacity, 2026-11-12). Such a job ends failed or cancelled with no step run. Since 2026-11-15 a real
failure cancels the whole run (ci.yml: the last step of every job), so a run's failed and cancelled jobs mix the real
failure (steps run) with siblings cancelled mid-way (steps run) and siblings cancelled before they started (no step).
The rule: the run concluded `failure` (with no --run-conclusion: at least one job concluded `failure`), at least one
failed or cancelled job ran no step, and no failed or cancelled job ran a step, ci.yml's `host` aside: it only reads
the other jobs' results, so it fails when one never started (0.9.18: generators-macos and release.yml's mpc were
cancelled with no runner, a job never `failure`d or `host` failed, and nothing reran). A job that ran a step and
failed, or was cancelled after it started, means a real failure somewhere in the run: no rerun. A run cancelled by
hand or by a newer push concludes `cancelled`: never rerun."""
import argparse
import json
import sys


AGGREGATORS = {"ci": ("host",)}     # per workflow: the jobs that only read the others' results


def decide(jobs, run_conclusion=None, workflow=None):
    """(rerun?, why) for a list of job dicts {name, conclusion, steps}; run_conclusion: the run's (None: unknown)"""
    if run_conclusion is not None and run_conclusion != "failure":
        return False, f"the run concluded {run_conclusion} (a cancelled run is never rerun)"
    agg = AGGREGATORS.get(workflow, ())
    bad = [j for j in jobs if j.get("conclusion") in ("failure", "cancelled") and j.get("name") not in agg]
    if run_conclusion is None and not any(j.get("conclusion") == "failure" for j in bad):
        return False, "no failed job (a cancelled run is never rerun)"
    ran = [j["name"] for j in bad if j.get("steps")]
    if ran:
        return False, "a job ran and failed or was cancelled mid-way (a real failure): " + ", ".join(ran)
    if not bad:
        return False, "no failed or cancelled job but " + (", ".join(agg) or "none")
    return True, "every failed or cancelled job ran no step (no runner): " + ", ".join(j["name"] for j in bad)


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument("jobs")
    ap.add_argument("--run-conclusion")
    ap.add_argument("--workflow")
    a = ap.parse_args(argv[1:])
    doc = json.load(open(a.jobs))
    rerun, why = decide(doc.get("jobs", doc) if isinstance(doc, dict) else doc, a.run_conclusion, a.workflow)
    print(("rerun: " if rerun else "no rerun: ") + why)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
