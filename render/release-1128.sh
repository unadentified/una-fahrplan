#!/bin/bash
set -e
cd ~/projects/una-fahrplan
python3 - <<'PY'
import json, pathlib
p = pathlib.Path("app/app-manifest.json")
m = json.loads(p.read_text())
m["binary"] = "40C3_Fahrplan_1.1.28.uapp"
m["appVersion"] = "1.1.28"
p.write_text(json.dumps(m, indent=2, ensure_ascii=False) + "\n")
PY
git add app render/release-1128.sh render/script-dayhome.txt render/script-saved4.txt
git -c user.name=Hermes -c user.email=hermes@local commit -q -F /tmp/msg-1128.txt
git push origin main
git tag -a v1.1.28 -m "The day reaches Home"
git push origin v1.1.28
git log --oneline -1
