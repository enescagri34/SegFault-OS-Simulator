#!/usr/bin/env bash
# SABİS'e yüklenecek build/SegmentationFault.zip dosyasını oluşturur (Linux).
# 1) Projenin geçici bir kopyasını make ile sıfırdan derler.
# 2) Gerçek çıktılardan terminal_ciktisi.txt dosyasını hazırlar.
# 3) Yalnızca teslim dosyalarını, metinleri LF satır sonuna çevirerek paketler.
set -euo pipefail
cd "$(dirname "$0")/.."
for i in 1 2 3 4 5; do
    test -s "logs/experiment$i.log"
    test -s "logs/experiment$i.events.sample.log"
done
test -s docs/REPORT.pdf
test -s logs/experiment_results.csv
mkdir -p build
python3 - <<'PY'
from pathlib import Path
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED
import platform
import subprocess
import tempfile
import time

root = Path.cwd()


def content(path):
    """Metin dosyalarını LF satır sonuyla, PDF'i olduğu gibi okur."""
    data = path.read_bytes()
    return data if path.suffix == ".pdf" else data.replace(b"\r\n", b"\n")


patterns = ["Makefile", "README.md", "src/**/*.c", "src/**/*.h",
            "configs/*.txt", "tests/*.c", "docs/REPORT.pdf",
            "logs/*.log", "logs/*.csv",
            # Makefile'daki "experiments" hedefi ve README bunları kullanır.
            "scripts/*.sh", "scripts/summarize_experiments.py"]
files = {}
for pattern in patterns:
    found = sorted(p for p in root.glob(pattern) if p.is_file())
    if not found:
        raise SystemExit(f"Eksik dosya: {pattern}")
    for p in found:
        files[p.relative_to(root).as_posix()] = content(p)

# Paketlenecek dosyaların kendisini boş bir klasörde derle.
with tempfile.TemporaryDirectory() as tmp:
    for name, data in files.items():
        target = Path(tmp)/name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
    build = subprocess.run(["make"], cwd=tmp, text=True,
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if build.returncode != 0 or not (Path(tmp)/"simulator").is_file():
        raise SystemExit("Derleme başarısız:\n" + build.stdout)
gcc = subprocess.run(["gcc", "--version"], text=True, capture_output=True,
                     check=True).stdout.splitlines()[0]

line = "=" * 78
out = [line, "SegFault OS Simulator - Çalışan uygulamanın terminal çıktısı",
       "Grup: Segmentation Fault", line, "",
       "Bu dosyadaki çıktılar programın kendi çıktılarıdır, elle değiştirilmemiştir.",
       "  1. Bölüm: make ile sıfırdan derleme (paket hazırlanırken alınmıştır)",
       "  2. Bölüm: Raporda kullanılan beş deneyin terminal çıktıları",
       "            (logs/experiment1.log ... logs/experiment5.log ile aynıdır)",
       "  3. Bölüm: Aynı deneylerin olay günlüklerinden örnekler: üretim, tüketim,",
       "            kilit alma/bırakma ve kilitlenme olayları",
       "            (logs/experiment*.events.sample.log ile aynıdır)", "",
       line, "1. BÖLÜM - DERLEME", line,
       f"Ortam: {platform.system()} {platform.release()}, {gcc}", "",
       "$ make", build.stdout.rstrip(), "",
       line, "2. BÖLÜM - DENEYLERİN TERMİNAL ÇIKTILARI", line]
for i in range(1, 6):
    option = " --deadlock" if i == 3 else ""
    out += ["", f"$ ./simulator configs/experiment{i}.txt{option} "
                f"build/experiments/experiment{i}.events.log",
            files[f"logs/experiment{i}.log"].decode("utf-8").rstrip()]
out += ["", line, "3. BÖLÜM - OLAY GÜNLÜĞÜ ÖRNEKLERİ", line]
for i in range(1, 6):
    out += ["", f"--- Deney {i} ---",
            files[f"logs/experiment{i}.events.sample.log"].decode("utf-8").rstrip()]
files["terminal_ciktisi.txt"] = ("\n".join(out) + "\n").encode("utf-8")

target = root/"build"/"SegmentationFault.zip"
now = time.localtime()[:6]
with ZipFile(target, "w", ZIP_DEFLATED) as z:
    for name in sorted(files):
        info = ZipInfo("SegmentationFault/" + name, now)
        info.compress_type = ZIP_DEFLATED
        info.create_system = 3                      # Unix izinleri
        mode = 0o755 if name.endswith(".sh") else 0o644
        info.external_attr = (0o100000 | mode) << 16
        z.writestr(info, files[name])
print(target, f"({len(files)} dosya)")
PY
