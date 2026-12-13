#!/bin/bash
set -e
cd ~/projects/una-fahrplan
python3 - <<'PY'
import json, pathlib
p = pathlib.Path("app/app-manifest.json")
m = json.loads(p.read_text())
m["binary"] = "40C3_Fahrplan_1.1.24.uapp"
m["appVersion"] = "1.1.24"
p.write_text(json.dumps(m, indent=2, ensure_ascii=False) + "\n")
PY
git add -A app docs
git -c user.name=Hermes -c user.email=hermes@local commit -q -F /tmp/msg-1124.txt
git push origin main
git tag -a v1.1.24 -m "Pill gap; manual corrected"
git push origin v1.1.24
git log --oneline -1
