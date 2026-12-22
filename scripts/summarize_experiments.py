"""Yalnızca gerçek terminal loglarını okur; sonuç üretmez/tahmin etmez."""
from pathlib import Path
import csv
import re

ROOT = Path(__file__).resolve().parents[1]
rows = []
fields = ["elapsed_s", "produced", "consumed", "final", "throughput_items_s",
          "processing_items_s", "wait_events", "average_wait_ms", "blocked_s",
          "deadlocks", "deadlocks_per_min", "transferred", "remaining", "in_flight"]
for i in range(1, 6):
    log = (ROOT / "logs" / f"experiment{i}.log").read_text()
    metric = re.search(r"^METRICS (.+)$", log, re.M)
    conserve = re.search(r"Transferred: (\d+) \| Remaining: (\d+) \| In flight at stop: (\d+)", log)
    if not metric or not conserve or "Simulation stopped cleanly." not in log:
        raise ValueError(f"Incomplete experiment {i}")
    data = dict(part.split("=", 1) for part in metric[1].split())
    data.update(zip(("transferred", "remaining", "in_flight"), conserve.groups()))
    if not 59.9 <= float(data["elapsed_s"]) <= 62:
        raise ValueError(f"Unexpected duration in experiment {i}: {data['elapsed_s']}")
    if int(data["produced"]) != int(data["final"]) + int(data["remaining"]) + int(data["in_flight"]):
        raise ValueError(f"Item conservation failed in experiment {i}")
    if int(data["deadlocks"]) != (1 if i == 3 else 0):
        raise ValueError(f"Unexpected deadlock count in experiment {i}")
    rows.append({"experiment": i, **data})

with (ROOT / "logs" / "experiment_results.csv").open("w", newline="") as f:
    writer = csv.DictWriter(f, fieldnames=["experiment", *fields])
    writer.writeheader()
    writer.writerows(rows)
print("Five 60-second experiments verified; logs/experiment_results.csv created.")
