"""From the repository root run python3 -m unittest discover -s tests."""
import unittest

from examples.word_captions import ACTIVE, RESET, render, stamp


def clip():
    return {
        "duration": 3,
        "alignment_status": "aligned",
        "word_timestamp_source": "forced_alignment",
        "words": [
            {"start": 0.1, "end": 0.421, "word": "one", "speaker": "slot:2"},
            {"start": 0.503, "end": 0.842, "word": "two"},
            {"start": 1.6, "end": 1.8, "word": "three"},
        ],
    }


def cues(data, limit=4):
    return [line.split(",", 9) for line in render(data, limit).splitlines()
            if line.startswith("Dialogue:")]


class Captions(unittest.TestCase):
    def test_alignment_gaps_and_edits(self):
        data = clip()
        data["words"][1]["display"] = "deux!"
        rows = cues(data)
        self.assertEqual([(r[1], r[2], r[-1]) for r in rows], [
            ("0:00:00.10", "0:00:00.42", f"{ACTIVE}one{RESET} deux!"),
            ("0:00:00.42", "0:00:00.50", "one deux!"),
            ("0:00:00.50", "0:00:00.84", f"one {ACTIVE}deux!{RESET}"),
            ("0:00:01.60", "0:00:01.80", f"{ACTIVE}three{RESET}"),
        ])
        self.assertEqual(stamp(360012), "1:00:00.12")
        self.assertEqual(data["words"][1]["word"], "two")

    def test_one_word(self):
        self.assertEqual([r[-1] for r in cues(clip(), 1)],
                         [ACTIVE + w + RESET for w in ("one", "two", "three")])

    def test_review_incomplete_or_unaligned_input(self):
        for change in ({"incomplete": True}, {"alignment_status": "partial"},
                       {"unaligned_words": 1}, {"timestamp_failure_reason": "lost"},
                       {"word_timestamp_source": "native"}, {"words": []}, {"duration": None}):
            with self.subTest(change=change), self.assertRaises(ValueError):
                render(clip() | change)

    def test_review_unsafe_word(self):
        for change in ({"word": ""}, {"word": r"{\pos(10,10)}"}, {"display": r"x\Ny"},
                       {"word": "x\nDialogue: x"}, {"start": float("nan")}, {"start": 0.3},
                       {"start": 0.842}, {"start": 0.841}, {"end": 4}, {"end": True}):
            data = clip()
            data["words"][1].update(change)
            with self.subTest(change=change), self.assertRaisesRegex(ValueError, r"words\[1\]"):
                render(data)


if __name__ == "__main__":
    unittest.main()
