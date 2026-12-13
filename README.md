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

0.1.0, the first release. It needs the timed speaker-attributed ASR results
of [gufo-org/gufo#1869](https://github.com/gufo-org/gufo/pull/1869)
(extension API 0.3.83), which is not merged yet. **Until it merges, no
released Gufo satisfies this extension's `api_version`**; see
[Gufo compatibility](#gufo-compatibility).

The `main` branch carries 0.1.1, not yet released. It follows the review of
gufo-org/gufo#1869, whose head `a7e85e60` is extension API 0.3.96: a request
without `max_tokens` gets the provider's default of 21,624 tokens instead of
Gufo's 256, and the model's speaker-tagged output stays in `raw_model_text`
through the new opt-in. 0.1.1 is built and CPU-tested against that head
only; the results below are 0.1.0's.

Tested on one machine type: AMD Strix Halo (Radeon 8060S, Mesa RADV Vulkan
driver), Linux x86-64.

## Results

Speaker error and word error on public AMI meeting recordings, four speakers
each, with no speaker count given to the model. Each fixture is scored with
one speaker mapping for the whole recording, overlapping speech included.
DER is the diarization error rate at a zero collar and at ±250 ms; cpWER and
tcpWER are the speaker-attributed word error rates (tcpWER also requires each
word within 5 s of the reference time).

| Recording | Length | DER (0 / ±250 ms) | cpWER | tcpWER | Time |
| --- | --- | --- | --- | --- | --- |
| AMI ES2004a, whole | 1,049 s | 21.47% / 13.74% | 11.08% | 13.80% | 78 s |
| AMI IS1009a, 600 s (holdout) | 600 s | 24.62% / 16.40% | 21.51% | 25.00% | 39 s |
| AMI ES2004a, 300 s overlap crop | 300 s | 29.36% / 22.73% | 16.76% | 18.73% | 26 s |

These are the production check: the provider behind an HTTP client and a
demand-loading proxy, NVIDIA's IQ4_NL decoder with its F16 encoder, context
73,728 tokens. Every run verified that the audio encoder and the text decoder
executed on the GPU, with no CPU fallback. Time is the HTTP request; the
overlap crop ran first and includes loading the model on demand.

This release's source, installed into Gufo built from gufo-org/gufo#1869 at
its earlier head `6362adcd`, returned the identical transcript, segments,
words and scores when sent the overlap crop and then the whole recording on
one server, the production check's order. Sent the whole recording as a new
server's first request, it decoded 48 of 2,560 words differently: 11.12%
cpWER and 13.76% tcpWER, with the same speaker segments and DER
([QUALITY.md](docs/QUALITY.md#2-the-release-build)). On the pull request's
current head, `3758017e`, it has been built, installed and CPU-tested but not
run on the GPU. GPU re-qualification on the merged Gufo release has not been
run yet.

[docs/QUALITY.md](docs/QUALITY.md) has the full results, the precision
controls (IQ4_NL against Q8_0 and BF16 decoders), the comparison that chose
this model, and what was not measured.

## Install

Gufo with gufo-org/gufo#1869 is needed first. With Nix, until the pull
request is in a release (Gufo builds from source here, because the branch is
not in Gufo's binary cache):

```sh
nix profile install github:mecattaf/gufo/3758017e71d39a50ad4482646326c917f72013b9#sdk
```

Then build the patched NeMo-Speech.cpp SDK ([Build requirements](#build-requirements))
and install the extension, pointing CMake at the SDK:

```sh
sdk=$(nix build --no-link --print-out-paths \
  github:mecattaf/call-diarization-gufo-extension/v0.1.0#nemo-speech-cpp)
CMAKE_PREFIX_PATH=$sdk gufo extension install \
  https://github.com/mecattaf/call-diarization-gufo-extension@v0.1.0
gufo model install nemotron-3.5-transcribe
```

`gufo model install` fetches NVIDIA's IQ4_NL decoder and F16 encoder (about
22 GB) at the revision and SHA-256 values in `models.lock.json`.

The flake also builds the pinned Gufo with this extension already installed
as a module, using Gufo's own `gufo extension install`:

```sh
nix build github:mecattaf/call-diarization-gufo-extension/v0.1.0
./result/bin/gufo serve asr --model <model directory> --context 73728
```

Without Nix, build Gufo from the pull request's branch with Gufo's
[build guide](https://github.com/gufo-org/gufo/blob/main/docs/install.md),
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
  record it; pass its prefix in `CMAKE_PREFIX_PATH`. Gufo's manifest
  `packages` field resolves only pkg-config modules, so `extension.json` does
  not list it.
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
identical to the Nix SDK's ([release-build.json](docs/artifacts/release-build.json)).

## Use

```sh
gufo serve --port 8080 asr --model nemotron-3.5-transcribe --context 73728
```

After `gufo model install`, the model ID resolves to the installed files.
`--model` also takes the model directory or the IQ4_NL decoder file, which is
how the runs in [QUALITY.md](docs/QUALITY.md) were made; the decoder names its
encoder, which must sit beside it (`--mmproj` overrides it). The context of
73,728 tokens is NeMo-Speech.cpp's default for an hour of audio. Send a
finished recording to Gufo's OpenAI-style endpoint (here a 10-minute call):

```sh
curl http://127.0.0.1:8080/v1/audio/transcriptions \
  -F file=@call.wav -F model=nemotron-3.5-transcribe \
  -F response_format=verbose_json -F language=en -F temperature=0 \
  -F max_tokens=3624 \
  -F prompt="English-language business call. Preserve personal names, organization names, acronyms, and technical vocabulary exactly as spoken."
```

The `verbose_json` response has:

- `text` and `raw_model_text` (the model's own output with its `<spk:N>`
  tags);
- `segments`: speaker activity from the speaker encoder, each with `start`,
  `end` and `speaker` (and, from 0.1.1's Gufo, an `id`), overlapping when
  people talk at once
  (`segment_timestamp_source` is `native`);
- `words`: each word with `start`, `end` and `speaker`, from forced
  alignment (`word_timestamp_source` is `forced_alignment`);
- `alignment_status`, and `incomplete` when the output budget ran out or
  words could not be aligned;
- `inference_provenance`: the encoder and decoder backend and device, and
  whether their GPU execution was verified.

A word or segment without a speaker has none; the extension does not guess.
`--nemotron-speaker-segments callhome` (the default) applies NeMo's CallHome
smoothing (onset/offset thresholds, minimum durations, padding) to the
speaker encoder's 10 ms activity; `native` keeps the encoder's plain
0.5-threshold intervals. Words and their speakers are the same in both.

`max_tokens` is a hard bound on the decode, at most 65,536. The client used
for the results above asks for `6 × seconds + 24`. From 0.1.1, a request
without `max_tokens` gets 21,624, that rule for an hour; 0.1.0 gets Gufo's
256. Without `prompt`, the
provider uses NeMo-Speech.cpp's default instruction; with one, it asks for a
speaker-tagged transcript and appends the prompt as context terms. A
`language` is passed to the model.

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

The `api_version` in `extension.json` is a floor only: the 0.3 minor must
match the host's, and later 0.3 revisions only add promised API. 0.1.0 says
`>= 0.3.83`; 0.1.1 says `>= 0.3.96`, the revision of gufo-org/gufo#1869 rebased
on gufo-org/gufo main for its review (it adds `DefaultNewTokens()` and
`report_raw_model_text`, which 0.1.1 uses). That pull request adds the typed
timed-speaker ASR results this extension returns (speakers, segment and word
times, `incomplete`, inference provenance). **That pull request is not
merged; until it is, no released Gufo satisfies this floor.** The extension
API number is counted from upstream change records, so the merged number may
differ. Once it merges, a patch release (0.1.1) sets the floor to the merged
revision's API and pins that Gufo in `flake.nix`, before the extension's
registry entry leaves draft ([RELEASING.md](docs/RELEASING.md)).

It includes only promised headers (`<gufo/ext/asr.hpp>`, `audio.hpp`,
`gguf_reader.hpp`, `registry.hpp` and its generated constants) and links only
`gufo_ext_runtime`, `gufo_ext_core`, `Threads::Threads` and
`NeMoSpeech::ASR`. No experimental header is used.

Known to build:

| Gufo | Commit | API | Date |
| --- | --- | --- | --- |
| gufo-org/gufo#1869 (unreleased, review round) | `a7e85e603667b155819ff6c391d9f351961111e3` | 0.3.96 | 2026-12-13: 0.1.1 built in Gufo's source tree (`cpu-test`), CPU test passed; not installed with `gufo extension install`, not run on the GPU |
| gufo-org/gufo#1869 (unreleased) | `3758017e71d39a50ad4482646326c917f72013b9` | 0.3.83 | 2026-12-10: built with Nix (`#sdk`), installed with `gufo extension install`, CPU test passed; not run on the GPU |
| gufo-org/gufo#1869 (unreleased, earlier head) | `6362adcd758635978afb0c5e600fdab2ec37064e` | 0.3.83 | 2026-12-10: built with Nix (`#sdk`), installed, CPU test passed, served on the GPU ([QUALITY.md](docs/QUALITY.md#2-the-release-build)) |

`3758017e` differs from `6362adcd` only in Gufo's `CMakeLists.txt`, where
two of the pull request's own tests are now also built on Windows.

## Tests

The CPU test is declared in `extension.json` (`nemotron_transcribe.runner`,
label `cpu`). It links the runner against a fake implementation of the same
C ABI 3 and checks option forwarding, overlapping speaker activity, words and
their speakers, output-budget completion, partial alignment, missing
speakers, invalid audio and bounds, refused GPU evidence and cancellation. It
needs the SDK's headers, not a GPU or a model. Build it in a Gufo source tree
of the tested commit, inside its test environment. These are the commands
that ran for this release ([release-build.json](docs/artifacts/release-build.json)):

```sh
nix develop github:mecattaf/gufo/3758017e71d39a50ad4482646326c917f72013b9#checks.x86_64-linux.tests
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
