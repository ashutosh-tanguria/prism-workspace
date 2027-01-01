#!/bin/bash
# Run after compileReleaseKotlin and cargo build from the repository root.
set -eu
temp=$(mktemp -d)
trap 'rm -rf "$temp"' EXIT
python3 - "$temp" <<'PY'
import json,sys,subprocess
from pathlib import Path
d=Path(sys.argv[1])
for kind,title in [(0,"# A & B"),(3,"Data"),(1,"Opening")]:
    page=dict(body=title,notes="private speaker notes",layers=[],cells={"A1":"9","A2":"3","B2":"=SUM(A1:A2)"} if kind==3 else {})
    (d/"project").write_text(json.dumps(dict(prism=1,kind=kind,layout=2,pages=[page])))
    subprocess.run(["target/debug/prism","convert","odf-export",d/str(kind),d/"project"],check=True)
PY
classes=apps/android/build/tmp/kotlin-classes/release
cp="$classes:${KOTLIN_STDLIB:?Set KOTLIN_STDLIB to the Kotlin runtime jar}:${ANDROID_HOME:?}/platforms/android-35/android.jar"
java -ea -cp "$cp" tests/PocketExchange.java "$temp/0" "$temp/3" "$temp/1"
