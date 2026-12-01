#!/usr/bin/env python3
"""Generate the hand-specified MeloPresto Score live-input oracle."""

import json
from pathlib import Path
from xml.etree import ElementTree as ET


ROOT = Path(__file__).resolve().parents[1]
DATA = ROOT / "src/engraving/tests/melostaff_data"
SPEC = DATA / "native-live-melody.json"
TEMPLATE = DATA / "melo-template.mscx"
OUTPUT = DATA / "native-live-melody.mscx"
BLANK = DATA / "native-live-melody-blank.mscx"


def append_text(parent, tag, value):
    child = ET.SubElement(parent, tag)
    child.text = str(value)
    return child


def main():
    fixture = json.loads(SPEC.read_text(encoding="utf-8"))
    assert fixture["schema"] == "melo-score-live-melody-v1"
    assert fixture["meter"] == [4, 4]
    notes = fixture["notes"]
    assert sorted(note["token"] for note in notes) == list(range(1, len(notes) + 1))
    assert {(note["name"], note["n_per"], note["n_gen"], note["pitch"]) for note in notes if note["beat"] in (2, 3, 8, 9)} == {
        ("Fi₀", -2, 4, 66), ("Se₀", 5, -8, 66),
        ("Di₀", -3, 5, 61), ("Ra₀", 4, -7, 61),
    }
    assert len([note for note in notes if note["beat"] == 12]) == 2
    assert all(0 <= note["beat"] < 16 and note["length"] in (1, 2) and note["beat"] + note["length"] <= 16 for note in notes)

    tree = ET.parse(TEMPLATE)
    score = tree.getroot().find("Score")
    assert score is not None
    title = score.find(".//VBox/Text/text")
    assert title is not None
    title.text = fixture["title"]
    staff = score.find("Staff[@id='1']")
    assert staff is not None
    for measure in staff.findall("Measure"):
        staff.remove(measure)

    for measure_index in range(4):
        measure = ET.SubElement(staff, "Measure")
        voice = ET.SubElement(measure, "voice")
        if measure_index == 0:
            signature = ET.SubElement(voice, "TimeSig")
            append_text(signature, "sigN", 4)
            append_text(signature, "sigD", 4)
        beat = 4 * measure_index
        while beat < 4 * (measure_index + 1):
            chord_notes = [note for note in notes if note["beat"] == beat]
            assert chord_notes, f"missing attack at beat {beat}"
            length = chord_notes[0]["length"]
            assert all(note["length"] == length for note in chord_notes)
            chord = ET.SubElement(voice, "Chord")
            append_text(chord, "durationType", "quarter" if length == 1 else "half")
            for item in chord_notes:
                note = ET.SubElement(chord, "Note")
                append_text(note, "meloNPer", item["n_per"])
                append_text(note, "meloNGen", item["n_gen"])
                append_text(note, "pitch", item["pitch"])
                append_text(note, "tpc", item["tpc"])
            beat += length

    ET.indent(tree, space="  ")
    tree.write(OUTPUT, encoding="utf-8", xml_declaration=True)
    print(OUTPUT)

    blank = ET.parse(TEMPLATE)
    blank_score = blank.getroot().find("Score")
    assert blank_score is not None
    blank_title = blank_score.find(".//VBox/Text/text")
    assert blank_title is not None
    blank_title.text = fixture["title"] + " capture"
    blank_staff = blank_score.find("Staff[@id='1']")
    assert blank_staff is not None
    for measure in blank_staff.findall("Measure"):
        blank_staff.remove(measure)
    for measure_index in range(4):
        measure = ET.SubElement(blank_staff, "Measure")
        voice = ET.SubElement(measure, "voice")
        if measure_index == 0:
            signature = ET.SubElement(voice, "TimeSig")
            append_text(signature, "sigN", 4)
            append_text(signature, "sigD", 4)
        for _ in range(4):
            rest = ET.SubElement(voice, "Rest")
            append_text(rest, "durationType", "quarter")
    ET.indent(blank, space="  ")
    blank.write(BLANK, encoding="utf-8", xml_declaration=True)
    print(BLANK)


if __name__ == "__main__":
    main()
