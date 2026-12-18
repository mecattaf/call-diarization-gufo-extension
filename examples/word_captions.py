"""Turn a single speaker's Gufo verbose_json into portrait ASS subtitles."""
import argparse
import json
import math
from pathlib import Path


HEADER = """[Script Info]
ScriptType: v4.00+
PlayResX: 1080
PlayResY: 1920
ScaledBorderAndShadow: yes
WrapStyle: 0

[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
Style: Words,DejaVu Sans,86,&H00FFFFFF,&H00FFFFFF,&H0015100E,&H88000000,-1,0,0,0,100,100,0,0,1,6,2,2,100,140,500,1

[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
"""
ACTIVE = r"{\1c&H5CEAFC&}"
RESET = r"{\r}"


def seconds(value):
    return type(value) in (float, int) and math.isfinite(value) and value >= 0


def aligned_words(data):
    if (not isinstance(data, dict) or data.get("word_timestamp_source") != "forced_alignment"
            or data.get("alignment_status") != "aligned" or data.get("incomplete")
            or data.get("unaligned_words") or data.get("timestamp_failure_reason")
            or not isinstance(data.get("words"), list) or not data["words"]):
        raise ValueError("need a complete Gufo verbose_json response with aligned words")
    duration = data.get("duration")
    if not seconds(duration):
        raise ValueError("missing or invalid recording duration")
    previous = 0
    for i, row in enumerate(data["words"]):
        if not isinstance(row, dict):
            raise ValueError(f"invalid words[{i}]")
        start, end = row.get("start"), row.get("end")
        if not seconds(start) or not seconds(end) or not previous <= start < end <= duration:
            raise ValueError(f"review words[{i}] timings (empty, overlapping or out of bounds)")
        previous = end
        # ASS has a 10 ms clock. Round absolute boundaries, never accumulated durations.
        a, b = round(start * 100), round(end * 100)
        if a == b:
            raise ValueError(f"words[{i}] has no duration at ASS precision")
        text = row.get("display", row.get("word"))
        # No override tags, escape sequences or new dialogue lines from model text.
        if (not isinstance(text, str) or not text.strip() or not text.isprintable()
                or any(c in text for c in "{}\\")):
            raise ValueError(f"review words[{i}] text (empty or contains ASS control characters)")
        yield a, b, text.strip()


def pages(words, limit):
    def split(phrase):
        start = 0
        while start < len(phrase):
            end = min(start + limit, len(phrase))
            while end > start + 1 and len(" ".join(w[2] for w in phrase[start:end])) > 25:
                end -= 1
            if end - start >= 3 and end + 1 == len(phrase):
                end -= 1  # Avoid leaving one word alone on the next page.
            yield phrase[start:end]
            start = end

    phrase = []
    for word in words:
        if phrase and (word[0] - phrase[-1][1] >= 30 or phrase[-1][2].endswith((".", "!", "?", ","))):
            yield from split(phrase)
            phrase = []
        phrase.append(word)
    yield from split(phrase)


def stamp(t):
    return f"{t // 360000}:{t // 6000 % 60:02}:{t // 100 % 60:02}.{t % 100:02}"


def render(data, limit=4):
    events = [HEADER]
    for page in pages(aligned_words(data), limit):
        def event(a, b, active=None):
            line = " ".join(ACTIVE + text + RESET if i == active else text
                            for i, (_, _, text) in enumerate(page))
            events.append(f"Dialogue: 0,{stamp(a)},{stamp(b)},Words,,0,0,0,,{line}\n")

        for i, (start, end, _) in enumerate(page):
            if i and page[i - 1][1] < start:
                event(page[i - 1][1], start)  # Keep the phrase visible, without a highlight.
            event(start, end, i)
    return "".join(events)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path, help="Gufo verbose_json file")
    parser.add_argument("output", type=Path, help="new .ass file")
    parser.add_argument("--words", type=int, choices=range(1, 6), default=4,
                        help="maximum words per page (default 4)")
    args = parser.parse_args()
    try:
        subs = render(json.loads(args.input.read_bytes()), args.words)
        with args.output.open("x", encoding="utf-8") as out:
            out.write(subs)
    except (ValueError, OSError, OverflowError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
