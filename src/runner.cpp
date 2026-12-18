#include "runner.hpp"

#include <gufo/ext/audio.hpp>
#include <gufo/ext/gguf_reader.hpp>
#include <nemo_speech/asr.h>
#include <nemo_speech/diar.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <limits>
#include <stdexcept>
#include <utility>

namespace gufo::models::nemotron_transcribe {
namespace {
using Clock = std::chrono::steady_clock;
constexpr std::string_view kDecoder =
    "NVIDIA-Nemotron-3.5-Transcribe-30B-A4B-IQ4_NL.gguf";
constexpr std::string_view kSource =
    "nemo-speech.cpp:abb0523d8c9cd47737ebf0f6cbe389e5537ff0f8:strict-scheduled-ops-v1";

bool Fail(std::string* error, std::string message) {
  if (error != nullptr)
    *error = std::move(message);
  return false;
}

// Older Gufo SDKs only distinguish invalid audio. Leave that flag alone.
template<class Result>
bool RejectRequest(Result* result, std::string* error, std::string message) {
  if constexpr (requires { result->invalid_request = true; })
    result->invalid_request = true;
  return Fail(error, std::move(message));
}

std::filesystem::path DecoderPath(std::string_view root) {
  std::filesystem::path path(root);
  std::error_code ec;
  if (std::filesystem::is_directory(path, ec))
    path /= kDecoder;
  return path;
}

double Since(Clock::time_point start) {
  return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

std::string Text(const char* value) { return value == nullptr ? "" : value; }

bool IsVulkan(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return value.starts_with("vulkan");
}

struct CallState {
  const ext::TranscriptionRequest& request;
  const ext::CancellationCheck& cancelled;
  std::string cumulative;
  std::atomic<bool> stopped{false};
  // The SDK streams native speaker tags; Gufo's public progress stream is
  // plain transcript text. Hold a tag prefix until its final character so
  // committed SSE text never needs to be retracted. Final raw text is kept
  // separately in TranscriptionResult::decoded.
  std::string VisibleText() const {
    constexpr std::string_view open = "<spk:";
    std::string visible;
    for (std::size_t i = 0; i < cumulative.size();) {
      if (cumulative[i] == '<') {
        std::size_t prefix = 0;
        while (prefix < open.size() && i + prefix < cumulative.size() &&
               std::tolower(static_cast<unsigned char>(cumulative[i + prefix])) == open[prefix])
          ++prefix;
        if (i + prefix == cumulative.size() && prefix != 0)
          break;
        if (prefix == open.size()) {
          std::size_t end = i + prefix;
          while (end < cumulative.size() && cumulative[end] >= '0' && cumulative[end] <= '9')
            ++end;
          if (end == cumulative.size())
            break;
          if (end > i + prefix && cumulative[end] == '>') {
            i = end + 1;
            while (i < cumulative.size() && cumulative[i] == ' ')
              ++i;
            continue;
          }
        }
      }
      visible += cumulative[i++];
    }
    while (!visible.empty() && visible.back() == ' ')
      visible.pop_back();
    return visible;
  }
  static bool Cancel(void* data) noexcept {
    auto& state = *static_cast<CallState*>(data);
    try {
      return state.stopped.load() || (state.cancelled && state.cancelled());
    } catch (...) {
      state.stopped.store(true);
      return true;
    }
  }
  static bool OnText(void* data, const char* text, std::size_t length) noexcept {
    auto& state = *static_cast<CallState*>(data);
    try {
      if (Cancel(data))
        return false;
      state.cumulative.append(text, length);
      if (state.request.on_text && !state.request.on_text(state.VisibleText())) {
        state.stopped.store(true);
        return false;
      }
      return true;
    } catch (...) {
      state.stopped.store(true);
      return false;
    }
  }
};

struct DestroyRecognizer {
  void operator()(nemo_speech_asr_recognizer* value) const { nemo_speech_asr_destroy(value); }
};
struct DestroyResult {
  void operator()(nemo_speech_asr_result* value) const { nemo_speech_asr_result_destroy(value); }
};

class Runner final : public ext::AsrRunner {
public:
  explicit Runner(nemo_speech_asr_recognizer* recognizer, bool callhome)
      : recognizer_(recognizer), callhome_(callhome) {}
  std::string ModelId() const override { return "nemotron-3.5-transcribe"; }
  std::string BackendName() const override { return "nemo-sdk-vulkan"; }
  // NeMo-Speech.cpp caps every decode at 6 tokens per second of audio plus 24,
  // and refuses audio whose prompt and budget exceed the context. A request
  // without max_tokens gets that cap for the longest accepted recording,
  // 6 x 3600 + 24, so the SDK's own budget applies at any context size.
  std::size_t DefaultNewTokens() const override { return 21624; }
  std::size_t MaximumNewTokens() const override { return 65536; }
  std::uint64_t MaximumAudioSeconds() const override { return 3600; }

  bool Transcribe(const ext::TranscriptionRequest& request,
                  const ext::CancellationCheck& cancelled,
                  ext::TranscriptionResult* result, std::string* error) override {
    if (result == nullptr)
      return Fail(error, "transcription result must not be null");
    *result = {};
    const auto started = Clock::now();
    struct FinishTiming {
      ext::TranscriptionResult& result;
      Clock::time_point started;
      ~FinishTiming() { result.timings.total_ms = Since(started); }
    } finish{*result, started};
    try {
      CallState state{request, cancelled, {}, false};
      if (CallState::Cancel(&state))
        return Fail(error, "transcription cancelled");
      if (request.wav.empty() == request.pcm16k.empty())
        return RejectRequest(result, error, "Nemotron Transcribe needs exactly one audio source");
      if (request.max_new_tokens == 0 || request.max_new_tokens > MaximumNewTokens())
        return RejectRequest(result, error, "max_new_tokens must be in [1, 65536]");
      // The C SDK reads both fields as NUL-terminated strings. Do not silently
      // truncate client input before the native tokenizer validates it.
      if (request.context.find('\0') != std::string::npos ||
          (request.language && request.language->find('\0') != std::string::npos))
        return RejectRequest(result, error, "prompt and language cannot contain NUL bytes");

      const auto decode_started = Clock::now();
      std::vector<float> samples;
      std::uint32_t rate = 16000;
      if (!request.wav.empty()) {
        core::AudioLimits limits;
        limits.formats = core::AudioFormats::kAll;
        limits.max_seconds = MaximumAudioSeconds();
        limits.downmix_mono = true;
        try {
          auto decoded = core::DecodeAudio(request.wav, limits,
                                           [&] { return CallState::Cancel(&state); });
          rate = decoded.sample_rate;
          samples = std::move(decoded.samples);
        } catch (const core::AudioError& failure) {
          result->invalid_audio = failure.status() != core::AudioStatus::kStopped;
          throw;
        }
      } else {
        samples.assign(request.pcm16k.begin(), request.pcm16k.end());
      }
      if (samples.empty() || !std::all_of(samples.begin(), samples.end(),
                                         [](float sample) { return std::isfinite(sample); })) {
        result->invalid_audio = true;
        return Fail(error, "audio must contain finite samples");
      }
      if (rate != 16000)
        samples = core::Resample(samples, rate, 16000);
      if (samples.size() > MaximumAudioSeconds() * 16000) {
        result->invalid_audio = true;
        return Fail(error, "Nemotron Transcribe accepts at most one hour of audio");
      }
      result->sample_rate = 16000;
      result->audio_samples = samples.size();
      result->timings.decode_audio_ms = Since(decode_started);
      if (CallState::Cancel(&state))
        return Fail(error, "transcription cancelled");

      auto options = nemo_speech_asr_recognition_options_default();
      options.enable_word_time_offsets = true;
      options.enable_speaker_diarization = true;
      options.language_code = request.language ? request.language->c_str() : nullptr;
      options.max_output_tokens = request.max_new_tokens;
      options.is_cancelled = &CallState::Cancel;
      options.cancel_user_data = &state;
      options.on_text = &CallState::OnText;
      options.text_user_data = &state;
      std::string instruction;
      if (!request.context.empty()) {
        instruction =
            "Transcribe this audio. Include all spoken words and verbal fillers. Write numbers "
            "as spoken. Use no punctuation and no capitalization. Start every speaker turn "
            "with a speaker tag such as <spk:0>, <spk:1>, <spk:2>, etc.; assign one stable "
            "tag per speaker and keep speaker identities consistent. Output only the "
            "speaker-tagged transcript.";
        if (request.language)
          instruction += " Language code: " + *request.language + ".";
        instruction += " Context terms: " + request.context;
        options.instructions = instruction.c_str();
      }
      nemo_speech_asr_result* raw = nullptr;
      const auto status = nemo_speech_asr_recognize_f32(
          recognizer_.get(), &options, samples.data(), samples.size(), 16000, &raw);
      std::unique_ptr<nemo_speech_asr_result, DestroyResult> owned(raw);
      if (status == NEMO_SPEECH_ASR_ERROR_CANCELLED || CallState::Cancel(&state))
        return Fail(error, "transcription cancelled");
      if (status != NEMO_SPEECH_ASR_OK) {
        auto message = "NeMo Speech SDK: " + Text(nemo_speech_asr_last_error());
        // INVALID_ARGUMENT also covers model configuration errors (e.g. a
        // missing CTC head). Only the explicit SALM request status is safe.
        if (status == NEMO_SPEECH_ASR_ERROR_INVALID_REQUEST)
          return RejectRequest(result, error, std::move(message));
        return Fail(error, std::move(message));
      }
      if (!nemo_speech_asr_result_has_salm(raw))
        return Fail(error, "NeMo Speech SDK did not return native SALM details");

      // Near-digital silence runs neither model: every decode has a prompt. The
      // transcript is empty, and there is no execution to verify or report.
      const bool decoded = nemo_speech_asr_result_salm_prompt_tokens(raw) != 0 ||
                           !Text(nemo_speech_asr_result_transcript(raw, 0)).empty();
      const auto encoder_backend = Text(nemo_speech_asr_result_salm_encoder_backend(raw));
      const auto decoder_backend = Text(nemo_speech_asr_result_salm_decoder_backend(raw));
      const auto encoder_device = Text(nemo_speech_asr_result_salm_encoder_device(raw));
      const auto decoder_device = Text(nemo_speech_asr_result_salm_decoder_device(raw));
      if (decoded &&
          (!nemo_speech_asr_result_salm_encoder_gpu_verified(raw) ||
           !nemo_speech_asr_result_salm_decoder_gpu_verified(raw) ||
           !IsVulkan(encoder_backend) || !IsVulkan(decoder_backend) ||
           encoder_device.empty() || decoder_device.empty()))
        return Fail(error, "native encoder and decoder Vulkan execution could not be verified");

      if (decoded)
        result->inference_provenance = ext::TranscriptionInferenceProvenance{
            .source = std::string(kSource),
            .audio_encoder = {.backend = "vulkan", .device_type = "gpu", .device_name = encoder_device,
                              .execution_verified = true, .cpu_fallback = false},
            .text_decoder = {.backend = "vulkan", .device_type = "gpu", .device_name = decoder_device,
                             .execution_verified = true, .cpu_fallback = false}};
      result->text = Text(nemo_speech_asr_result_transcript(raw, 0));
      result->decoded = Text(nemo_speech_asr_result_salm_text(raw));
      // The speaker-tagged model output is documented as raw_model_text.
      result->report_raw_model_text = true;
      result->language = Text(nemo_speech_asr_result_language_code(raw, 0, 0));
      if (result->language.empty())
        result->language = request.language.value_or("und");
      result->audio_tokens = static_cast<std::size_t>(std::max(0, nemo_speech_asr_result_salm_audio_tokens(raw)));
      result->prompt_tokens = static_cast<std::size_t>(std::max(0, nemo_speech_asr_result_salm_prompt_tokens(raw)));
      result->generated_token_count =
          static_cast<std::size_t>(std::max(0, nemo_speech_asr_result_salm_completion_tokens(raw)));
      result->chunks = 1;
      result->incomplete = !nemo_speech_asr_result_salm_generation_complete(raw);
      result->unaligned_words = static_cast<std::size_t>(std::max(0, nemo_speech_asr_result_salm_unaligned_words(raw)));
      const auto alignment = Text(nemo_speech_asr_result_salm_alignment_status(raw));
      if (!alignment.empty())
        result->alignment_status = result->unaligned_words ? "partial" : alignment;
      const auto failure = Text(nemo_speech_asr_result_salm_failure_reason(raw));
      if (!failure.empty())
        result->timestamp_failure_reason = failure;
      if (result->unaligned_words || (!result->text.empty() && alignment != "aligned"))
        result->incomplete = true;
      // Gufo clamps a bound just outside the audio and drops the times of a
      // result with any other bad bound, keeping the text. The same holds for
      // timestamps the SDK cannot deliver: they never cost the transcript.
      std::string lost;
      for (std::size_t i = 0; lost.empty() && i < nemo_speech_asr_result_salm_segment_count(raw); ++i) {
        nemo_speech_asr_salm_segment segment{};
        segment.size = sizeof(segment);
        if (!nemo_speech_asr_result_salm_segment_at(raw, i, &segment) ||
            !std::isfinite(segment.start) || !std::isfinite(segment.end))
          lost = "native SDK returned unreadable speaker activity";
        else
          result->segments.push_back({segment.start, segment.end, {},
                                      segment.speaker_slot < 0 ? std::nullopt
                                        : std::optional("slot:" + std::to_string(segment.speaker_slot))});
      }
      for (std::size_t i = 0; lost.empty() && i < nemo_speech_asr_result_salm_word_count(raw); ++i) {
        nemo_speech_asr_salm_word word{};
        word.size = sizeof(word);
        if (!nemo_speech_asr_result_salm_word_at(raw, i, &word) ||
            !std::isfinite(word.start) || !std::isfinite(word.end))
          lost = "native SDK returned unreadable aligned words";
        else
          result->words.push_back({word.start, word.end, Text(word.text),
                                   word.speaker_slot < 0 ? std::nullopt
                                     : std::optional("slot:" + std::to_string(word.speaker_slot))});
      }
      if (lost.empty() && callhome_)
        lost = PostprocessActivity(raw, static_cast<double>(samples.size()) / 16000, result);
      if (!lost.empty()) {
        result->segments.clear();
        result->words.clear();
        result->incomplete = true;
        result->timestamp_failure_reason =
            "timestamps dropped: " + lost + (failure.empty() ? "" : "; " + failure);
      }
      if (CallState::Cancel(&state))
        return Fail(error, "transcription cancelled");
      std::stable_sort(result->words.begin(), result->words.end(), [](const auto& a, const auto& b) {
        return a.start < b.start;
      });
      if (!result->segments.empty())
        result->segment_timestamp_source = ext::TranscriptionTimestampSource::kNative;
      if (!result->words.empty())
        result->word_timestamp_source = ext::TranscriptionTimestampSource::kForcedAlignment;
      return true;
    } catch (const std::exception& failure) {
      return Fail(error, failure.what());
    }
  }

private:
  // Replaces the SDK's 0.5-threshold segments with NeMo's CallHome smoothing.
  // Returns why it could not, or an empty string.
  static std::string PostprocessActivity(const nemo_speech_asr_result* raw, double duration,
                                         ext::TranscriptionResult* result) {
    const auto frames = nemo_speech_asr_result_salm_activity_frames(raw);
    const auto speakers = nemo_speech_asr_result_salm_activity_speakers(raw);
    const auto period = nemo_speech_asr_result_salm_activity_frame_seconds(raw);
    if (frames == 0 && result->segments.empty()) {
      // An unavailable timestamp head must keep its full lexical evidence and
      // partial status. There is no activity to reconstruct or postprocess.
      if (!result->text.empty()) {
        result->incomplete = true;
        if (!result->timestamp_failure_reason)
          result->timestamp_failure_reason = "native speaker activity probabilities unavailable";
      }
      return {};
    }
    if (frames <= 0 || speakers < 1 || speakers > 8 || !std::isfinite(period) ||
        std::abs(period - 0.01) > 1e-8 ||
        std::abs(static_cast<double>(frames) * period - duration) > 0.02)
      return "native SDK returned invalid speaker activity probability geometry";
    // At most one hour of 10 ms / eight-slot evidence; validate before any
    // multiplication/allocation, including malformed SDK results.
    const auto max_frames = static_cast<std::int64_t>(std::ceil(duration / 0.01)) + 2;
    if (frames > max_frames)
      return "native speaker activity probability buffer exceeds input duration";
    const auto values = static_cast<std::size_t>(frames) * static_cast<std::size_t>(speakers);
    std::vector<float> probabilities(values);
    if (nemo_speech_asr_result_salm_activity_probs(raw, probabilities.data(), values) != NEMO_SPEECH_ASR_OK)
      return "NeMo Speech SDK activity probabilities: " + Text(nemo_speech_asr_last_error());
    if (!std::all_of(probabilities.begin(), probabilities.end(), [](float value) {
          return std::isfinite(value) && value >= 0 && value <= 1;
        }))
      return "native speaker activity probabilities must be finite values in [0,1]";
    std::size_t count = 0;
    if (nemo_speech_diar_postprocess_f32(probabilities.data(), values, frames, speakers, period,
                                       nullptr, nullptr, 0, &count) != NEMO_SPEECH_ASR_OK)
      return "NeMo Speech SDK speaker postprocessing: " + Text(nemo_speech_asr_last_error());
    if (count > values)
      return "native speaker postprocessor returned an invalid segment count";
    std::vector<nemo_speech_diar_segment> native(count);
    const auto capacity = count;
    if (nemo_speech_diar_postprocess_f32(probabilities.data(), values, frames, speakers, period,
                                       nullptr, native.data(), capacity, &count) != NEMO_SPEECH_ASR_OK ||
        count > capacity)
      return "NeMo Speech SDK speaker postprocessing: " + Text(nemo_speech_asr_last_error());
    std::vector<ext::TranscriptionSegment> segments;
    segments.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
      const auto& segment = native[i];
      // The pinned CallHome policy adds 79 ms at the end; the encoder can
      // include one final 10 ms frame. Clamp that native padding to the input.
      if (!std::isfinite(segment.start_time) || !std::isfinite(segment.end_time) ||
          segment.start_time < 0 || segment.end_time < segment.start_time ||
          segment.end_time > duration + 0.1 || segment.speaker < 1 || segment.speaker > speakers)
        return "native speaker postprocessor returned invalid bounds or slots";
      const auto start = std::min(segment.start_time, duration);
      const auto end = std::min(segment.end_time, duration);
      if (start < end)
        segments.push_back({start, end, {}, "slot:" + std::to_string(segment.speaker - 1)});
    }
    result->segments = std::move(segments);
    return {};
  }
  std::unique_ptr<nemo_speech_asr_recognizer, DestroyRecognizer> recognizer_;
  bool callhome_;
};
}  // namespace

bool Probe(std::string_view model_root) {
  auto reader = core::GgufReader::OpenFile(DecoderPath(model_root));
  return reader && reader->GetMetadataString("general.architecture") == "nemotron_h_moe" &&
         reader->GetMetadataString("nemo_speech.speech_model").value_or("").find("Transcribe") != std::string_view::npos;
}

bool Resolve(std::string_view model_root, std::string* error) {
  const auto decoder = DecoderPath(model_root);
  auto reader = core::GgufReader::OpenFile(decoder, error);
  if (!reader)
    return false;
  const auto named = reader->GetMetadataString("nemo_speech.speech_model");
  if (!named || !Probe(model_root))
    return Fail(error, "expected a NeMo Speech Nemotron Transcribe decoder GGUF");
  const std::filesystem::path filename(*named);
  if (filename.has_parent_path() || filename.is_absolute())
    return Fail(error, "decoder encoder filename must be a basename");
  std::error_code ec;
  if (!std::filesystem::is_regular_file(decoder.parent_path() / filename, ec))
    return Fail(error, "missing matching native Nemotron Transcribe encoder GGUF");
  return true;
}

std::unique_ptr<ext::AsrRunner> CreateRunner(const ext::AsrRunnerOptions& options,
                                           std::string* error) {
  bool callhome = true;
  if (const auto found = options.provider_options.find(kSpeakerSegmentsOption);
      found != options.provider_options.end()) {
    const auto* value = std::get_if<std::string>(&found->second);
    if (value == nullptr || (*value != "native" && *value != "callhome")) {
      Fail(error, "--nemotron-speaker-segments must be native or callhome");
      return {};
    }
    callhome = *value == "callhome";
  }
  // Default factories return structs by value, so the input `size` convention
  // alone cannot make different compiled SDK layouts binary compatible.
  if (nemo_speech_asr_sdk_abi_version() != NEMO_SPEECH_ASR_SDK_ABI_VERSION) {
    Fail(error, "Nemotron Transcribe requires matching NeMo Speech SDK ABI 3 headers/library");
    return {};
  }
  if (options.maximum_context_tokens < 256 || options.maximum_context_tokens > 262144) {
    Fail(error, "Nemotron Transcribe context must be in [256, 262144]");
    return {};
  }
  const auto model_path = DecoderPath(options.model_root).string();
  nemo_speech_asr_backend_config backend{};
  backend.size = sizeof(backend);
  backend.gpu = 0;
  nemo_speech_asr_model_config model{};
  model.size = sizeof(model);
  model.path = model_path.c_str();
  auto salm = nemo_speech_asr_salm_config_default();
  salm.encoder_path = options.projector_path.empty() ? nullptr : options.projector_path.c_str();
  salm.max_sequences = 1;
  salm.mtp_draft = 0;
  salm.batched = 0;
  salm.n_cpu_moe = 0;
  salm.n_ctx_per_sequence = static_cast<std::int32_t>(options.maximum_context_tokens);
  salm.max_context = salm.n_ctx_per_sequence;
  salm.n_batch = 1024;
  salm.encoder_max_batch = 4;
  salm.require_gpu_compute = true;
  nemo_speech_asr_recognizer_config config{};
  config.size = sizeof(config);
  config.backend = &backend;
  config.model = &model;
  config.salm = &salm;
  nemo_speech_asr_recognizer* handle = nullptr;
  if (nemo_speech_asr_create(&config, &handle) != NEMO_SPEECH_ASR_OK) {
    Fail(error, "NeMo Speech SDK: " + Text(nemo_speech_asr_last_error()));
    return {};
  }
  return std::make_unique<Runner>(handle, callhome);
}
}  // namespace gufo::models::nemotron_transcribe
