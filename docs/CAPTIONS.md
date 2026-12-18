# Highlight each word in a portrait video

Use the finished edit with one clear voice. Nemotron aligns the words it
recognizes against the audio. Gufo returns each start and end in seconds.
The example keeps up to four words visible and highlights only the active
one. It also works when a word has no speaker label.

## Get the timings

Start [Gufo with Nemotron](../README.md#use) or use your existing server.
Run these commands from the extension checkout with Python 3.9+ and FFmpeg
with libass. Keep the files private. Use a fresh directory for each video
and point `input.mp4` at a portrait edit that starts at time zero.

```sh
umask 077
mkdir take
ffmpeg -n -v error -i input.mp4 -map 0:a:0 \
  -af aresample=16000:async=1:first_pts=0 -ac 1 -c:a pcm_s16le take/audio.wav
url=http://127.0.0.1:8080/v1/audio/transcriptions
curl -fsS "$url" -F file=@take/audio.wav -F model=nemotron-3.5-transcribe \
  -F response_format=verbose_json -F language=en -o take/words.json
```

Check the audio track and language. The example selects the first audio
track and preserves an initial delay on the video timeline. Re-extract
after trims, cuts or speed changes. Leave music out of the speech track
if possible.

Use `verbose_json.words`. Speaker segments can overlap and have no text.
`diarized_json` can omit words without speakers. Some Gufo versions accept
`timestamp_granularities[]=word` with verbose JSON. The example omits that
optional selector for older servers. Utterance-only output such as
VibeVoice's supplies no timing for individual words.

## Review and burn in

```sh
cp -n take/words.json take/reviewed.json
# Review the words, names, punctuation, and boundaries before rendering.
python3 examples/word_captions.py take/reviewed.json take/words.ass
ffmpeg -n -i input.mp4 -map 0:v:0 -map 0:a:0 -vf ass=take/words.ass \
  -c:v libx264 -crf 18 -pix_fmt yuv420p -c:a copy -movflags +faststart take/captioned.mp4
```

For a single word on screen add `--words 1`. The output path must be new.
The default style targets 9:16 video with DejaVu Sans Bold, an outline
and space below the captions for player controls. Preview it muted,
especially long names and narrow screens. Use AAC encoding instead of
`-c:a copy` if the audio codec is incompatible with MP4.

To fix spelling or add punctuation, give an entry a `display` value in the
review copy. For example, `{"word":"gufo","start":1.12,"end":1.43,"display":"Gufo."}`
keeps the original alignment. The example rejects braces, backslashes
and control characters to prevent subtitle commands in the text.

The tool stops on partial, missing, overlapping or empty timings. Inspect
the reported zero-based word index against the audio before correcting
its bounds. For truncated output, transcribe again with enough context
and output tokens. Review the whole transcript even when the status is
`aligned`. Omitted or misheard words can still occur. A prompt gives the
model context and cannot align a supplied script.

## How close are the highlights?

ASS rounds each absolute boundary to 10 ms. At 30 fps a frame lasts
33 ms, so a very short highlight can fall between frames. The original
JSON retains the model's precision. A phrase disappears across gaps of
300 ms or more. During shorter gaps inside a phrase the text stays white.

On 2026-12-18 I checked eight English excerpts totaling 153.87 s with one
annotated speaker at a time, four each from AMI ES2004a and IS1009a.
I used [the meeting fixtures](QUALITY.md), the IQ4_NL decoder and F16
encoder on Vulkan, context 4,096, English, no prompt and the default
speaker settings. Extension 0.1.3 on Gufo `c543aa52` and the 0.1.4
candidate at `9e68225` on Gufo `e558d329` returned identical word rows.

Of 184 reference words and 171 recognized words, 169 matched in order
after case folding and removing non-alphanumeric characters. On those
matches the median absolute error was **40 ms at the start** and
**48 ms at the end**. The 90th percentiles were 110 and 290 ms. The
largest end difference was 2.06 s. These include the effects of annotation
conventions and pauses. One recognized word had identical start and end
times. The tool flagged it on both builds. Seven clips per build rendered
subtitle files without edits.

This is a small meeting sample. Check a few takes of your own voice
before publishing. In particular, keep the model's times for review
when an end extends into a pause.

### Reproduce the timing sample

See the [per-clip results](artifacts/word-captions.json) for word hashes
and timing errors. Crop each 16 kHz fixture at these sample offsets with the end excluded.
The IS1009a fixture is already cropped to 600 s. Compare the recognized
words to AMI manual annotations 1.6.2 shifted by the clip start. Use
Python's `difflib.SequenceMatcher` on normalized word lists with the
reference first and `autojunk=False`. Pool the absolute boundary errors
from nonempty matching tokens across all clips. Take the median and
nearest-rank 90th percentile. The counts below exclude unmatched words
only in the last column.

| Fixture | Start sample | End sample | Reference | Returned | Matched |
| --- | ---: | ---: | ---: | ---: | ---: |
| ES2004a | 3016800 | 4037759 | 34 | 20 | 20 |
| ES2004a | 7228960 | 7375519 | 18 | 18 | 18 |
| ES2004a | 6064960 | 6256160 | 21 | 21 | 21 |
| ES2004a | 4414720 | 4599200 | 6 | 6 | 5 |
| IS1009a | 4076960 | 4417760 | 52 | 52 | 52 |
| IS1009a | 1450240 | 1724159 | 34 | 34 | 34 |
| IS1009a | 5384800 | 5560800 | 4 | 4 | 4 |
| IS1009a | 4479680 | 4607680 | 15 | 16 | 15 |
