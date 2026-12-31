# Call diarization for Gufo

`call_diarization` adds one speech-recognition provider to
[Gufo](https://github.com/gufo-org/gufo), `nemotron-transcribe`. It runs
NVIDIA's [Nemotron 3.5 Transcribe 30B-A4B](https://huggingface.co/nvidia/NVIDIA-Nemotron-3.5-Transcribe-30B-A4B-GGUF)
inside the Gufo process, through the C SDK of
[NeMo-Speech.cpp](https://github.com/NVIDIA/NeMo-Speech.cpp) on Vulkan. One
request returns a whole recording's transcript, the speaker activity
(including overlapping speech), and each word with its start and end time and
its speaker. Speakers are anonymous slots (`slot:0`, `slot:1`, ...), stable
within one recording.

## Status

Version 0.1.5 adds the benchmark configuration `docs/bench.json` and moves the flake to Gufo v0.45.0; the code is that of 0.1.4, which distinguishes invalid requests from SDK failures.
Rebuild NeMo-Speech.cpp with this checkout's patch even if an earlier ABI 3
library is installed. It adds the `NEMO_SPEECH_ASR_ERROR_INVALID_REQUEST`
status without changing the layout of any C structure.
Build with Gufo extension API **0.3.110** or later. See
[Gufo compatibility](#gufo-compatibility).

Tested on one machine type: AMD Strix Halo (Radeon 8060S, Mesa RADV Vulkan
driver), Linux x86-64.

## Results

The [0.1.4 checks](docs/artifacts/request-errors-0.1.4.json) on
2026-12-18 reproduced the [0.1.2 decoder-reset responses](docs/artifacts/decoder-reset.json)
byte for byte on the first pass through all three fixtures. On the fourth
request ES2004a kept every word and speaker assignment. One word ended
10 ms earlier and two activity intervals changed near the end. See the
[replay comparison](docs/QUALITY.md#request-errors-and-replay).
On the [Gufo #2147](https://github.com/gufo-org/gufo/pull/2147)
host, five rejected inputs each left the next valid transcript, activity,
words and token count unchanged.

Speaker error and word error on public AMI meeting recordings, four speakers
each, with no speaker count given to the model. Each fixture is scored with
one speaker mapping for the whole recording, overlapping speech included.
DER is the diarization error rate at a zero collar and at ±250 ms; cpWER and
tcpWER are the speaker-attributed word error rates (tcpWER also requires each
word within 5 s of the reference time).

| Recording | Length | DER (0 / ±250 ms) | cpWER | tcpWER | Time |
| --- | --- | --- | --- | --- | --- |
| AMI ES2004a, whole | 1,049 s | 21.47% / 13.74% | 11.12% | 13.76% | 78 s |
| AMI IS1009a, 600 s (holdout) | 600 s | 24.62% / 16.40% | 21.88% | 24.41% | 40 s |
| AMI ES2004a, 300 s overlap crop | 300 s | 29.36% / 22.73% | 16.76% | 18.73% | 23 s |

These are single HTTP requests on Gufo `e558d329`, context 73,728, on one
Strix Halo. The overlap crop ran first. The encoder and decoder both
reported verified Vulkan execution without CPU fallback. The crop is part
of ES2004a, so there are two independent meetings.

The original [0.1.2 candidate](https://github.com/mecattaf/call-diarization-gufo-extension/commit/ed26d1d6f2bd7d0e7cc28073f85a9abfc8e3cce9)
repeated the production scores in the original order, but the whole
meeting varied from 11.08% to 11.68% cpWER in other positions.

**The 0.1.2 release includes a decoder reset.** Rebuild NeMo-Speech.cpp from this
checkout with the updated patch. Reusing an earlier ABI 3 library will
miss the fix. On one server the whole meeting now returned identical
bytes twice (11.12% cpWER). The holdout scored 21.88% instead of 21.51%.
See the [request sequence and results](docs/QUALITY.md#decoder-reset-follow-up).

[docs/QUALITY.md](docs/QUALITY.md) has the full results, the precision
controls (IQ4_NL against Q8_0 and BF16 decoders), the comparison that chose
this model, and what was not measured.

## Install

From a clean checkout of this branch, install Gufo at the tested revision, build the patched
NeMo-Speech.cpp SDK ([Build requirements](#build-requirements)), and install
the extension with CMake pointed at that SDK:

```sh
nix profile install github:gufo-org/gufo/3b440f2445c2901626220821dc0f0ebb7b6a52c1#sdk
sdk=$(nix build --no-link --print-out-paths .#nemo-speech-cpp)
CMAKE_PREFIX_PATH=$sdk gufo extension install "$PWD"
gufo model install nemotron-3.5-transcribe
```

`gufo model install` fetches NVIDIA's IQ4_NL decoder and F16 encoder (about
22 GB) at the revision and SHA-256 values in `models.lock.json`.

The flake also builds the pinned Gufo with this extension already installed
as a module, using Gufo's own `gufo extension install`:

```sh
nix build .#default
./result/bin/gufo serve asr --model <model directory> --context 73728
```

Without Nix, build Gufo from `main` with Gufo's
[build guide](https://github.com/gufo-org/gufo/blob/main/docs/install/source.md),
build the SDK with the commands below, and run the same
`CMAKE_PREFIX_PATH=<SDK prefix> gufo extension install ...` with the same
compilers.

### Build requirements

- **NVIDIA NeMo-Speech.cpp 0.3.1** at commit
  `abb0523d8c9cd47737ebf0f6cbe389e5537ff0f8`, with
  [`patches/nvidia_sdk_details.patch`](patches/nvidia_sdk_details.patch)
  applied and the Vulkan backend. The patch adds C ABI 3: the speaker
  activity, aligned words, GPU-execution evidence and cancellation that this
  extension reads. Its library is `libnemo_speech_asr_c.so.3`. An unpatched
  SDK (ABI 2) does not build with this extension, and an SDK whose ABI is not
  3 is refused when a model loads.
- `extension.cmake` finds it with
  `find_package(NeMoSpeech 0.3.1 EXACT CONFIG REQUIRED COMPONENTS ASR)`, so
  configure stops with CMake's message if it is missing. Gufo's SDK does not
  record it. Pass its prefix in `CMAKE_PREFIX_PATH`. In `extension.json`,
  `packages[].nix` names this flake's `nemo-speech-cpp` output. Gufo
  resolves `packages[].pkg_config` at configure time, but the SDK exports
  a CMake package and has no corresponding pkg-config module.
- At run time, a Vulkan driver for the GPU. Nothing else beyond Gufo's own
  dependencies; the build downloads nothing.

With Nix, `nix build .#nemo-speech-cpp` builds the SDK from pinned sources
([`nix/nemo-speech-cpp.nix`](nix/nemo-speech-cpp.nix)) and checks its ABI.
Without Nix, with CMake, Ninja, a C++ compiler, Git, Python 3, pkg-config,
the Vulkan headers and loader, `glslc` (shaderc), the SPIR-V headers and
sentencepiece installed:

```sh
git clone https://github.com/NVIDIA/NeMo-Speech.cpp
cd NeMo-Speech.cpp
git checkout --detach abb0523d8c9cd47737ebf0f6cbe389e5537ff0f8
git submodule update --init llama.cpp   # bd4f514db14d87fded667787a7a963bfbaa98e89
git apply /path/to/call-diarization-gufo-extension/patches/nvidia_sdk_details.patch
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$PREFIX" -DCMAKE_INSTALL_LIBDIR=lib -DCMAKE_INSTALL_INCLUDEDIR=include \
  -DNEMO_SPEECH_BUILD_ASR=ON -DNEMO_SPEECH_BUILD_DIAR=ON -DNEMO_SPEECH_BUILD_SPEECHLM=ON \
  -DNEMO_SPEECH_BUILD_CLI=ON -DNEMO_SPEECH_BUILD_MIC_CAPTURE=OFF -DNEMO_SPEECH_BUILD_TTS=OFF \
  -DNEMO_SPEECH_BUILD_NMT=OFF -DNEMO_SPEECH_BUILD_HTTP=OFF -DNEMO_SPEECH_BUILD_GRPC=OFF \
  -DNEMO_SPEECH_BUILD_TESTS=OFF -DNEMO_SPEECH_BUILD_EXAMPLES=OFF -DNEMO_SPEECH_BUILD_TOOLS=OFF \
  -DNEMO_SPEECH_GGML_PATCHED=OFF -DGGML_CUDA=OFF -DGGML_VULKAN=ON -DGGML_NATIVE=OFF \
  -DGGML_CCACHE=OFF -DLLAMA_CURL=OFF
cmake --build build
cmake --install build
grep -Fx '#define NEMO_SPEECH_ASR_SDK_ABI_VERSION 3' "$PREFIX/include/nemo_speech/asr.h"
```

These are the options of the Nix recipe. They were run as written with GCC
16.2.0, CMake 4.4.4 and Ninja 1.13.2; the installed public headers were
identical to the Nix SDK's in that [earlier build](docs/artifacts/release-build-0.1.0.json).
For 0.1.4, check that the installed header contains
`NEMO_SPEECH_ASR_ERROR_INVALID_REQUEST` as well as the ABI 3 marker.

## Use

See the [call diarization reference](docs/CALLS.md) for the response
contract and an offline checker for both word and utterance providers.

```sh
gufo serve --port 8080 asr --model nemotron-3.5-transcribe --context 73728
```

After `gufo model install`, the model ID resolves to the installed files.
`--model` also takes the model directory or the IQ4_NL decoder file, which is
how the runs in [QUALITY.md](docs/QUALITY.md) were made; the decoder names its
encoder, which must sit beside it (`--mmproj` overrides it). Send a finished
recording to Gufo's OpenAI-style endpoint:

```sh
curl http://127.0.0.1:8080/v1/audio/transcriptions \
  -F file=@call.wav -F model=nemotron-3.5-transcribe \
  -F response_format=verbose_json -F language=en -F temperature=0 \
  -F prompt="English-language business call. Preserve personal names, organization names, acronyms, and technical vocabulary exactly as spoken."
```

The `verbose_json` response has:

- `text` and `raw_model_text` (the model's own output with its `<spk:N>`
  tags);
- `segments`: speaker activity from the speaker encoder, each with `id`,
  `start`, `end` and `speaker`, overlapping when people talk at once
  (`segment_timestamp_source` is `native`);
- `words`: each word with `start`, `end` and `speaker`, from forced
  alignment (`word_timestamp_source` is `forced_alignment`);
- `alignment_status`, and `incomplete` when the output budget ran out, words
  could not be aligned, or the times could not be reported; in the last case
  the text stays, the times are dropped and `timestamp_failure_reason` says
  why;
- `inference_provenance`: the encoder and decoder backend and device, and
  whether their GPU execution was verified.

A word or segment without a speaker has none; the extension does not guess.
`--nemotron-speaker-segments callhome` (the default) applies NeMo's CallHome
smoothing (onset/offset thresholds, minimum durations, padding) to the
speaker encoder's 10 ms activity; `native` keeps the encoder's plain
0.5-threshold intervals. Words and their speakers are the same in both.

With `response_format=diarized_json`, Gufo returns the text and one segment
per labeled word, preserving the original interval. Use `verbose_json` for
native activity, including overlaps. The diarized stream sends these word
segments before the final `transcript.text.done` event.

`response_format` may also be `json` (the default, text only) or `text`, and
`stream=true` sends the text as it is decoded, then a
`transcript.text.done` event with the `verbose_json` fields.

A request needs no `max_tokens`: NeMo-Speech.cpp budgets `6 × seconds + 24`
output tokens for a recording, and the provider's default never cuts below
that. A `max_tokens` (at most 65,536) can only lower the budget; a transcript
it cuts short is marked `incomplete`. Without `prompt`, the provider uses
NeMo-Speech.cpp's default instruction; with one, it asks for a speaker-tagged
transcript and appends the prompt as context terms. A `language` is passed to
the model.

With [Gufo #2147](https://github.com/gufo-org/gufo/pull/2147), invalid prompt
or language fields and requests that exceed the decoder context return HTTP
400 with code `invalid_transcription_request`. An open stream reports the
same code in its error event. Earlier hosts report these provider failures
as `500 transcription_failed`. Undecodable audio keeps `invalid_audio_input`.
The SDK uses its own tokenizer and prompt rules. It accepts native speaker
tags and rejects chat control tokens. Both text fields reject embedded NUL
bytes before calling the C API.

The audio and its output budget must fit `--context`: 18.5 tokens per second
of audio plus 152. 73,728 covers the one-hour limit; Gufo's defaults cover 213
seconds (`serve asr`, 4,096) and 47 seconds (`gufo transcribe`, 1,024), and
longer audio is refused with the number it needs. One hour of 16 kHz mono
16-bit WAV (115 MB) fits Gufo's default request limit of 128 MiB; raise
`--max-request-bytes` for larger files.

The same model transcribes a file without a server:

```sh
gufo transcribe --model nemotron-3.5-transcribe --context 73728 \
  --language en --format json call.wav
```

## Single-speaker captions

Use the [word caption guide](docs/CAPTIONS.md) to review aligned words
and burn highlights into a portrait video with FFmpeg. The [example](examples/word_captions.py)
reads verbose JSON locally and needs only the Python standard library.

## Limits

- **One recording of at most one hour** (3,600 s) per request. Longer audio
  is refused, not split. Requests are post-call: the provider takes a
  finished recording, not live audio.
- **Vulkan only.** The provider runs on NeMo-Speech.cpp's Vulkan backend; it
  does not use Gufo's HIP kernels (`serving.hip` is false). One loaded model
  serves one request at a time.
- **No speculative decoding.** The pinned NeMo-Speech.cpp Vulkan path has
  neither MTP nor DFlash; both are off.
- **English.** Only English recordings were measured. NVIDIA's model card
  lists other languages; they are untested here.
- **The patched SDK is required** (C ABI 3), and it cannot replace the
  ABI 2 library of other programs.
- **Measured on two meetings** (AMI ES2004a and IS1009a), close-talk mixed
  audio of four speakers, on one machine type. Speaker slots are anonymous;
  mapping them to people is the caller's job.
- About 22 GB of weights; the decoder loads into GPU-visible memory.

## Gufo compatibility

The `api_version` in `extension.json` is `>= 0.3.110`, the minimum tested
API; there is no upper bound. The flake pins Gufo v0.45.0, `3b440f24` (API 0.3.138). The extension returns the timed
speaker results of
[gufo-org/gufo#1869](https://github.com/gufo-org/gufo/pull/1869), merged on
2026-12-13. The new request classification is optional at build time.

It includes only promised headers (`<gufo/ext/asr.hpp>`, `audio.hpp`,
`gguf_reader.hpp`, `registry.hpp` and its generated constants) and links only
`gufo_ext_runtime`, `gufo_ext_core`, `Threads::Threads` and
`NeMoSpeech::ASR`. No experimental header is used.

The artifact key `gguf:nemotron_h_moe:transcribe` distinguishes this
provider from other ASR providers using the same architecture. Gufo
checks key conflicts within each capability when installing modules.
For automatic ASR selection it calls provider probes in registration
order. [This probe](src/runner.cpp) requires `general.architecture` equal
to `nemotron_h_moe` and `nemo_speech.speech_model` containing
`Transcribe`. Resolution also checks that the named encoder is a file
beside the decoder.

Known to build:

| Version | Gufo | API | Verification |
| --- | --- | --- | --- |
| 0.1.5 | v0.45.0 `3b440f24` and `main` at `80fa31892f3c` | 0.3.138 and 0.3.147 | 2026-12-27: `gufo extension install` and provider discovery on both, with the NeMo-Speech.cpp SDK of 0.1.4. Benchmarks in `docs/benchmarks.json` (Gufo v0.45.0, 10 s clip): 0.83 s per request alone, 12.3x real time with 8 at once, 6.9 s cold load from a local NVMe drive. Stage times and device memory are not in the file: Gufo reports no stage timings for this provider, and the harness's `hipMemGetInfo` counter does not see Vulkan allocations, so the memory row is marked unsupported rather than given a number. |
| 0.1.4 | `e7b6c36e` through `c543aa52` and Gufo #2147 at `e558d329` | 0.3.110 through 0.3.115 | Offline installation and discovery on all six SDKs. GPU recovery on the last two. |
| 0.1.3 | `e7b6c36e` and `c543aa52` | 0.3.110 and 0.3.114 | Offline SDK installation and provider discovery on both revisions. CPU runner tests on `c543aa52`. |
| 0.1.2 | `main` at `e7b6c36e4227e13cd8a37883b9be7eee1d4d118e` (unreleased) | 0.3.110 | 2026-12-16: installed with `gufo extension install`, CPU test passed, qualified on the GPU ([QUALITY.md](docs/QUALITY.md#2-the-release-build)) |

0.1.0 and 0.1.1 were pre-releases for development branches of #1869 and are
superseded.

## Tests

The CPU test is declared in `extension.json` (`nemotron_transcribe.runner`,
label `cpu`). It links the runner against a fake implementation of the same
C ABI 3 and checks option forwarding, overlapping speaker activity, words and
their speakers, output-budget completion, partial alignment, missing
speakers, timestamps the SDK cannot deliver, silence, invalid audio, refused
GPU evidence, request rejection, recovery and cancellation. It needs the
SDK's headers and runs without a GPU or a model. Build it in a Gufo source tree of the tested commit, inside its test
environment:

```sh
nix develop github:gufo-org/gufo/3b440f2445c2901626220821dc0f0ebb7b6a52c1#checks.x86_64-linux.tests
# then, in that shell, from the Gufo source tree:
for input in $nativeBuildInputs; do   # the environment's XRT, which Gufo's configure looks for
  [ -d "$input/opt/xilinx/xrt" ] && export XILINX_XRT="$input/opt/xilinx/xrt"
done
python3 tools/models/lock.py --check /absolute/path/to/call-diarization-gufo-extension
cmake --preset cpu-test -B build/cd-test \
  -DGUFO_EXTENSION_DIRS=/absolute/path/to/call-diarization-gufo-extension \
  -DGUFO_EXTENSIONS=call_diarization -DCMAKE_PREFIX_PATH=<SDK prefix>
cmake --build build/cd-test --target nemotron_transcribe_runner_test gufo_call_diarization
ctest --test-dir build/cd-test -L cpu -R '^nemotron_transcribe[.]'
```

`-DGUFO_EXTENSIONS=call_diarization` builds only this extension, not Gufo's
official ones.

The CPU test is not a quality measurement: the results above come from real
recordings on the GPU ([docs/QUALITY.md](docs/QUALITY.md)).
[docs/RELEASING.md](docs/RELEASING.md) is the release procedure.

## License and maintainer

MIT (SPDX `MIT AND Apache-2.0`: `patches/nvidia_sdk_details.patch` modifies
NVIDIA's Apache-2.0 NeMo-Speech.cpp; see
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)). Maintained by
[mecattaf](https://github.com/mecattaf). The weights are NVIDIA's, under the
OpenMDW-1.1 licence, and are not part of this repository. This is an
independent project, not affiliated with NVIDIA or AMD. Written with Claude
Code.
