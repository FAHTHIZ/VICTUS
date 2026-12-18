// SPDX-License-Identifier: Apache-2.0
// Lip sync: mouth shapes from typed dialogue, from recorded voice, or from both (ADR-0349).
//
// Type a line and a character says it. The pipeline is pure and deterministic:
//
//   text --(letter-to-sound rules + dictionary)--> phonemes (ARPAbet)
//        --(phoneme durations, punctuation pauses)--> timed phoneme track
//        --(15 visemes, Oculus/MPEG-4 set)--> viseme keys
//        --(dominance-function coarticulation)--> viseme weights at time t
//        --(viseme -> facial action table)--> ARKit blend shape weights (jawOpen, mouthPucker, ...)
//
// With a recording, `analyse_voice` turns PCM into a 100 Hz loudness/brightness envelope; the
// text track is then warped onto the voiced parts of the recording (phrases onto voiced segments
// when their counts match) and the mouth closes in silences, so typed text and recorded audio
// line up. Without text the envelope alone drives jaw, open vowels and fricatives.
//
// The `LipSync` component plays a line on a character: it finds every descendant mesh with mouth
// blend shapes (ARKit names, or Oculus/Ready Player Me `viseme_*` targets) and optionally rotates
// a jaw bone, blended over whatever the Animator wrote this frame by `weight`. It runs inside
// AnimationSystem::update after spring bones, so a Face layer's blinks and brows stay intact.
#pragma once
#include "victus/core/math.hpp"
#include "victus/scene/scene.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace victus::animation {

class AnimationSystem;

// ---- phonemes ---------------------------------------------------------------------------------

// ARPAbet phonemes (CMUdict set) plus pauses. Stress is not tracked.
enum class Phoneme : std::uint8_t {
    AA, AE, AH, AO, AW, AY, B, CH, D, DH, EH, ER, EY, F, G, HH, IH, IY, JH, K, L, M, N, NG,
    OW, OY, P, R, S, SH, T, TH, UH, UW, V, W, Y, Z, ZH,
    ShortPause, // comma, dash, semicolon
    LongPause,  // full stop, question and exclamation mark, line break
    Count
};
inline constexpr std::size_t kPhonemeCount = static_cast<std::size_t>(Phoneme::Count);

[[nodiscard]] std::string_view phoneme_name(Phoneme p) noexcept;
// ARPAbet symbol ("AA", "sh" ...; case-insensitive; stress digits ignored) -> phoneme. False if unknown.
[[nodiscard]] bool parse_phoneme(std::string_view symbol, Phoneme& out) noexcept;
[[nodiscard]] bool is_vowel(Phoneme p) noexcept;
[[nodiscard]] bool is_pause(Phoneme p) noexcept;

// English text to phonemes: a dictionary of irregular common words, then the NRL letter-to-sound
// rules (Elovitz et al. 1976) for everything else. Numbers are read out ("42" -> forty two).
// Words in [brackets] are read as literal ARPAbet ("[V IH K S]") so names can be spelled exactly.
[[nodiscard]] std::vector<Phoneme> text_to_phonemes(std::string_view text);
// Phonemes of one lower-case word without punctuation (exposed for tests and the editor).
[[nodiscard]] std::vector<Phoneme> word_to_phonemes(std::string_view word);

// ---- visemes ----------------------------------------------------------------------------------

// The 15 visemes of the Oculus/Meta lip sync set (MPEG-4 FAP compatible).
enum class Viseme : std::uint8_t { Sil, PP, FF, TH, DD, KK, CH, SS, NN, RR, AA, E, IH, OH, OU, Count };
inline constexpr std::size_t kVisemeCount = static_cast<std::size_t>(Viseme::Count);

[[nodiscard]] std::string_view viseme_name(Viseme v) noexcept; // "sil", "PP", ... "ou"
// Main mouth shape of a phoneme. Diphthongs return their first part (see timed track).
[[nodiscard]] Viseme viseme_of(Phoneme p) noexcept;

// One viseme held from `start` to `end` seconds at `strength` (0..1).
struct VisemeKey {
    Viseme viseme{Viseme::Sil};
    float start{0}, end{0};
    float strength{1};
};

struct PhonemeKey {
    Phoneme phoneme{Phoneme::ShortPause};
    float start{0}, end{0};
};

// A timed line: phonemes and the viseme keys derived from them (diphthongs split in two).
struct LipSyncTrack {
    std::vector<PhonemeKey> phonemes;
    std::vector<VisemeKey> visemes;
    float duration{0};
};

struct TrackOptions {
    float rate{1.0f};      // speaking-rate multiplier (2 = twice as fast); clamped to 0.25..4
    float duration{0.0f};  // > 0: stretch/compress the line to exactly this length
    float lead_in{0.05f};  // silence before the first phoneme, seconds
};

// Nominal phoneme durations at rate 1 (seconds), from Klatt's duration tables, rounded.
[[nodiscard]] float phoneme_duration(Phoneme p) noexcept;

[[nodiscard]] LipSyncTrack build_track(std::span<const Phoneme> phonemes, const TrackOptions& options = {});
[[nodiscard]] LipSyncTrack build_track(std::string_view text, const TrackOptions& options = {});

// ---- voice analysis ---------------------------------------------------------------------------

// Loudness and brightness of a recording at a fixed hop (default 10 ms).
struct VoiceEnvelope {
    float hop{0.01f};
    std::vector<float> openness; // 0..1 per frame: normalised loudness (0 = silent)
    std::vector<float> fricative; // 0..1 per frame: high-frequency share (s, sh, f, t bursts)
    [[nodiscard]] float duration() const noexcept { return hop * static_cast<float>(openness.size()); }
    // Linear sample of openness/fricative at time t (0 outside).
    [[nodiscard]] float openness_at(float t) const noexcept;
    [[nodiscard]] float fricative_at(float t) const noexcept;
    [[nodiscard]] bool voiced_at(float t) const noexcept { return openness_at(t) > 0.05f; }
};

// Analyses mono PCM in -1..1. Loudness is RMS over a 20 ms Hann window, normalised between the
// recording's noise floor (10th percentile) and its loud level (95th percentile); brightness is
// the energy share of the first difference (a 6 dB/octave pre-emphasis). Empty input or a zero
// sample rate give an empty envelope.
[[nodiscard]] VoiceEnvelope analyse_voice(std::span<const float> mono, std::uint32_t sample_rate, float hop = 0.01f);
// Interleaved multi-channel PCM, mixed to mono first.
[[nodiscard]] VoiceEnvelope analyse_voice_interleaved(std::span<const float> samples, std::uint32_t channels,
                                                      std::uint32_t sample_rate, float hop = 0.01f);

// A track from a recording only: open vowels by loudness, SS on bright frames, PP on short dips.
[[nodiscard]] LipSyncTrack build_track(const VoiceEnvelope& voice);
// Text aligned to a recording: the phoneme timeline is warped onto the voiced frames.
[[nodiscard]] LipSyncTrack build_track(std::string_view text, const VoiceEnvelope& voice);

// ---- sampling ---------------------------------------------------------------------------------

using VisemeWeights = std::array<float, kVisemeCount>;

// Viseme mix at time t with coarticulation: every key spreads a dominance function around its
// centre (Cohen & Massaro 1993); lips-closing visemes (PP, FF) dominate their neighbours, tongue
// visemes (DD, KK, NN, TH) are weak so the surrounding vowels show through. Weights sum to 1.
// `voice` (optional) closes the mouth where the recording is silent and scales openness.
[[nodiscard]] VisemeWeights sample_visemes(const LipSyncTrack& track, float t, const VoiceEnvelope* voice = nullptr);

// Facial action channels that visemes are made of. Each resolves to ARKit blend shape names.
enum class MouthShape : std::uint8_t {
    JawOpen, MouthClose, Funnel, Pucker, Stretch, Smile, RollLower, RollUpper, UpperUp, LowerDown, Press, TongueOut, Count
};
inline constexpr std::size_t kMouthShapeCount = static_cast<std::size_t>(MouthShape::Count);
using MouthWeights = std::array<float, kMouthShapeCount>;

// Blend shape names a mouth shape drives, in ARKit naming (both sides where ARKit has L/R).
[[nodiscard]] std::span<const std::string_view> mouth_shape_targets(MouthShape s) noexcept;
// The face of one viseme as mouth shape weights (0..1).
[[nodiscard]] const MouthWeights& viseme_shape(Viseme v) noexcept;
// Viseme mix -> mouth shape weights, scaled by `intensity`.
[[nodiscard]] MouthWeights mouth_weights(const VisemeWeights& visemes, float intensity = 1.0f) noexcept;

// ---- component --------------------------------------------------------------------------------

// Speaks `text` on a character. Put it on the character root (the Animator entity, or any entity
// above the face meshes). Setting `playing` (or calling LipSyncSystem::speak) starts the line.
struct LipSyncComponent {
    std::string text;          // the line; [brackets] hold literal ARPAbet
    bool playing{false};
    bool loop{false};
    float time{0};             // playback position in seconds
    float rate{1.0f};          // speaking-rate multiplier
    float duration{0.0f};      // > 0: fit the line into this many seconds (match a voice clip)
    float intensity{1.0f};     // scales every mouth shape; 0.6 mumbles, 1.3 over-articulates
    float weight{1.0f};        // blend over the animated face (1 = lip sync owns the mouth)
    float smoothing{0.035f};   // seconds of attack/release smoothing on each blend shape
    std::string jaw_bone{"Jaw"}; // joint rotated with jawOpen ("" = none)
    float jaw_angle{14.0f};    // degrees at jawOpen 1 about jaw_axis (bone local space)
    math::Vec3 jaw_axis{-1, 0, 0};
};

struct LipSyncStats {
    std::uint32_t speakers{0};  // LipSync components playing this frame
    std::uint32_t meshes{0};    // face meshes written
    std::uint32_t weights{0};   // blend shape weights written
    std::uint32_t rebuilt{0};   // tracks rebuilt this frame (text or options changed)
};

struct LipSyncStatus {
    bool valid{false};          // the entity has a LipSync component
    bool playing{false};
    float time{0}, duration{0};
    std::uint32_t meshes{0};    // face meshes found under the entity
    bool has_voice{false};      // a recording envelope is attached
    Viseme viseme{Viseme::Sil}; // strongest viseme now
    std::string phonemes;       // ARPAbet of the line, space separated
};

void register_lipsync_components(); // idempotent; called by register_components()

// Starts `text` on `e`'s LipSync (adding one if missing). `voice` (optional) aligns the line to a
// recording; `duration` > 0 fits the line to that length when there is no voice. False if `e`
// is not alive.
bool speak(scene::Scene& scene, scene::Entity e, std::string_view text, const VoiceEnvelope* voice = nullptr,
           float duration = 0.0f);
// Stops the line; the mouth eases back to the animated face.
void stop_speaking(scene::Scene& scene, scene::Entity e);
[[nodiscard]] LipSyncStatus lipsync_status(scene::Scene& scene, scene::Entity e);

// Advances every LipSync and writes face weights; AnimationSystem::update calls it last.
// `frame` from the face channels (AnimationSystem::update).
LipSyncStats apply_lip_sync(scene::Scene& scene, AnimationSystem& system, float dt, std::uint32_t frame);

} // namespace victus::animation
