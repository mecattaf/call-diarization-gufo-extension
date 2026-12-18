# Third-party notices

The extension's own code (`src/`, `tests/`, `extension.cmake`, `nix/`,
`flake.nix`) is MIT; see [LICENSE](LICENSE).

## NVIDIA NeMo-Speech.cpp (Apache-2.0)

The module links the installed C SDK of NVIDIA NeMo-Speech.cpp 0.3.1 at
`abb0523d8c9cd47737ebf0f6cbe389e5537ff0f8`. The SDK is a separately built
native dependency; none of its code is compiled into the module.

`patches/nvidia_sdk_details.patch` modifies that NeMo-Speech.cpp revision. It
adds C ABI 3 entry points that expose the SDK's existing native evidence
(speaker activity, aligned words, encoder and decoder device verification)
and cancellation. It preserves SALM request errors as a distinct C status
and checks language hints for tokenizer control tokens. It also clears the idle decoder and its prompt cache
between admissions for strict single-sequence inference without batching
or drafting. It is applied when the SDK is built (README "Build
requirements"; `nix/nemo-speech-cpp.nix`); the files it changes are the
targets of its diff. NVIDIA's licence and NOTICE are retained in
[LICENSE.nemo_speech_cpp](LICENSE.nemo_speech_cpp) and
[NOTICE.nemo_speech_cpp](NOTICE.nemo_speech_cpp).

The SDK build uses NeMo-Speech.cpp's pinned llama.cpp submodule,
`bd4f514db14d87fded667787a7a963bfbaa98e89`, which is MIT licensed. The built
SDK carries its own licence files.

## Gufo (MIT)

The module uses only Gufo's public extension SDK (`<gufo/ext/...>`,
`gufo_ext_*`). No Gufo source is copied.

## Model weights (not included)

NVIDIA Nemotron 3.5 Transcribe 30B-A4B GGUF weights are distributed by NVIDIA
under the OpenMDW-1.1 licence
(`nvidia/NVIDIA-Nemotron-3.5-Transcribe-30B-A4B-GGUF` at
`6a0b4021f8a4d09d2cbc48ef27193564b0c21510`). They are not part of this
repository, and the build downloads nothing. `gufo model install
nemotron-3.5-transcribe` fetches the files pinned in `models.lock.json`,
including NVIDIA's `LICENSE` and model card.

The speaker-attributed instruction in `src/runner.cpp` follows the SALM
prompt contract documented by NeMo-Speech.cpp.
