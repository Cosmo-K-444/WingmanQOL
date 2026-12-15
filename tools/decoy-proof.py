#!/usr/bin/env python3
"""Decoy proof harness (item 5).

A decoy is only valid when stock accepts it on hardware in a
throwaway test. This tool checks everything that can be checked
in the VM first, and prints the exact throwaway procedure. It
never declares a decoy proven by itself: the supervisor gate
also needs WINGMAN_DECOY_PROVEN=1, set by hand only after the
throwaway hardware test passes with the real temp untouched.
"""
import gzip, hashlib, json, pathlib, sys

def check(path):
    data = pathlib.Path(path).read_bytes()
    problems = []
    try:
        doc = json.loads(gzip.decompress(data))
    except Exception as exc:
        return [f"not gzip JSON: {exc}"], data
    for key in ("name", "tracks", "sequences", "samples"):
        if key not in doc:
            problems.append(f"missing key {key}")
    if doc.get("tracks") or doc.get("sequences") or doc.get("samples"):
        problems.append("decoy is not empty")
    return problems, data

if __name__ == "__main__":
    target = sys.argv[1] if len(sys.argv) > 1 else "mod/assets/wingman-decoy.xpj"
    problems, data = check(target)
    print(f"decoy {target} {len(data)} bytes sha256={hashlib.sha256(data).hexdigest()}")
    if problems:
        print("VM check FAILED: " + "; ".join(problems)); sys.exit(1)
    print("VM check passed: gzip JSON, empty project shape.")
    print("Throwaway hardware proof still required:")
    print("1. Back up the real temp project and verify its hash.")
    print("2. Place only the decoy in a throwaway temp folder.")
    print("3. Boot stock against the throwaway folder; the screen")
    print("   must show an empty project with no project error.")
    print("4. Only then set WINGMAN_DECOY_PROVEN=1 and")
    print("   WINGMAN_DECOY_PROTECTION=1 in supervisor.conf.")
