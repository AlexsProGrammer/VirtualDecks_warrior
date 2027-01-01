#!/usr/bin/env python3
"""Evaluate VirtualDecks cached BPM / beat-grid results against known values.

Usage:
    python3 scripts/eval_bpm.py known_bpms.csv

Where known_bpms.csv has columns:
    file_hash,expected_bpm[,expected_offset_ms]

Reads ~/.otodecks/trackdata/<file_hash>.json without modifying any files
or requiring audio files to be committed to the repository.
"""
import csv
import json
import os
import sys
from pathlib import Path


def main() -> int:
    if len(sys.argv) != 2:
        print("Usage: python3 scripts/eval_bpm.py <known_bpms.csv>")
        return 2

    csv_path = Path(sys.argv[1])
    if not csv_path.is_file():
        print(f"CSV not found: {csv_path}")
        return 2

    cache_dir = Path.home() / ".otodecks" / "trackdata"
    total = 0
    bpm_ok = 0
    offset_checked = 0
    offset_ok = 0
    bpm_errors = []

    with csv_path.open(newline="", encoding="utf-8") as f:
        reader = csv.DictReader(f)
        for row in reader:
            file_hash = row["file_hash"].strip()
            expected_bpm = float(row["expected_bpm"])
            expected_off_ms = (
                float(row["expected_offset_ms"])
                if row.get("expected_offset_ms", "").strip()
                else None
            )

            json_path = cache_dir / f"{file_hash}.json"
            if not json_path.is_file():
                print(f"[MISS] {file_hash}: cache file not found")
                continue

            data = json.loads(json_path.read_text(encoding="utf-8"))
            detected = data.get("detected", {})
            got_bpm = float(detected.get("bpm", data.get("detectedBpm", 0.0)))
            got_off_ms = float(detected.get("offsetSecs", 0.0)) * 1000.0
            conf = float(detected.get("confidence", data.get("confidence", 0.0)))

            total += 1
            err = abs(got_bpm - expected_bpm)
            bpm_errors.append(err)
            ok = err <= 0.05
            if ok:
                bpm_ok += 1

            status = "OK  " if ok else "FAIL"
            line = f"[{status}] {file_hash[:12]} expected={expected_bpm:6.2f} got={got_bpm:6.2f} err={err:5.3f} conf={conf:.2f}"

            if expected_off_ms is not None:
                offset_checked += 1
                off_err = abs(got_off_ms - expected_off_ms)
                off_good = off_err <= 10.0
                if off_good:
                    offset_ok += 1
                line += f" off_err={off_err:5.1f}ms"

            print(line)

    if total == 0:
        print("No cached tracks evaluated.")
        return 1

    print(f"\nSummary: {bpm_ok}/{total} BPM within 0.05 ({100.0 * bpm_ok / total:.1f}%)")
    print(f"Max BPM error: {max(bpm_errors):.3f}, Mean BPM error: {sum(bpm_errors) / len(bpm_errors):.3f}")
    if offset_checked:
        print(f"Offset: {offset_ok}/{offset_checked} within 10 ms ({100.0 * offset_ok / offset_checked:.1f}%)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
