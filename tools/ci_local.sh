#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# ci.yml's Linux host jobs, locally in Docker, on a clean checkout of one commit: run it on a release branch before
# any push (AGENTS.md), so a red CI job shows up here first.
#
#   tools/ci_local.sh [--commit REF] [--cpus N] [--jobs J] [--image IMG] [--rebuild] [--logs DIR]
#
#   --commit REF  the commit to test (default HEAD); only committed files count, as on GitHub
#   --cpus N      CPUs per container (default 4)
#   --jobs J      containers at once (default 1; each gets --cpus N)
#   --image IMG   the base image (default ubuntu:24.04 by digest: arm64 on Apple silicon, as ci.yml's ubuntu-24.04-arm)
#   --rebuild     rebuild the cached tool image (apt + pip) even when its inputs did not change
#   --logs DIR    one log per job (default build/ci-local/<short sha>)
#   PYTEST_N=n    pytest-xdist workers per shard (default 2; ci.yml's make pytest uses the Makefile's default)
#   (CI=true in the containers, as on GitHub: the tests' memo is off, test_ci_pins checks the installed pins)
#
# The jobs, each in its own fresh container from the same clean checkout (as on GitHub, where each runs on its own
# runner): host-scripts (make test, make host) and host-pytest 1/4 .. 4/4 (tools/pytest_shard.py --check 4, then
# make pytest SHARD=k/4). Every job runs even after a failure; a summary at the end; the exit status is nonzero
# when any job failed.
#
# The tool image: the base image, the apt packages below and a venv with tools/ci-requirements.txt (the commit's own
# copy: ci.yml host-pytest's exact pip line, tests/py/test_ci_pins.py). Cached as frodhes-ci-local:<hash of those>.
# The apt packages: what the GitHub runner image has preinstalled and the tests use (the runner has many more):
#   build-essential  gcc, g++, make, libc6-dev: the host builds (make test, make host, the tests' own compiles)
#   git              the checkout, tools/release_diff.py (the level proofs build the last release from its tag)
#   python3 python3-pip python3-venv   Python 3.12, as the runner's python3
#   clang            tools/monkey.py's sanitizer build (it falls back to cc without clang; the runner has clang) and,
#                    through apt's recommended packages, its sanitizer runtimes (libclang-rt-*-dev: ASan/UBSan link)
#   nodejs           tests/py/test_web_install.py, test_move_ui.py (they skip without node; the runner has node)
#   libraqm0         Pillow's Raqm layout (tools/aa_raster.py: kerning in the screen font tests)
set -eu

ROOT=$(git rev-parse --show-toplevel)
COMMIT=HEAD; CPUS=4; JOBS=1; REBUILD=; LOGS=
# ubuntu:24.04 as of 2026-12-14 (the multi-arch index): a moved tag never changes a run; refresh on purpose
IMAGE=ubuntu:24.04@sha256:168a88cc61bdd95c8f871e3903d4e0a525e340c2b28a70dadd6d1503ecc7c391
PYTEST_N=${PYTEST_N:-2}
APT="build-essential git python3 python3-pip python3-venv clang nodejs libraqm0"

usage() { sed -n '5,14p' "$0" | sed 's/^# \{0,1\}//'; exit "${1:-2}"; }
while [ $# -gt 0 ]; do
  case "$1" in
    --commit) COMMIT=$2; shift 2 ;;
    --cpus) CPUS=$2; shift 2 ;;
    --jobs) JOBS=$2; shift 2 ;;
    --image) IMAGE=$2; shift 2 ;;
    --rebuild) REBUILD=1; shift ;;
    --logs) LOGS=$2; shift 2 ;;
    -h|--help) usage 0 ;;
    *) echo "ci_local: unknown option $1"; usage ;;
  esac
done

SHA=$(git -C "$ROOT" rev-parse --verify "$COMMIT^{commit}")
SHORT=$(printf %s "$SHA" | cut -c1-12)
LOGS=${LOGS:-$ROOT/build/ci-local/$SHORT}
mkdir -p "$LOGS"
LOGS=$(cd "$LOGS" && pwd)
docker info >/dev/null 2>&1 || { echo "ci_local: Docker is not running"; exit 2; }

# the commit's pins (not the working tree's): a bare clone holding every branch, tag and the commit itself
WORK=$(mktemp -d "${TMPDIR:-/tmp}/ci-local.XXXXXX")
trap 'rm -rf "$WORK"' EXIT INT TERM
git clone -q --bare --no-hardlinks "$ROOT" "$WORK/repo.git"
git -C "$WORK/repo.git" fetch -q "$ROOT" "$SHA"
git -C "$WORK/repo.git" update-ref refs/heads/ci-local "$SHA"
PINS=$(git -C "$WORK/repo.git" show "$SHA:tools/ci-requirements.txt" | sed 's/#.*//' | tr -s ' \n' ' ')
[ -n "$(printf %s "$PINS" | tr -d ' ')" ] || { echo "ci_local: no pins in tools/ci-requirements.txt at $SHORT"; exit 2; }

DOCKERFILE="FROM $IMAGE
ENV DEBIAN_FRONTEND=noninteractive LANG=C.UTF-8
RUN apt-get update -qq && apt-get install -y -qq ca-certificates $APT >/dev/null && rm -rf /var/lib/apt/lists/*
RUN python3 -m venv /opt/ci && /opt/ci/bin/pip install -q --no-cache-dir $PINS"
TAG=frodhes-ci-local:$(printf '%s\n' "$DOCKERFILE" | git hash-object --stdin | cut -c1-12)   # (the recipe's hash)
if [ -n "$REBUILD" ] || ! docker image inspect "$TAG" >/dev/null 2>&1; then
  echo "== tool image $TAG ($IMAGE; pip: $PINS)"
  docker pull -q "$IMAGE" >/dev/null
  printf '%s\n' "$DOCKERFILE" | docker build -q -t "$TAG" - >/dev/null
fi

# one job in a fresh container: a clean clone of the commit, then the job's commands (set -e: the first failure ends it)
job() {                                  # job NAME COMMANDS
  name=$1; cmds=$2; log="$LOGS/$(printf %s "$name" | tr '/ ' '__').log"
  start=$(date +%s)
  if docker run --rm --cpus "$CPUS" -e CI=true -e LANG=C.UTF-8 -e PYTEST_N="$PYTEST_N" -e SHA="$SHA" \
      -v "$WORK/repo.git:/in/repo.git:ro" "$TAG" bash -c "
        set -eu; export PATH=/opt/ci/bin:\$PATH
        git config --global --add safe.directory '*'
        git clone -q /in/repo.git /src && cd /src && git checkout -q --detach \"\$SHA\"
        echo \"commit \$(git rev-parse HEAD); \$(gcc --version | head -1); \$(python3 --version)\"
        $cmds" > "$log" 2>&1; then r=pass; else r=FAIL; fi
  echo "$name $r $(( $(date +%s) - start ))" >> "$WORK/results"
  echo "== $name: $r ($(( $(date +%s) - start )) s, $log)"
}

PYT='python3 tools/pytest_shard.py --check 4 && make pytest PY=python3 PYTEST_N=$PYTEST_N SHARD='
echo "== ci_local: $SHORT, $JOBS x $CPUS CPUs, PYTEST_N=$PYTEST_N, logs $LOGS"
T0=$(date +%s)
n=0
for spec in "host-scripts|make test && make host" "host-pytest 1/4|${PYT}1/4" "host-pytest 2/4|${PYT}2/4" \
            "host-pytest 3/4|${PYT}3/4" "host-pytest 4/4|${PYT}4/4"; do
  job "${spec%%|*}" "${spec#*|}" &
  n=$((n + 1))
  if [ "$n" -ge "$JOBS" ]; then wait; n=0; fi
done
wait

echo; echo "== ci_local summary: $SHORT ($(( $(date +%s) - T0 )) s)"
bad=0
while read -r a b r s; do
  case "$a" in host-pytest) name="$a $b" ;; *) name=$a; s=$r; r=$b ;; esac
  printf '  %-16s %-4s %5s s\n' "$name" "$r" "$s"
  [ "$r" = pass ] || bad=1
done < "$WORK/results"
for f in "$LOGS"/*.log; do
  grep -q -E '^(=+ .*(failed|error).* =+|make: \*\*\*)' "$f" && { echo "--- $f"; grep -E '^(FAILED|ERROR|=+ .* =+$|make: \*\*\*)' "$f" | tail -15; }
done
[ "$bad" = 0 ] && echo "== ALL GREEN" || echo "== FAILED"
exit "$bad"
