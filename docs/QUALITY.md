# Quality

What was measured for call_diarization, on which version, against what, and
what was not. Every number here comes from a retained run and is recorded in a
file under [artifacts/](artifacts/); each section names its file. The runs
themselves (audio, raw responses, logs) stayed on the qualification machine;
the artifacts carry the scores, receipts and SHA-256 values, with host paths
replaced by placeholders such as `<bench>` and `<models>`.

The latest [replay comparison](#request-errors-and-replay) used the
0.1.4 candidate. The whole AMI ES2004a meeting scored 21.47% zero-collar
DER and 11.12% speaker-attributed word error (cpWER). The IS1009a holdout
scored 24.62% and 21.88%. All four speakers were detected in both meetings.
A repeat preserved every speaker assignment but changed some timestamps
in one run. Section 2 describes the earlier dependence on request order
and the decoder reset that addressed it. IQ4_NL was kept over Q8_0 and
BF16 decoders, which did not improve both fixtures (section 3). Microsoft's
VibeVoice-ASR, measured the same way, was worse on every fixture and 3.7 to
5.7 times slower (section 4).

## 1. Production check

[artifacts/production-check.json](artifacts/production-check.json), measured
on 2026-12-10 with the development build that became 0.1.0.

The fixtures are public AMI Meeting Corpus recordings, the headset mix
(`Mix-Headset.wav`) at 16 kHz, four speakers each:

- **ES2004a, whole**: 1,049.35 s.
- **ES2004a overlap crop**: 300 to 600 s of ES2004a, chosen for its
  overlapping speech; it is part of the whole recording, not independent.
- **IS1009a holdout**: the first 600 s of IS1009a, a different meeting and
  speakers, held out from every choice made during development.

The references are the AMI manual annotations 1.6.2, as pyannote's
words-only RTTM with the whole audio scored (pyannote AMI-diarization-setup
at `67c2d539`). The scorer (`score.py`, SHA-256 in each record) uses
pyannote.metrics 4.3.0 for DER and JER with overlap included, at a zero
collar and at ±250 ms, and meeteval 0.4.3 for cpWER and tcpWER (5 s collar).
One speaker mapping is used for each whole fixture; nothing is reassigned
per chunk. The model is never told how many speakers there are.

The run was the production path: the post-call client (`call-diarize`
2.0.0) with its default prompt ("English-language business call. Preserve
personal names, organization names, acronyms, and technical vocabulary
exactly as spoken."), `language=en`, `temperature=0`, an output budget of
`6 × seconds + 24` tokens, through a demand-loading proxy to `gufo serve asr`
with this provider: NVIDIA's IQ4_NL decoder and F16 encoder at revision
`6a0b4021f8a4d09d2cbc48ef27193564b0c21510`, context 73,728, default
`callhome` speaker segments. That Gufo was 0.41.0 with the typed ASR result
contract as a local patch (API 0.3.78 locally), an earlier form of what
gufo-org/gufo#1869 merged.

| Recording | DER 0 / ±250 ms | JER 0 ms | cpWER | tcpWER | Speakers | Tokens | Time |
| --- | --- | --- | --- | --- | --- | --- | --- |
| ES2004a whole, 1,049 s | 21.47% / 13.74% | 23.45% | 11.08% | 13.80% | 4 of 4 | 3,658 | 77.7 s |
| IS1009a holdout, 600 s | 24.62% / 16.40% | 38.23% | 21.51% | 25.00% | 4 of 4 | 1,835 | 39.5 s |
| ES2004a overlap crop, 300 s | 29.36% / 22.73% | 29.09% | 16.76% | 18.73% | 4 of 4 | 1,032 | 25.8 s |

Time is the HTTP request. The overlap crop ran first and its time includes
loading the model on demand; the model was loaded for the other two. Every
run completed (no `incomplete`), every word was aligned, no segment or word
lacked a speaker, and the client qualified each result. In every run the
provider reported verified GPU execution of both the audio encoder and the
text decoder on the Vulkan backend (AMD Radeon 8060S, RADV), with no CPU
fallback.

## 2. The release build

[artifacts/release-gpu-check.json](artifacts/release-gpu-check.json),
[artifacts/install-verification-0.1.2.json](artifacts/install-verification-0.1.2.json),
measured on 2026-12-16 with 0.1.2.

- **Host.** Gufo `main` at `e7b6c36e4227e13cd8a37883b9be7eee1d4d118e`, built
  with Nix (`#sdk`), extension API 0.3.110.
- **SDK.** This flake's `nemo-speech-cpp`: the same NeMo-Speech.cpp commit,
  patch and store path as in the production check.
- **Install.** Commit `6640b4d2` was installed by Git URL with
  `gufo extension install` into an empty directory, and again from a clean
  clone with the network unshared, with no compiler warning. `gufo diagnose`
  lists `nemotron-transcribe` as available, and the CPU test passes. The
  commits after it change only documentation and these records.
- **GPU.** The module installed by URL was served on a private loopback port
  with production's weights, context and server options. The requests carry the
  production client's prompt (checked by SHA-256), language and output budget.

| Server | Request | Response against production | DER 0 / ±250 ms | cpWER | tcpWER | Tokens | Time |
| --- | --- | --- | --- | --- | --- | --- | --- |
| A | 1: overlap crop | identical | 29.36% / 22.73% | 16.76% | 18.73% | 1,032 | 23.5 s |
| A | 2: whole | identical | 21.47% / 13.74% | 11.08% | 13.80% | 3,658 | 84.6 s |
| A | 3: holdout | identical | 24.62% / 16.40% | 21.51% | 25.00% | 1,835 | 40.9 s |
| A | 4: whole, no `max_tokens` | same segments, text differs | 21.47% / 13.74% | 11.68% | 14.10% | 3,666 | 82.8 s |
| B | 1: whole | same segments, text differs | 21.47% / 13.74% | 11.12% | 13.76% | 3,667 | 84.1 s |
| C | 1: whole, no `max_tokens` | same as B | 21.47% / 13.74% | 11.12% | 13.76% | 3,667 | 88.0 s |
| D | 1 to 3: as on A | identical | as on A | as on A | as on A | as on A | 23.6, 84.0, 42.4 s |
| D | 4: whole | same as A's fourth | 21.47% / 13.74% | 11.68% | 14.10% | 3,666 | 85.2 s |

"Identical" means every field of the response that production also had: the
text, the model's own tagged text, every segment and word with its times and
speaker, the token count and the GPU provenance. Segments now also carry an
`id`, equal to their position. Every run was complete, aligned every word, gave
every word and segment a speaker, and verified the GPU execution of encoder and
decoder with no CPU fallback. Servers were ready in 2.7 to 3.2 s with the
weights in the page cache. Time is the HTTP request.

### `max_tokens`

Omitting it changes nothing. C's response is byte-identical to B's, and A's
fourth to D's fourth. The provider's default, 21,624 tokens, is
NeMo-Speech.cpp's own budget for the longest recording accepted (one hour), and
NeMo-Speech.cpp lowers it to `6 × seconds + 24` for shorter audio.

### The words depend on earlier requests

The decoded words of a recording change slightly with what the server decoded
before it. As a new server's first request the whole recording differs from
production in 48 of 2,560 words, and as the fourth in 55. cpWER was 11.08%,
11.12% and 11.68% in the three positions, so one score carries about 0.6
points of this effect. Repeating an order repeats the words. The speaker
segments come from the audio encoder and were the same in every run of this
table for servers A to D; in one earlier repeat (`earlier_repeat` in the
artifact), 2 of the 344 moved by one 10 ms frame.

The cause is in the Vulkan backend (ggml) under NeMo-Speech.cpp, not in Gufo
or this extension. A probe that uses only the SDK's own libllama sent one
957-token text prompt to the same context several times
(`decoder_history_probe` in the artifact):

- After earlier prompts, the same prompt gives different logits, by up to 0.7
  with the 512-token batch NeMo-Speech.cpp uses here. The released cache cells
  still hold old data.
- Clearing that data first gives bit-identical logits.
- With ggml's cooperative-matrix shaders disabled
  (`GGML_VK_DISABLE_COOPMAT=1`), the logits are bit-identical whatever came
  before. Disabling flash attention or sparse attention does not do that.

Server E ran this provider with that setting, as a control. The whole recording
gave byte-identical responses as first and as third request, in the same time
as before. The scores were not better:

| Recording, without cooperative matrices | DER 0 / ±250 ms | cpWER | tcpWER | Time |
| --- | --- | --- | --- | --- |
| ES2004a whole | 21.45% / 13.76% | 11.38% | 13.87% | 87.0, 82.7 s |
| ES2004a overlap crop | 29.26% / 22.69% | 17.32% | 18.87% | 24.2 s |
| IS1009a holdout | 26.16% / 17.82% | 25.07% | 28.12% | 45.2 s |

The release therefore keeps ggml's defaults. Setting the variable for the
server is an option when repeatable words matter more. Whether ggml or the RADV
driver is at fault was not determined.

### Formats, streaming and the command line

Checked on server A and with `gufo transcribe`, from the same installed module:

- `verbose_json` has segment ids, provenance and `raw_model_text`; `json` (the
  default) and `text` work.
- `stream=true` on 60 s and 300 s of audio ends with one typed
  `transcript.text.done` event, whose text equals the joined deltas.
- Ten seconds of digital silence returns an empty transcript. NeMo-Speech.cpp
  runs neither model for it, so the response has no provenance.
- `max_tokens=20` stops after 20 tokens and is marked `incomplete`; 65,537 is
  refused with status 400.
- Two requests sent at once both complete. Their segments equal those of the
  same clips sent alone; their words differ slightly.
- `gufo transcribe` on a 20 s clip needs no option. 60 s at its default context
  of 1,024 is refused ("audio and output need 1262 tokens, max_model_len is
  1024") and works with `--context 4096`.
- The model sometimes writes a literal `<think>` in its text: it did in the
  20 s clip, and in none of the three recordings above.

### Decoder reset follow-up

The tests above describe the original 0.1.2 candidate at `ed26d1d6`.
This follow-up changes the SDK patch only. When the strict GPU decoder
has a single slot, no in-flight sequence, no batching and no drafter,
it clears the decoder memory and the matching prompt cache before
admitting another request. It uses the same reset as the start of
`serve()`. Other modes still use their existing cache policy.

On 2026-12-16 the Nix SDK build and its guard tests passed. A fresh
offline module install on Gufo `e7b6c36e` linked the rebuilt SDK. With
the same context, weights, prompt and Vulkan defaults as server A,
[these five requests](artifacts/decoder-reset.json) ran on one server.
The fourth omitted `max_tokens`. All five were complete and passed the
client checks, with GPU execution verified for both components.

| Position | Recording | DER 0 / ±250 ms | cpWER |
| --- | --- | --- | --- |
| 1 and 5 | Overlap | 29.36% / 22.73% | 16.76% |
| 2 and 4 | Whole | 21.47% / 13.74% | 11.12% |
| 3 | Holdout | 24.62% / 16.40% | 21.88% |

Each repeated pair was byte-identical. Positions 2 and 4 also matched
server B's first request byte for byte. Against the original production
order the whole meeting changed by +0.04 percentage points of cpWER
and the holdout by +0.37. Both stayed within the 0.5 point tolerance.

On a [fresh server with the reset](artifacts/decoder-reset-contracts.json),
the first request for the whole meeting returned the same bytes as positions
2 and 4. All 19 response checks passed, including silence, token limits and
the streams for 60 and 300 seconds. The 20 and 60 second clips sent together
gave the same text and segments as each clip sent alone. The server
serializes those decodes. The CLI returned nonempty JSON transcription on
the 20 second clip with its default context and token budget. These runs
cover one GPU, with no change to the driver or Vulkan settings.

### Request errors and replay

On 2026-12-18 I compared the 0.1.4 candidate on Gufo
[`e558d329`](https://github.com/gufo-org/gufo/pull/2147) with 0.1.3 on
`c543aa52`. The [test results](artifacts/request-errors-0.1.4.json) record
the response hashes, scores, field comparisons and test order. All runs
used the same IQ4_NL decoder and F16 encoder, RADV on gfx1151, context
73,728, default CallHome smoothing and the post-call client prompt.

The overlap crop, ES2004a and IS1009a matched the earlier decoder-reset
responses byte for byte. All three kept verified encoder and decoder
execution on Vulkan. The fourth request repeated ES2004a without
`max_tokens`. In the first candidate run the text and all 2,560 speaker
assignments matched. One word ended at 1,042.58 s instead of 1,042.59 s. One activity
interval at 1,042.031–1,042.589 s disappeared and another ended at
1,047.999 s instead of 1,048.469 s. Zero-collar DER moved from 21.4736%
to 21.4718%. The 250 ms DER, cpWER and tcpWER were unchanged.

Both the 0.1.3 control and a second 0.1.4 run matched all four reference
hashes, including that final replay. Clients should retain the original
timestamps if they need exact boundaries.

I also ran 14 calls per SDK build directly through
`nemo_speech_asr_diarize_f32`, without Gufo or text decoding. On both
builds the whole meeting and overlap crop produced identical speaker
probabilities on each repeat. On the holdout, only the last eight values
varied. This probe did not reproduce or explain the ES2004a difference.

For the request checks I used the same candidate source on both hosts.
A 30-second clip, context 4,096 and a fixed output cap exercised control
tokens in the prompt and language, duplicate audio locators, an embedded
NUL and a prompt longer than the context. The candidate Gufo host returned
HTTP 400 for each of the five cases. Older Gufo returned 500. Both hosts
sent exactly one error event in each streaming case. All five subsequent
valid responses per server matched on text, raw model output, activity,
words and token count. Bad audio and an excessive token limit retained
their distinct HTTP 400 codes.

I also ran the [response checker](CALLS.md) on that clip with both
providers under the candidate Gufo host. Nemotron returned 54 attributed
words from three speakers. VibeVoice returned four utterances, three
attributed to one speaker and one unattributed. Its diarization status
was partial. Each provider's streamed rows and final text agreed with its
own non-streaming response. This checks representation and recovery on
a short sample. Use the annotated meetings for accuracy comparisons.


## 3. Decoder and encoder precision

[artifacts/precision-decoder.json](artifacts/precision-decoder.json),
[artifacts/precision-encoder.json](artifacts/precision-encoder.json)

NVIDIA ships the decoder as IQ4_NL (and NVFP4), not Q8_0 or BF16. To check
what the 4-bit experts cost, BF16, Q8_0 and IQ4_NL decoders were converted
from NVIDIA's original checkpoint (revision
`16ec754cea39dacada9cf72aa512a47618e5e761`) with NeMo-Speech.cpp's own
converter and llama.cpp's quantizer, and compared with the same encoder,
binary, audio, decoding options and output budget. This control used
context 32,768 and no prompt, so its numbers differ slightly from section 1.

| Decoder | Crop cpWER / tcpWER | Whole cpWER / tcpWER | Peak GPU memory (GTT) |
| --- | --- | --- | --- |
| IQ4_NL | 17.04% / 18.59% | 10.86% / 13.31% | 22.83 GB |
| Q8_0 | 16.76% / 18.31% | 11.23% / 13.61% | 37.51 GB |
| BF16 | 16.62% / 18.03% | 11.46% / 13.72% | 66.46 GB |

Speaker activity comes from the encoder, so DER does not move: 29.36% /
22.73% on the crop for all three, and 21.47% / 13.74% on the whole (BF16's
whole-recording activity was not bit-identical to Q8_0's, 21.4726% against
21.4736% at zero collar). Higher precision gained two or three words on the
crop and lost on the whole recording. IQ4_NL had the
lowest whole-recording word error and a third of BF16's memory, so it stays
the default. This is one meeting (the crop is part of the whole), not a
general equivalence result.

The encoder was also run in the converter's FP32 mode against the shipped
F16 encoder (speaker activity only, no decoding):

| Fixture | F16 DER 0 / ±250 ms | FP32 mode DER 0 / ±250 ms |
| --- | --- | --- |
| ES2004a whole | 21.47% / 13.74% | 21.49% / 13.76% |
| IS1009a holdout | 24.62% / 16.40% | 26.10% / 17.84% |

FP32 mode found the same four speakers with the same mapping and no DER
benefit, so the F16 encoder stays.

## 4. Why this model

[artifacts/comparison-vibevoice.json](artifacts/comparison-vibevoice.json)

The same production check was run with Microsoft's VibeVoice-ASR (original
BF16 weights, native HIP in Gufo, the configuration that development had
tuned for it) on the same host, client, fixtures and scorer:

| Recording | Nemotron DER 0 / ±250 ms, cpWER, time | VibeVoice-ASR DER 0 / ±250 ms, cpWER, time |
| --- | --- | --- |
| ES2004a whole | 21.47% / 13.74%, 11.08%, 78 s | 28.61% / 18.30%, 20.58%, 444 s |
| IS1009a holdout | 24.62% / 16.40%, 21.51%, 39 s | 31.40% / 21.24%, 25.59%, 178 s |
| ES2004a overlap crop | 29.36% / 22.73%, 16.76%, 26 s | 37.89% / 29.43%, 20.70%, 97 s |

On the whole recording and the holdout, VibeVoice-ASR left one segment
without a speaker, so the client held those results for review instead of
qualifying them, and it gives no word times (no tcpWER). Its overlap-crop
time includes loading the model, as for Nemotron. VibeVoice-ASR is not
part of this release.

## 5. Not measured

- Recordings other than these two AMI meetings: other rooms, microphones,
  telephone audio, more than four speakers, or languages other than English.
- Audio longer than 1,049 s. The one-hour limit is the provider's input
  bound and the context's design point, not a measured length.
- Other GPUs or Vulkan drivers, more than two requests at once, and
  `--nemotron-speaker-segments native`.
- The words of these recordings after request orders other than those in
  section 2.
- `gufo model install nemotron-3.5-transcribe`: the runs used an existing
  copy of the same files (sizes and SHA-256 values as in `models.lock.json`).

## 6. The 0.1.0 release build

[artifacts/release-gpu-check-0.1.0.json](artifacts/release-gpu-check-0.1.0.json),
[artifacts/release-build-0.1.0.json](artifacts/release-build-0.1.0.json),
measured on 2026-12-10. 0.1.0 targeted the branch of gufo-org/gufo#1869 before
it merged; section 2 replaces these results.

The 0.1.0 tree was built and installed the way a user installs it, on the
pull request's head of that day, and served on the GPU from its previous head:

- **Host.** Gufo built from gufo-org/gufo#1869 at
  `3758017e71d39a50ad4482646326c917f72013b9` with Nix (`#sdk`, the
  documented module toolchain), reporting extension API 0.3.83.
- **SDK.** `nix build .#nemo-speech-cpp` gave the same store path as the
  SDK of the production check: the same NeMo-Speech.cpp commit, patch and
  build.
- **Install.** `CMAKE_PREFIX_PATH=<SDK> gufo extension install <tree> --yes`
  into empty stores, three times: with the Nix SDK, with an SDK built by the
  README's non-Nix commands, and with the network unshared. Each took 6 to 7
  s, with no compiler warning, and `gufo diagnose` listed
  `nemotron-transcribe` as available. The flake's `default` output, which runs
  the same installer in a Nix build, also built.
- **CPU test.** `nemotron_transcribe.runner` passed, built in a Gufo source
  tree at the same commit; `tools/models/lock.py --check` passed.
- **Install by URL.** After the push, commit `c909548` was installed with
  `gufo extension install <repository>@<commit>` into empty directories
  (8 s, no compiler warning; Gufo recorded the registry
  digest of a clean clone), again from a fresh clone with the network
  unshared, and its CPU test passed from that clone
  ([artifacts/install-verification-0.1.0.json](artifacts/install-verification-0.1.0.json)).
- **GPU, on the earlier head.** The same steps had first been run on Gufo
  built from the pull request's previous head,
  `6362adcd758635978afb0c5e600fdab2ec37064e`, which differs from
  `3758017e` only in Gufo's `CMakeLists.txt` (two of the pull request's own
  tests are now also built on Windows). The module installed there, from
  source files identical to 0.1.0's, was served from that host on a
  private loopback port, with the same weights, context and server options
  as production. The overlap crop and the whole ES2004a recording were sent
  through the same client request function with the same default prompt
  (checked by SHA-256), language and output budget.

| Server | Request | Response against production | DER 0 / ±250 ms | cpWER | tcpWER | Tokens | Time |
| --- | --- | --- | --- | --- | --- | --- | --- |
| A, new | overlap crop | identical | 29.36% / 22.73% | 16.76% | 18.73% | 1,032 | 22.6 s |
| B, new | whole | same segments, text differs | 21.47% / 13.74% | 11.12% | 13.76% | 3,667 | 77.8 s |
| C, new | whole (repeat) | same as B | 21.47% / 13.74% | 11.12% | 13.76% | 3,667 | 91.3 s |
| D, new | overlap crop | identical | 29.36% / 22.73% | 16.76% | 18.73% | 1,032 | 22.4 s |
| D, second request | whole | identical | 21.47% / 13.74% | 11.08% | 13.80% | 3,658 | 79.3 s |

"Identical" means every field of the response: the text, the model's own
tagged text, every segment and word with its times and speaker, the token
count and the GPU provenance. Every run verified encoder and decoder GPU
execution with no CPU fallback, and the client qualified every result. Each
server was ready in 2.2 to 6.2 s with the weights in the page cache; times
are the HTTP request.

The overlap crop matched production exactly. The whole recording sent as a
server's first request kept the same 344 speaker segments and the same DER,
but the decoded text differed in 39 places, mostly a word or two each (48 of
2,560 words; 3,667 tokens against 3,658, cpWER 11.12% against 11.08%). A
second new server (C) reproduced that response exactly, so the decode is
deterministic for a given server history. Sent in the production check's
order, the overlap crop and then the whole recording to one server (D), both
responses were identical to production. The text of a request therefore
depends on whether the server served an earlier one, and the speaker segments
do not. The release build is not the cause: on server D it reproduced
production exactly, and the request fields and prompt were checked equal to
production's. Section 2 has the cause.
