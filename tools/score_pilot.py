"""Score the six counterbalanced SoundTaker trial pairs from edited MIDI files."""

import argparse
import csv
import hashlib
import json
import math
from pathlib import Path
from statistics import median

from evaluate import counts, read_edited_midi, read_truth, scores


SLOTS = {
    "P01": (("manual", "A"), ("assisted", "B")),
    "P02": (("assisted", "A"), ("manual", "B")),
    "P03": (("manual", "B"), ("assisted", "A")),
    "P04": (("assisted", "B"), ("manual", "A")),
    "P05": (("manual", "A"), ("assisted", "B")),
    "P06": (("assisted", "A"), ("manual", "B")),
}
F1_MARGIN = 0.02
REQUIRED_SAVINGS = 0.25


def local_file(base, name):
    path = (base / name).resolve()
    if not name.strip() or not path.is_relative_to(base.resolve()):
        raise ValueError("File paths must stay under the organizer folder")
    return path


def load_references(manifest):
    spec = json.loads(manifest.read_text(encoding="utf-8"))
    if spec["schema_version"] != 1 or set(spec["clips"]) != {"A", "B"}:
        raise ValueError("Expected a version 1 trial manifest with clips A and B")
    references = {}
    for clip, reference in spec["clips"].items():
        path = local_file(manifest.parent, reference["truth"])
        with path.open("rb") as file:
            actual = hashlib.file_digest(file, "sha256").hexdigest()
        if actual != reference["truth_sha256"]:
            raise ValueError(f"Clip {clip}: reference note file differs from the trial manifest")
        notes = read_truth(path)
        if not notes:
            raise ValueError(f"Clip {clip}: reference notes are empty")
        references[clip] = notes
    return spec["trial_id"], references


def read_attempts(path, references):
    attempts = {}
    used_exports = set()
    with path.open(encoding="utf-8-sig", newline="") as file:
        for line, raw in enumerate(csv.DictReader(file), start=2):
            try:
                slot = raw["slot"].strip().upper()
                order = int(raw["order"])
                key = (slot, order)
                if slot not in SLOTS or order not in (1, 2) or key in attempts:
                    raise ValueError("invalid or duplicate participant slot/order")
                condition, clip = SLOTS[slot][order - 1]
                if (raw["condition"].strip().lower(), raw["excerpt"].strip().upper()) != (
                    condition, clip
                ):
                    raise ValueError("condition or clip differs from the assigned order")
                status = raw["status"].strip().lower()
                if status not in ("pending", "completed", "abandoned"):
                    raise ValueError("status must be pending, completed or abandoned")
                attempt = {"condition": condition, "excerpt": clip, "status": status}
                if status == "pending":
                    attempts[key] = attempt
                    continue

                host, version = raw["host"].strip(), raw["host_version"].strip()
                seconds = float(raw["elapsed_seconds"])
                if not host or not version or not math.isfinite(seconds) or seconds <= 0:
                    raise ValueError("record host, version and positive elapsed seconds")
                fallback = raw["manual_fallback"].strip().lower()
                if fallback not in ("yes", "no") or (condition == "manual" and fallback == "yes"):
                    raise ValueError("record whether the assisted attempt fell back to manual work")
                reason = raw.get("notes", "").strip()
                attempt.update(host=host, host_version=version, elapsed_seconds=seconds,
                               manual_fallback=fallback == "yes", notes=reason)
                if status == "abandoned" and not reason:
                    raise ValueError("record why the attempt was abandoned")
                if status == "completed":
                    filename = raw["midi_file"].strip()
                    output = local_file(path.parent, filename)
                    if output in used_exports:
                        raise ValueError("the edited MIDI file is already assigned to another attempt")
                    used_exports.add(output)
                    edited_notes = read_edited_midi(output)
                    if not edited_notes:
                        raise ValueError("a completed attempt must contain an edited pitched note track")
                    attempt["midi_file"] = filename
                    attempt["accuracy"] = scores(counts(references[clip], edited_notes))
                attempts[key] = attempt
            except (KeyError, AttributeError, ValueError, OSError) as error:
                raise ValueError(f"Attempt row {line}: {error}") from error
    return attempts


def score_trial(manifest, attempt_csv):
    trial, references = load_references(manifest)
    attempts = read_attempts(attempt_csv, references)
    pairs = {}
    reductions, f1_differences = [], []
    for slot, assignment in SLOTS.items():
        ordered = [
            attempts.get((slot, position),
                         {"condition": condition, "excerpt": clip, "status": "pending"})
            for position, (condition, clip) in enumerate(assignment, start=1)
        ]
        pair = {"attempts": ordered}
        pairs[slot] = pair
        started = [attempt for attempt in ordered if attempt["status"] != "pending"]
        if len(started) == 2:
            hosts = {(attempt["host"].casefold(), attempt["host_version"].casefold())
                     for attempt in started}
            if len(hosts) != 1:
                raise ValueError(f"{slot}: use the same host and version in both attempts")
        if any(attempt["status"] != "completed" for attempt in ordered):
            continue
        arms = {attempt["condition"]: attempt for attempt in ordered}
        manual, assisted = arms["manual"], arms["assisted"]
        savings = 1 - assisted["elapsed_seconds"] / manual["elapsed_seconds"]
        difference = (assisted["accuracy"]["onset_pitch_offset"]["f1"] -
                      manual["accuracy"]["onset_pitch_offset"]["f1"])
        pair.update(time_reduction=savings, assisted_minus_manual_offset_f1=difference)
        reductions.append(savings)
        f1_differences.append(difference)

    time_median = median(reductions) if reductions else None
    f1_median = median(f1_differences) if f1_differences else None
    if len(reductions) < len(SLOTS):
        outcome = "inconclusive"
    else:
        passes = time_median >= REQUIRED_SAVINGS and abs(f1_median) <= F1_MARGIN + 1e-12
        outcome = "pass" if passes else "fail"
    return {
        "trial_id": trial,
        "outcome_from_submitted_records": outcome,
        "completed_pairs": len(reductions),
        "required_pairs": len(SLOTS),
        "median_paired_time_reduction": time_median,
        "median_paired_offset_f1_difference": f1_median,
        "required_time_reduction": REQUIRED_SAVINGS,
        "offset_f1_equivalence_margin": F1_MARGIN,
        "pairs": pairs,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("attempts", type=Path)
    parser.add_argument("--report", type=Path, help="Write to a new JSON file")
    args = parser.parse_args()
    try:
        result = score_trial(args.manifest, args.attempts)
        rendered = json.dumps(result, indent=2) + "\n"
        if args.report:
            with args.report.open("x", encoding="utf-8") as file:
                file.write(rendered)
            print(f"{result['outcome_from_submitted_records']}: "
                  f"{result['completed_pairs']}/{result['required_pairs']} complete pairs")
        else:
            print(rendered, end="")
    except (OSError, ValueError, KeyError, TypeError) as error:
        parser.exit(1, f"Pilot scoring failed: {error}\n")


if __name__ == "__main__":
    main()
