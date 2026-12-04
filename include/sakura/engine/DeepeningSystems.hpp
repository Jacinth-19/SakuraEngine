// SakuraEngine -- v0.10 deepening pass: aged VFX ribbons, analytic two-bone IK, audio buses,
// AI perception/cover, and a dialogue director with history, rewind and conditional choices.
//
// Each block is a small, deterministic component with no dependency on the renderer or the
// platform layer, so it is exercised by unit tests instead of only by captures.
//
// Relationship to what already exists (deliberately not a parallel re-implementation):
//  * anime::RibbonTrail       -- Wicked-style camera-facing trail with manual `fade()`; the
//                                authored blade direction is unknown to it. VfxRibbonTrail keeps
//                                an explicit side vector per sample, ages samples by wall clock
//                                and tapers by arc length, which is what a katana slash needs.
//  * anime::TwoBoneIKChain    -- keeps editor-authored root/mid/end transform fields; its solve()
//                                now delegates to the shared analytic solveTwoBoneIk, so the rig
//                                and gameplay code cannot drift apart.

#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "sakura/core/Math.hpp"

namespace sakura {

// ===========================================================================
// 1. VFX -- katana trail / ribbon
// ===========================================================================
struct RibbonSample {
    Vec3 centre{};      // world-space core of the ribbon at this sample
    Vec3 side{};        // unit side vector (blade sweep direction)
    float width = 1.0f; // metres, already tapered by the caller
    float birthSeconds = 0.0f;
};

struct RibbonVertex {
    Vec3 position{};
    float u = 0.0f;
    float v = 0.0f;
    float alpha = 1.0f;
};

struct RibbonSettings {
    std::size_t maxSamples = 48u;
    float lifetimeSeconds = 0.35f;
    float widthStart = 0.22f;
    float widthEnd = 0.02f;
    // Below this distance between samples the trail is considered stationary (avoids
    // degenerate quads and the "ribbon pops" artefact when a blade stops moving).
    float minSampleDistance = 0.02f;
};

class VfxRibbonTrail {
public:
    explicit VfxRibbonTrail(RibbonSettings settings = {});

    void configure(const RibbonSettings& settings) { settings_ = settings; }
    const RibbonSettings& settings() const noexcept { return settings_; }

    // Adds a sample; returns false when it was rejected (too close to the previous sample or
    // the buffer is full of newer samples and the oldest has been recycled).
    bool pushSample(Vec3 centre, Vec3 side, float nowSeconds);
    // Drops samples older than the lifetime. Call once per frame.
    void update(float nowSeconds);
    void clear();

    std::size_t sampleCount() const noexcept { return samples_.size(); }
    const std::vector<RibbonSample>& samples() const noexcept { return samples_; }

    // Builds a triangle strip as a triangle list (2 triangles per segment). `cameraPosition`
    // is used only for alpha fade by distance; pass {0,0,0} to disable.
    std::vector<RibbonVertex> buildMesh(float nowSeconds, Vec3 cameraPosition = {}) const;
    // Arc length through the live samples in metres -- the metric used by tests/captures.
    float arcLength() const;

private:
    RibbonSettings settings_;
    std::vector<RibbonSample> samples_;
};

// ===========================================================================
// 2. Animation -- two-bone IK lives in the anime layer
// ===========================================================================
// The analytic solver (sakura/anime/WickedAnimeSystems.hpp: solveTwoBoneIk) is shared by the
// rig's TwoBoneIKChain and by standalone callers, so there is exactly one implementation.

// ===========================================================================
// 3. Audio -- buses, ducking, equal-power crossfade
// ===========================================================================
struct AudioBusSettings {
    float gain = 1.0f;      // linear user gain
    float duckGain = 1.0f;  // multiplier applied while ducked
};

struct AudioBusState {
    float currentGain = 1.0f;
    float targetGain = 1.0f;
    bool ducked = false;
    float duckRemainingSeconds = 0.0f;
};

class AudioMixBus {
public:
    // Buses are created on demand; the names are free-form ("master", "music", "voice", "sfx").
    void setBusGain(const std::string& bus, float linearGain);
    void setDuckGain(const std::string& bus, float linearGain);

    // Ducks `bus` for `seconds` (voice-over / dialogue). Repeated calls extend the window.
    void triggerDuck(const std::string& bus, float seconds);
    // Advances the smoothing/duck timers; returns the bus gains after the step.
    void update(float deltaSeconds, float smoothingSeconds = 0.08f);

    float gainOf(const std::string& bus) const;
    const std::unordered_map<std::string, AudioBusState>& buses() const noexcept { return buses_; }
    // Final linear gain for a bus, i.e. master * bus * duck, clamped to [0,1] then squared for
    // perceptual loudness. Returns 0 for unknown buses.
    float effectiveGain(const std::string& bus, float masterGain = 1.0f) const;

    // Equal-power crossfade weights: out^2 + in^2 == 1 across t in [0,1].
    static void equalPowerCrossfade(float t, float& outWeight, float& inWeight);
    // Soft-knee limiter used after the bus sum (threshold in linear amplitude).
    static float softLimit(float sample, float threshold = 0.89f);

private:
    std::unordered_map<std::string, AudioBusSettings> settings_;
    std::unordered_map<std::string, AudioBusState> buses_;
};

// ===========================================================================
// 4. AI -- perception memory with decay, and cover selection
// ===========================================================================
struct PerceivedActor {
    std::uint32_t id = 0u;
    Vec3 lastKnownPosition{};
    Vec3 lastKnownVelocity{};
    float confidence = 0.0f;        // 0..1, decays when the actor is out of sight
    float lastSeenSeconds = 0.0f;
    bool currentlyVisible = false;
};

class PerceptionMemory {
public:
    void configure(float forgetSeconds = 6.0f, float extendSeconds = 2.0f);
    // Marks an actor visible this frame.
    void observe(std::uint32_t id, Vec3 position, Vec3 velocity, float nowSeconds, float confidence = 1.0f);
    // Marks every actor not reported this frame as unseen and decays confidence.
    void decay(float nowSeconds);
    // Fleeting memory: forgets actors whose confidence reached zero.
    void prune(float nowSeconds);

    bool isVisible(std::uint32_t id) const;
    const PerceivedActor* actor(std::uint32_t id) const;
    // Best guess of where an actor is now (last seen position + velocity extrapolation).
    Vec3 predictedPosition(std::uint32_t id, float nowSeconds, float maxExtrapolationSeconds = 1.0f) const;
    // 0..1 threat level: sum of confidences scaled by proximity to `viewer`.
    float threatLevel(Vec3 viewer) const;
    std::size_t trackedCount() const noexcept { return actors_.size(); }

private:
    float forgetSeconds_ = 6.0f;
    float extendSeconds_ = 2.0f;
    std::unordered_map<std::uint32_t, PerceivedActor> actors_;
};

struct CoverCandidate {
    Vec3 position{};
    float protection = 0.0f;   // 0..1 how well it blocks the threat
    float distanceToAgent = 0.0f;
};

struct CoverChoice {
    bool found = false;
    std::size_t index = 0u;
    float score = 0.0f;
};

// Score = protection^2 * 0.7 + (1 - normalised distance) * 0.3, with candidates beyond
// `maxTravel` rejected. Deterministic tie-break on the lowest index.
CoverChoice pickCover(const std::vector<CoverCandidate>& candidates, Vec3 threatPosition,
                      Vec3 agentPosition, float maxTravel = 12.0f);

// ===========================================================================
// 5. Dialogue -- runtime director. DialogueGraphSystem owns the authored graph and the rendered
// view; this owns the *playback* state a visual novel needs: history/backlog, rewind to any
// line, flag- and affection-gated choices, and a codepoint-safe typewriter.
// ===========================================================================
struct BranchChoice {
    std::string text;
    std::string gotoNode;
    std::string requiredFlag;   // empty = always available
    int requiredAffection = 0;  // 0 = no requirement
};

struct BranchNode {
    std::string id;
    std::string speaker;
    std::string text;
    std::string next;                   // empty = end of the conversation
    std::vector<BranchChoice> choices; // empty = linear line
    std::string setsFlag;               // flag granted when the line is shown
    int affectionDelta = 0;
    float autoAdvanceSeconds = 0.0f;    // 0 = wait for input
};

struct DialogueHistoryEntry {
    std::string nodeId;
    std::string speaker;
    std::string visibleText;
    std::vector<std::string> offeredChoices;
    std::string chosenChoice;           // empty while undecided
    int affectionAtEntry = 0;
};

class DialogueDirector {
public:
    void loadGraph(std::vector<BranchNode> nodes, const std::string& startNode);
    bool start();
    // Advances to the next node (linear) or the node picked by `selectChoice`.
    bool advance();
    bool selectChoice(std::size_t index);
    // Steps back `steps` entries, restoring flags/affection to that point.
    bool rewind(std::size_t steps = 1u);

    // Typewriter progress in [0,1]; `charsPerSecond` of 0 shows the whole line.
    void tickTypewriter(float deltaSeconds, float charsPerSecond = 0.0f);
    void skipTypewriter();

    const BranchNode* currentNode() const;
    std::string visibleText() const;
    bool waitingForChoice() const;
    // Choices currently offered, filtered by flags and affection.
    std::vector<BranchChoice> availableChoices() const;

    const std::vector<DialogueHistoryEntry>& history() const noexcept { return history_; }
    int affection() const noexcept { return affection_; }
    bool hasFlag(const std::string& flag) const;
    bool finished() const noexcept { return finished_; }

    static std::string formatHistory(const std::vector<DialogueHistoryEntry>& history);

private:
    void applyNodeEffects(const BranchNode& node);
    void restoreFromHistory(std::size_t index);

    std::unordered_map<std::string, BranchNode> nodes_;
    std::string startNode_;
    std::string currentId_;
    bool finished_ = false;
    int affection_ = 0;
    std::unordered_map<std::string, int> flags_;
    std::vector<DialogueHistoryEntry> history_;
    float reveal_ = 0.0f;
};

} // namespace sakura
