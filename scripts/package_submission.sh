#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
for i in 1 2 3 4 5; do
    test -s "logs/experiment$i.log"
done
test -s docs/REPORT.pdf
test -s logs/experiment_results.csv
mkdir -p build
python3 - <<'PY'
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED
root = Path.cwd()
files = [root/"Makefile", root/"README.md"]
for directory in ["src","configs","docs","logs","tests","scripts"]:
    for path in sorted((root/directory).rglob("*")):
        if path.is_file() and path.name != ".gitkeep" and "__pycache__" not in path.parts:
            files.append(path)
out = root/"build"/"SegmentationFault.zip"
with ZipFile(out, "w", ZIP_DEFLATED) as z:
    for file in files:
        z.write(file, Path("SegmentationFault")/file.relative_to(root))
print(out)
PY
