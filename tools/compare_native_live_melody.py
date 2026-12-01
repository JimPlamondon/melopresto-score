#!/usr/bin/env python3
"""Compare saved Score notation with the independent live-input fixture."""

import argparse
import json
from pathlib import Path
from xml.etree import ElementTree as ET


ROOT = Path(__file__).resolve().parents[1]
DATA = ROOT / "src/engraving/tests/melostaff_data"
FIXTURE = DATA / "native-live-melody.json"
EXPECTED = DATA / "native-live-melody.mscx"
DURATIONS = {"quarter": 1, "half": 2}


def read_occurrences(path, allow_trailing_empty=False):
    score = ET.parse(path).getroot().find("Score")
    if score is None:
        raise ValueError(f"{path}: missing Score")
    staff = score.find("Staff[@id='1']")
    if staff is None:
        raise ValueError(f"{path}: missing first staff")
    measures = staff.findall("Measure")
    if len(measures) == 5 and allow_trailing_empty:
        tail = measures[-1].find("voice")
        rests = [] if tail is None else [item for item in tail if item.tag in ("Chord", "Rest")]
        if not rests or any(item.tag != "Rest" for item in rests) or sum(
            DURATIONS.get(item.findtext("durationType"), 0) for item in rests
        ) != 4:
            raise ValueError(f"{path}: fifth measure is not entirely silent")
        measures = measures[:4]
    if len(measures) != 4:
        raise ValueError(f"{path}: expected four measures, found {len(measures)}")
    occurrences = []
    for measure_index, measure in enumerate(measures):
        voice = measure.find("voice")
        if voice is None:
            raise ValueError(f"{path}: missing voice in measure {measure_index + 1}")
        beat = measure_index * 4
        for chord_or_rest in voice:
            if chord_or_rest.tag not in ("Chord", "Rest"):
                continue
            length = DURATIONS.get(chord_or_rest.findtext("durationType"))
            if length is None:
                raise ValueError(f"{path}: unsupported duration at beat {beat}")
            if chord_or_rest.tag == "Chord":
                for note in chord_or_rest.findall("Note"):
                    identity = tuple(int(note.findtext(tag)) for tag in ("meloNPer", "meloNGen", "pitch", "tpc"))
                    tie = note.find("Spanner[@type='Tie']")
                    if tie is not None and tie.find("prev") is not None:
                        prior = next((item for item in reversed(occurrences)
                                      if tuple(item[2:]) == identity and item[0] + item[1] == beat), None)
                        if prior is None:
                            raise ValueError(f"{path}: orphan tie at beat {beat} for {identity}")
                        prior[1] += length
                    else:
                        occurrences.append([beat, length, *identity])
            beat += length
        if beat != (measure_index + 1) * 4:
            raise ValueError(f"{path}: measure {measure_index + 1} has {beat - 4 * measure_index} beats")
    return sorted(occurrences)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("captured", type=Path)
    parser.add_argument("--allow-trailing-empty", action="store_true",
                        help="accept the empty measure Score appends when its grid advances past the phrase")
    args = parser.parse_args()
    fixture = json.loads(FIXTURE.read_text(encoding="utf-8"))
    intended = sorted([note["beat"], note["length"], note["n_per"], note["n_gen"], note["pitch"], note["tpc"]]
                      for note in fixture["notes"])
    if read_occurrences(EXPECTED) != intended:
        raise ValueError("generated expected Score differs from the hand-specified fixture")
    actual = read_occurrences(args.captured, args.allow_trailing_empty)
    if actual != intended:
        missing = [item for item in intended if item not in actual]
        extra = [item for item in actual if item not in intended]
        raise ValueError(f"captured Score differs: missing={missing}, extra={extra}")
    same_pitch_pairs = [(a, b) for a in actual for b in actual if a < b and a[4] == b[4]
                        and a[2:4] != b[2:4]]
    if len(same_pitch_pairs) < 3:
        raise ValueError("fixture lost distinct lattice positions at a common MIDI pitch")
    print(f"PASS: {len(actual)} exact note occurrences in four measures; ties normalized; "
          f"{len(same_pitch_pairs)} distinct same-pitch coordinate pairs"
          + ("; one trailing empty measure allowed" if args.allow_trailing_empty else ""))


if __name__ == "__main__":
    try:
        main()
    except ValueError as error:
        raise SystemExit(f"FAIL: {error}") from None
