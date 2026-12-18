#include "fake_sdk.hpp"
#include "../src/runner.hpp"

#include <cstdlib>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
template<class Result>
bool RequestFlagMatches(const Result& result, bool expected) {
  if constexpr (requires { result.invalid_request; })
    return result.invalid_request == expected;
  return true;  // Legacy hosts have no request flag.
}

void Require(bool condition, const char* message) {
  if (!condition) throw std::runtime_error(message);
}
}
int main() {
  try {
    using namespace gufo::models::nemotron_transcribe;
    namespace ext = gufo::ext;
    gufo::ext::AsrRunnerOptions opts;
    opts.model_root = "/fake/model.gguf";
    opts.maximum_context_tokens = 32768;
    std::string error;
    if (const char* model = std::getenv("NEMOTRON_TRANSCRIBE_MODEL")) {
      Require(Probe(model), "qualified decoder metadata was not recognized");
      Require(Resolve(model, &error), "qualified decoder/encoder pair did not resolve");
    }
    fake_sdk::state.abi_version = 2;
    const int defaults_before = fake_sdk::state.default_factory_calls;
    Require(CreateRunner(opts, &error) == nullptr &&
            fake_sdk::state.default_factory_calls == defaults_before,
            "incompatible ABI entered a by-value default factory");
    fake_sdk::state.abi_version = 3;
    opts.provider_options[std::string(kSpeakerSegmentsOption)] = std::string("unknown");
    Require(CreateRunner(opts, &error) == nullptr &&
            fake_sdk::state.default_factory_calls == defaults_before,
            "invalid segment mode entered native model creation");
    opts.provider_options[std::string(kSpeakerSegmentsOption)] = std::int64_t(1);
    Require(CreateRunner(opts, &error) == nullptr,
            "mistyped segment mode entered native model creation");
    opts.provider_options.clear();
    auto runner = CreateRunner(opts, &error);
    Require(runner != nullptr, "fake runner creation failed");
    Require(fake_sdk::state.context == 32768 && fake_sdk::state.strict,
            "native context/strict GPU/speculation settings not forwarded");
    Require(runner->ModelId() == "nemotron-3.5-transcribe", "wrong model ID");
    Require(runner->BackendName() == "nemo-sdk-vulkan" && runner->MaximumNewTokens() == 65536 &&
            runner->DefaultNewTokens() == 21624 && runner->MaximumAudioSeconds() == 3600,
            "provider capability mislabeled");
    std::vector<float> audio(16000, .1f);
    gufo::ext::TranscriptionRequest request;
    request.pcm16k = audio;
    request.max_new_tokens = 8192;
    request.language = "en";
    request.context = "specific name";
    std::vector<std::string> progress;
    request.on_text = [&](auto text) { progress.emplace_back(text); return true; };
    gufo::ext::TranscriptionResult result;
    Require(runner->Transcribe(request, {}, &result, &error), "complete result rejected");
    Require(fake_sdk::state.output_cap == 8192 && fake_sdk::state.language == "en" &&
            fake_sdk::state.instructions.find("specific name") != std::string::npos,
            "native token/language/context contract lost");
    Require(progress == std::vector<std::string>({"", "one", "one two"}),
            "native speaker-tag prefixes leaked into committed transcript progress");
    Require(result.segments.size() == 2 && result.segments[0].end > result.segments[1].start,
            "native activity overlap was lost");
    Require(result.segments[0].end == .65 && result.segments[1].end == 1 &&
            fake_sdk::state.postprocess_calls == 2,
            "default CallHome was not native, or native padding exceeded the audio");
    Require(result.words.size() == 3 && result.words[0].end > result.words[1].start,
            "native word overlap was lost");
    Require(result.segments[0].speaker == "slot:0" && result.words[0].speaker == "slot:0" &&
            !result.words[2].speaker, "speaker slots or unknown identity changed");
    Require(result.segment_timestamp_source == gufo::ext::TranscriptionTimestampSource::kNative &&
            result.word_timestamp_source == gufo::ext::TranscriptionTimestampSource::kForcedAlignment,
            "timestamp provenance mislabeled");
    Require(result.inference_provenance && result.inference_provenance->audio_encoder.execution_verified &&
            !result.inference_provenance->text_decoder.cpu_fallback, "verified provenance absent");
    Require(!result.incomplete && result.text == "one two three", "complete transcript lost");
    Require(result.report_raw_model_text && !result.decoded.empty(),
            "speaker-tagged model output not reported as raw_model_text");
    Require(result.generated_token_count == 7 && result.generated_ids.empty(),
            "native completion count lost or token IDs fabricated");
    const auto processed = result;
    opts.provider_options[std::string(kSpeakerSegmentsOption)] = std::string("native");
    auto native_runner = CreateRunner(opts, &error);
    const auto posterior_calls_before_native = fake_sdk::state.activity_calls;
    const auto postprocess_calls_before_native = fake_sdk::state.postprocess_calls;
    Require(native_runner && native_runner->Transcribe(request, {}, &result, &error) &&
            result.segments[0].end == .5 && result.segments[1].end == .7 &&
            fake_sdk::state.activity_calls == posterior_calls_before_native &&
            fake_sdk::state.postprocess_calls == postprocess_calls_before_native,
            "explicit native mode changed original intervals or entered postprocessing");
    Require(result.text == processed.text && result.decoded == processed.decoded &&
            result.generated_token_count == processed.generated_token_count &&
            result.words.size() == processed.words.size(),
            "activity mode changed lexical text, raw decoder evidence or token count");
    for (std::size_t i = 0; i < result.words.size(); ++i)
      Require(result.words[i].start == processed.words[i].start &&
              result.words[i].end == processed.words[i].end &&
              result.words[i].text == processed.words[i].text &&
              result.words[i].speaker == processed.words[i].speaker,
              "activity postprocessing changed native word streams");
    opts.provider_options[std::string(kSpeakerSegmentsOption)] = std::string("callhome");
    Require(CreateRunner(opts, &error) != nullptr, "explicit CallHome mode rejected");

    // Timestamps the SDK cannot deliver cost every time, never the transcript,
    // and the result says so; native activity never replaces them silently.
    auto untimed = [&](ext::AsrRunner& runner, const char* message) {
      Require(runner.Transcribe(request, {}, &result, &error) && result.incomplete &&
              result.segments.empty() && result.words.empty() &&
              !result.segment_timestamp_source && !result.word_timestamp_source &&
              result.timestamp_failure_reason &&
              result.timestamp_failure_reason->starts_with("timestamps dropped: ") &&
              result.text == processed.text && result.decoded == processed.decoded &&
              result.inference_provenance, message);
    };
    auto lose = [&](bool& flag) {
      flag = true;
      untimed(*runner, "failed postprocessing lost the transcript or kept its times");
      flag = false;
    };
    lose(fake_sdk::state.probabilities_fail);
    lose(fake_sdk::state.invalid_probability);
    lose(fake_sdk::state.postprocess_fail);
    lose(fake_sdk::state.postprocess_invalid_bounds);
    lose(fake_sdk::state.postprocess_invalid_slot);
    lose(fake_sdk::state.postprocess_oversize);
    lose(fake_sdk::state.postprocess_grow);
    fake_sdk::state.posterior_frames = std::numeric_limits<std::int64_t>::max();
    untimed(*runner, "unbounded posterior allocated");
    fake_sdk::state.posterior_frames = 100;
    fake_sdk::state.posterior_speakers = 9;
    untimed(*runner, "invalid posterior speaker capacity accepted");
    fake_sdk::state.posterior_speakers = 8;
    fake_sdk::state.posterior_period = std::numeric_limits<double>::quiet_NaN();
    untimed(*runner, "nonfinite posterior cadence accepted");
    fake_sdk::state.posterior_period = .01;
    fake_sdk::state.posterior_frames = 0;
    untimed(*runner, "missing probabilities replaced existing activity");
    fake_sdk::state.posterior_frames = 100;
    fake_sdk::state.nonfinite_bounds = true;
    untimed(*native_runner, "nonfinite native activity reported or fatal");
    fake_sdk::state.nonfinite_bounds = false;
    Require(runner->Transcribe(request, {}, &result, &error) && !result.incomplete &&
            !result.timestamp_failure_reason && result.segments.size() == 2,
            "a timestamp failure outlived its request");
    fake_sdk::state.no_activity = true;
    Require(runner->Transcribe(request, {}, &result, &error) && result.incomplete &&
            result.segments.empty() && result.words.size() == 3 && result.text == processed.text &&
            result.decoded == processed.decoded && result.timestamp_failure_reason,
            "unavailable activity concealed partial status or discarded full lexical evidence");
    fake_sdk::state.no_activity = false;
    fake_sdk::state.generation_complete = false;
    fake_sdk::state.unaligned_words = 2;
    Require(runner->Transcribe(request, {}, &result, &error) && result.incomplete &&
            result.alignment_status == "partial" && result.unaligned_words == 2,
            "partial alignment or output-budget exhaustion hidden");
    fake_sdk::state.generation_complete = true;
    fake_sdk::state.unaligned_words = 0;
    // A native request rejection must be distinguishable from SDK failures
    // even when the SDK returns exactly the same diagnostic text for both.
    fake_sdk::state.status = NEMO_SPEECH_ASR_ERROR_INVALID_REQUEST;
    Require(!runner->Transcribe(request, {}, &result, &error) &&
            RequestFlagMatches(result, true) && !result.invalid_audio &&
            error == "NeMo Speech SDK: fake failure", "native request error lost");
    for (auto status : {NEMO_SPEECH_ASR_ERROR_INVALID_ARGUMENT, NEMO_SPEECH_ASR_ERROR_RUNTIME,
                        NEMO_SPEECH_ASR_ERROR_OUT_OF_MEMORY, NEMO_SPEECH_ASR_ERROR_RESOURCE_EXHAUSTED,
                        NEMO_SPEECH_ASR_ERROR_UNAVAILABLE, NEMO_SPEECH_ASR_ERROR_CANCELLED}) {
      fake_sdk::state.status = status;
      Require(!runner->Transcribe(request, {}, &result, &error) &&
              RequestFlagMatches(result, false) && !result.invalid_audio,
              "native service failure mislabeled as client input");
    }
    fake_sdk::state.status = NEMO_SPEECH_ASR_OK;
    const auto calls_before_text = fake_sdk::state.calls;
    for (bool language : {false, true}) {
      auto bad = request;
      (language ? *bad.language : bad.context) += std::string("\0ignored", 8);
      Require(!runner->Transcribe(bad, {}, &result, &error) && RequestFlagMatches(result, true) &&
              !result.invalid_audio && fake_sdk::state.calls == calls_before_text,
              "NUL in a request field reached the SDK");
    }
    Require(runner->Transcribe(request, {}, &result, &error) && RequestFlagMatches(result, false) &&
            result.text == "one two three", "rejection leaked into a later request");
    fake_sdk::state.verified = false;
    Require(!runner->Transcribe(request, {}, &result, &error) && !result.inference_provenance,
            "unverified GPU execution accepted");
    fake_sdk::state.no_prompt = true;
    Require(!runner->Transcribe(request, {}, &result, &error) && error.find("could not be verified") != std::string::npos,
            "text without GPU evidence accepted as silence");
    fake_sdk::state.no_prompt = false;
    fake_sdk::state.verified = true;
    fake_sdk::state.silent = true;
    Require(runner->Transcribe(request, {}, &result, &error) && result.text.empty() &&
            result.segments.empty() && result.words.empty() && !result.incomplete &&
            !result.inference_provenance,
            "silence refused, or reported as executed on a device");
    fake_sdk::state.silent = false;
    const int before = fake_sdk::state.calls;
    Require(!runner->Transcribe(request, [] { return true; }, &result, &error) &&
            fake_sdk::state.calls == before, "pre-cancelled call entered native inference");
    request.on_text = [](auto) { return false; };
    Require(!runner->Transcribe(request, {}, &result, &error) && error.find("cancelled") != std::string::npos,
            "callback cancellation swallowed");
    request.on_text = [](auto) -> bool { throw std::runtime_error("consumer disconnected"); };
    Require(!runner->Transcribe(request, {}, &result, &error) && error.find("cancelled") != std::string::npos,
            "consumer exception crossed the C callback boundary");
    request.max_new_tokens = 65537;
    const int calls_before_limit = fake_sdk::state.calls;
    Require(!runner->Transcribe(request, {}, &result, &error) && fake_sdk::state.calls == calls_before_limit &&
            RequestFlagMatches(result, true) && !result.invalid_audio,
            "unsupported output cap entered inference");
    request.max_new_tokens = 8192;
    audio[0] = std::numeric_limits<float>::quiet_NaN();
    Require(!runner->Transcribe(request, {}, &result, &error) && result.invalid_audio &&
            RequestFlagMatches(result, false), "nonfinite PCM accepted");
    std::cout << "native SDK contract: overlap, provenance, limits, partial results and cancellation passed\n";
    return EXIT_SUCCESS;
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return EXIT_FAILURE;
  }
}
