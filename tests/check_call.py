"""Check saved Gufo call responses locally. Never print transcript content."""
import argparse
import json
from pathlib import Path


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def check(verbose, diarized, *, utterances=False, stream=None, replay=None):
    """Compare representations of the same voiced clip under identical settings."""
    require(verbose["text"].strip(), "use a clip with speech")
    for field in ("text", "duration", "incomplete", "alignment_status",
                  "unaligned_words", "timestamp_failure_reason"):
        require(verbose.get(field) == diarized.get(field), f"{field} changed")
    duration = verbose["duration"]
    activity = verbose["segments"]
    require(activity and verbose["segment_timestamp_source"] == "native",
            "expected native segments")
    for index, row in enumerate(activity):
        require(row["id"] == index, "verbose segment order changed")
    if utterances:
        require("words" not in verbose, "unexpected word times")
        source, key = activity, "text"
    else:
        require(all(not row["text"] for row in activity), "activity contains text")
        require(verbose["word_timestamp_source"] == "forced_alignment",
                "expected forced word alignment")
        source, key = verbose["words"], "word"
    for row in activity + verbose.get("words", []):
        require(0 <= row["start"] <= row["end"] <= duration, "invalid time bounds")
        if "speaker" in row:
            require(isinstance(row["speaker"], str) and row["speaker"], "invalid speaker")

    # Preserve the source rows, even if they overlap or share a speaker.
    expected = []
    missing = bool(verbose.get("unaligned_words"))
    for row in source:
        if not row[key]:
            continue
        if "speaker" not in row:
            missing = True
            continue
        expected.append((row[key], row["speaker"], row["start"], row["end"]))
    rows = diarized["segments"]
    actual = [(s["text"], s["speaker"], s["start"], s["end"]) for s in rows]
    require(actual == expected, "attribution or interval changed")
    require(len({s["id"] for s in rows}) == len(rows), "duplicate segment id")
    require(all(s["type"] == "transcript.text.segment" for s in rows), "invalid segment type")
    require(diarized["speaker_count"] == len({s["speaker"] for s in rows}),
            "speaker_count disagrees with returned rows")
    status = "unavailable" if not rows else "partial" if missing else "complete"
    require(diarized["diarization_status"] == status, "incorrect attribution status")

    if replay is not None:
        for field in ("text", "raw_model_text", "segments", "words", "generated_tokens",
                      "incomplete", "alignment_status", "unaligned_words"):
            require(replay.get(field) == verbose.get(field), f"replay changed {field}")
    if stream is not None:
        events = [json.loads(line[5:]) for line in stream.splitlines() if line.startswith("data:")]
        require(events and events[-1]["type"] == "transcript.text.done", "missing final event")
        done = events[-1]
        parts = events[:-1]
        require(all(e["type"] in ("transcript.text.delta", "transcript.text.segment")
                    for e in parts), "unexpected event before completion")
        require("".join(e["delta"] for e in parts if e["type"] == "transcript.text.delta")
                == verbose["text"] == done["text"], "streamed text differs")
        require([e for e in parts if e["type"] == "transcript.text.segment"]
                == rows == done["segments"], "streamed attribution differs")
        for field in ("diarization_status", "speaker_count", "incomplete"):
            require(done.get(field) == diarized.get(field), f"stream changed {field}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("verbose", type=Path)
    parser.add_argument("diarized", type=Path)
    parser.add_argument("--utterances", action="store_true", help="use provider utterance times")
    parser.add_argument("--stream", type=Path, help="diarized_json SSE response")
    parser.add_argument("--replay", type=Path, help="verbose_json after an intervening request")
    args = parser.parse_args()
    check(json.loads(args.verbose.read_bytes()), json.loads(args.diarized.read_bytes()),
          utterances=args.utterances, stream=args.stream.read_text("utf-8") if args.stream else None,
          replay=json.loads(args.replay.read_bytes()) if args.replay else None)
    print("Call response checks passed")
