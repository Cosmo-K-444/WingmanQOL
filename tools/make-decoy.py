#!/usr/bin/env python3
"""Author WingmanQOL empty temp-project decoy from scratch.

Independently authored: no third-party decoy copied, no stock
project template used. Deterministic gzip JSON naming an empty
1.4.0.8 temp project (no tracks, sequences or samples), so the
stock temp place holds a harmless empty project while the real
temp project is preserved in /data/WingmanQOLTemps.
Stock-side validity is NOT hardware-proven yet; see
docs/PINNING-EVIDENCE-PLAN.md deviation 5.
"""
import gzip, json, pathlib, sys
doc = {
    "format": "wingmanqol-empty-temp-decoy",
    "authoredBy": "WingmanQOL",
    "firmware": "1.4.0.8",
    "name": "Temp-Project",
    "tracks": [],
    "sequences": [],
    "samples": [],
}
out = pathlib.Path(sys.argv[1] if len(sys.argv) > 1
                   else "mod/assets/wingman-decoy.xpj")
payload = json.dumps(doc, sort_keys=True, separators=(",", ":")).encode()
out.parent.mkdir(parents=True, exist_ok=True)
out.write_bytes(gzip.compress(payload, mtime=0))
print(f"decoy written {out} {out.stat().st_size} bytes")
