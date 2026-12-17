"""Compares a harness -record file with the committed baseline: fails on regressions, lists new passes."""
import json
import sys


def ids(path):
    with open(path) as f:
        d = json.load(f)
    if isinstance(d, dict):
        for k in ("matched", "passing", "ids"):
            if k in d:
                d = d[k]
                break
    return {x if isinstance(x, str) else x.get("id") for x in d}


base, now = ids(sys.argv[1]), ids(sys.argv[2])
lost, new = sorted(base - now), sorted(now - base)
for i in new:
    print("NEW PASS  " + i)
for i in lost:
    print("REGRESSION  " + i)
print(f"baseline {len(base)} passing, now {len(now)}: {len(new)} new, {len(lost)} regressions")
sys.exit(1 if lost else 0)
