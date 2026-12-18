# Call diarization reference

Use Nemotron 3.5 Transcribe as the reference provider for this extension's
post-call tests. The examples below assume one finished recording per
request. A speaker label belongs to that recording only. For measured
behavior and limits on long replays, see the [quality report](QUALITY.md#request-errors-and-replay).

## Which response should a client keep?

Use `verbose_json` as the source for downstream processing. Keep the text,
native speaker activity and aligned words separately. Speaker activity can
overlap, and intervals with no text still matter. A word can lack a speaker.
Do not assign it to the nearest turn or force an unknown speaker into slot 0.

Use `diarized_json` when you only need attributed text. Gufo emits one
segment per labeled, aligned word for Nemotron. Its start and end are the
word's original bounds. Joining adjacent rows can invent speech in a pause.
For an utterance provider such as VibeVoice, each labeled utterance keeps its
original interval. The same client can read both. Neither the segment count
nor the number of speakers should be inferred from the largest slot number.

Read `incomplete` separately from `diarization_status`. A token cap can
truncate an otherwise fully attributed transcript. Missing speakers or
unaligned words can make attribution partial. If no attributed rows survive
despite nonempty text, Gufo reports `unavailable`. Keep the text in either
case. Silence can produce an empty transcript.

## Errors and recovery

On a host with [Gufo #2147](https://github.com/gufo-org/gufo/pull/2147),
correct an `invalid_transcription_request` before retrying. Check for chat
control tokens in prompt and language, embedded NUL bytes, misplaced or
repeated audio locators, and input that exceeds the decoder context.
A rejected request must leave the next call usable. On a stream, expect
one terminal error and no completion event.

An unreadable recording uses `invalid_audio_input`. An unsupported
`max_tokens` value uses `invalid_max_tokens`. A model configuration or
backend failure stays a server error. The SDK's generic invalid-argument
status alone cannot distinguish a bad recording from a missing model head.

## Reproduce the response checks

Start the [local server](../README.md#use). Use a short clip with speech
and a private directory for responses. The checker reads files locally
and prints no transcript.

```sh
umask 077
url=http://127.0.0.1:8080/v1/audio/transcriptions
model=nemotron-3.5-transcribe
clip=call.wav
for format in verbose_json diarized_json; do
  curl -fsS "$url" -F "file=@$clip" -F "model=$model" \
    -F "response_format=$format" -o "${format%_json}.json"
done
curl -fsS "$url" -F "file=@$clip" -F "model=$model" \
  -F response_format=diarized_json -F stream=true -o stream.sse
curl -fsS "$url" -F "file=@$clip" -F "model=$model" \
  -F response_format=verbose_json -o replay.json
python3 tests/check_call.py verbose.json diarized.json \
  --stream stream.sse --replay replay.json
```

For VibeVoice use `model=vibevoice-asr`, mean encoder noise and the
checker's `--utterances` option. Keep the recording, prompt, language and
token budget identical across calls. The comparison assumes repeatable
decoding. It checks consistency across representations, not accuracy
against human annotations. Use the [AMI evaluation](QUALITY.md) for that.
