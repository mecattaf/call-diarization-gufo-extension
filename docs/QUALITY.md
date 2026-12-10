# Quality

What was measured for call_diarization 0.1.0, against what, and what was
not. Every number here comes from a retained run and is recorded in a file
under [artifacts/](artifacts/); each section names its file. The runs
themselves (audio, raw responses, logs) stayed on the qualification machine;
the artifacts carry the scores, receipts and SHA-256 values, with host paths
replaced by placeholders such as `<bench>` and `<models>`.

In short: on the whole AMI ES2004a meeting, the provider found the four
speakers with a 21.47% zero-collar DER and an 11.08% speaker-attributed word
error rate (cpWER), in 78 s for 17.5 minutes of audio. On the IS1009a holdout,
which was not used for any choice, it scored 24.62% and 21.51%. This release,
installed with `gufo extension install` into Gufo built from
gufo-org/gufo#1869 at its earlier head `6362adcd`, returned the same
transcript, segments, words, speakers and scores as the production check when
sent the same requests in the same order; sent as a new server's first
request, the whole recording decoded 48 of its 2,560 words differently, with
the same speaker segments. On the pull request's current head, `3758017e`, it
was built, installed and CPU-tested; GPU re-qualification on the merged Gufo
release has not been run yet (section 2). IQ4_NL was kept over Q8_0 and BF16
decoders, which did not improve both fixtures (section 3). Microsoft's
VibeVoice-ASR, measured the same way, was worse on every fixture and 3.7 to
5.7 times slower (section 4).

## 1. Production check

[artifacts/production-check.json](artifacts/production-check.json)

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
contract as a local patch (API 0.3.78 locally), the contract that
gufo-org/gufo#1869 proposes upstream.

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
[artifacts/release-build.json](artifacts/release-build.json)

This release tree was built and installed the way a user installs it, on
the current head of gufo-org/gufo#1869, and served on the GPU from the pull
request's earlier head:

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
  The commit that adds this file was checked the same way; its release notes
  have the result.
- **GPU, on the earlier head.** The same steps had first been run on Gufo
  built from the pull request's previous head,
  `6362adcd758635978afb0c5e600fdab2ec37064e`, which differs from
  `3758017e` only in Gufo's `CMakeLists.txt` (two of the pull request's own
  tests are now also built on Windows). The module installed there, from
  source files identical to this release's, was served from that host on a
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
production's. One possible cause is that NeMo-Speech.cpp reuses its cached
prompt prefix after the first request, computing that prefix differently; this
was not tested.

**Not run yet: GPU re-qualification on the merged Gufo release.** The module
built on `3758017e` has not been run on the GPU, and no Gufo release
carries gufo-org/gufo#1869 yet. Serving this release from the merged Gufo
release and comparing it with the production check, as above, is a pending
step before the extension's registry entry leaves draft
([RELEASING.md](RELEASING.md)).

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
- Other GPUs or Vulkan drivers, concurrent requests, and `--nemotron-speaker-segments native`.
- How much the decoded text varies with server history beyond the one case
  in section 2 (11.08% and 11.12% cpWER on the whole recording).
- `gufo model install nemotron-3.5-transcribe`: the runs used an existing
  copy of the same files (sizes and SHA-256 values as in `models.lock.json`).
- Any GPU run on Gufo at `3758017e` or after gufo-org/gufo#1869 merges
  (section 2); RELEASING.md says what is repeated then.
