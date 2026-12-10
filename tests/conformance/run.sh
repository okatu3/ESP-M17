#!/bin/sh
# Runs the M17 Project conformance suite (m17-conformance) against the ESP-M17 code.
#   tests/conformance/run.sh                 every vector, summary by layer
#   tests/conformance/run.sh -layer 1,2 -v   any m17harness selection flags pass through
# Needs Go 1.24+, a C compiler and git. The suite is fetched once into tests/conformance/.cache.
# Exit status 1 if a vector that passes in baseline.json fails now (a regression); new passes are reported.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
TAG=$(cat "$HERE/SUITE_VERSION")
CACHE="$HERE/.cache"
SUITE="$CACHE/m17-conformance-$TAG"
if [ ! -d "$SUITE" ]; then
    mkdir -p "$CACHE"
    git -c advice.detachedHead=false clone -q --depth 1 --branch "$TAG" https://github.com/M17-Project/m17-conformance.git "$SUITE"
fi
(cd "$SUITE" && go build -o "$CACHE/m17harness" ./cmd/m17harness)
REV=$(git -C "$HERE" rev-parse --short HEAD 2>/dev/null || echo unknown)
# -a: the adapter #includes the core .c files, whose changes the Go build cache does not see
(cd "$HERE/adapter" && go build -a -ldflags "-X main.commit=$REV" -o "$CACHE/adapter-esp-m17" .)
cd "$SUITE"
set +e
"$CACHE/m17harness" run -adapter "$CACHE/adapter-esp-m17" -json "$CACHE/report.json" -record "$CACHE/passing.json" "$@"
set -e
python3 -I "$HERE/compare.py" "$HERE/baseline.json" "$CACHE/passing.json"
