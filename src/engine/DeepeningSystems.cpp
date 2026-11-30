#include "sakura/engine/DeepeningSystems.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <sstream>

namespace sakura {
namespace {

inline float lenf(Vec3 a) { return length(a); }
// Safe normalise: normalize() would produce NaNs for a zero vector, which then poison a whole
// ribbon/skeleton. Every caller here has a sensible fallback axis.
inline Vec3 nrm(Vec3 a, Vec3 fallback = {0.0f, 1.0f, 0.0f}) {
    const float len = length(a);
    return (len > 1.0e-6f) ? a * (1.0f / len) : fallback;
}

} // namespace

// ===========================================================================
// VFX ribbon
// ===========================================================================
VfxRibbonTrail::VfxRibbonTrail(RibbonSettings settings) : settings_(settings) {}

bool VfxRibbonTrail::pushSample(Vec3 centre, Vec3 side, float nowSeconds) {
    if (!samples_.empty()) {
        const float distance = lenf(centre - samples_.back().centre);
        if (distance < settings_.minSampleDistance) return false;
    }
    RibbonSample sample{};
    sample.centre = centre;
    sample.side = nrm(side, {1.0f, 0.0f, 0.0f});
    sample.birthSeconds = nowSeconds;
    sample.width = settings_.widthStart;
    samples_.push_back(sample);
    while (samples_.size() > settings_.maxSamples) samples_.erase(samples_.begin());

    // Taper: the newest sample gets widthStart, the oldest widthEnd.
    const std::size_t count = samples_.size();
    for (std::size_t i = 0; i < count; ++i) {
        const float t = (count <= 1) ? 1.0f : static_cast<float>(i) / static_cast<float>(count - 1);
        samples_[i].width = settings_.widthEnd + (settings_.widthStart - settings_.widthEnd) * t;
    }
    return true;
}

void VfxRibbonTrail::update(float nowSeconds) {
    samples_.erase(std::remove_if(samples_.begin(), samples_.end(),
                                  [&](const RibbonSample& s) {
                                      return (nowSeconds - s.birthSeconds) > settings_.lifetimeSeconds;
                                  }),
                   samples_.end());
    if (samples_.empty()) return;
    const std::size_t count = samples_.size();
    for (std::size_t i = 0; i < count; ++i) {
        const float t = (count <= 1) ? 1.0f : static_cast<float>(i) / static_cast<float>(count - 1);
        samples_[i].width = settings_.widthEnd + (settings_.widthStart - settings_.widthEnd) * t;
    }
}

void VfxRibbonTrail::clear() { samples_.clear(); }

float VfxRibbonTrail::arcLength() const {
    float total = 0.0f;
    for (std::size_t i = 1; i < samples_.size(); ++i) {
        total += lenf(samples_[i].centre - samples_[i - 1].centre);
    }
    return total;
}

std::vector<RibbonVertex> VfxRibbonTrail::buildMesh(float nowSeconds, Vec3 cameraPosition) const {
    std::vector<RibbonVertex> vertices;
    if (samples_.size() < 2u) return vertices;
    vertices.reserve((samples_.size() - 1u) * 6u);
    const float lifetime = std::max(0.01f, settings_.lifetimeSeconds);
    const float totalLength = std::max(0.001f, arcLength());

    float travelled = 0.0f;
    for (std::size_t i = 0; i + 1 < samples_.size(); ++i) {
        const RibbonSample& a = samples_[i];
        const RibbonSample& b = samples_[i + 1];
        travelled += lenf(b.centre - a.centre);
        const float u0 = travelled / totalLength;
        const float u1 = (travelled + lenf(b.centre - a.centre)) / totalLength;

        const auto alphaFor = [&](const RibbonSample& s) {
            float alpha = std::clamp(1.0f - (nowSeconds - s.birthSeconds) / lifetime, 0.0f, 1.0f);
            if (cameraPosition.x != 0.0f || cameraPosition.y != 0.0f || cameraPosition.z != 0.0f) {
                // Fade very close ribbons so a trail never fills the lens.
                const float dist = lenf(s.centre - cameraPosition);
                alpha *= std::clamp((dist - 0.25f) / 1.25f, 0.0f, 1.0f);
            }
            return alpha;
        };
        const float aAlpha = alphaFor(a);
        const float bAlpha = alphaFor(b);

        const Vec3 aLeft = a.centre - a.side * (a.width * 0.5f);
        const Vec3 aRight = a.centre + a.side * (a.width * 0.5f);
        const Vec3 bLeft = b.centre - b.side * (b.width * 0.5f);
        const Vec3 bRight = b.centre + b.side * (b.width * 0.5f);

        const RibbonVertex v0{aLeft, u0, 0.0f, aAlpha};
        const RibbonVertex v1{aRight, u0, 1.0f, aAlpha};
        const RibbonVertex v2{bRight, u1, 1.0f, bAlpha};
        const RibbonVertex v3{bLeft, u1, 0.0f, bAlpha};
        vertices.push_back(v0);
        vertices.push_back(v1);
        vertices.push_back(v2);
        vertices.push_back(v0);
        vertices.push_back(v2);
        vertices.push_back(v3);
    }
    return vertices;
}

// ===========================================================================
// Audio buses
// ===========================================================================
void AudioMixBus::setBusGain(const std::string& bus, float linearGain) {
    settings_[bus].gain = std::clamp(linearGain, 0.0f, 4.0f);
    auto& state = buses_[bus];
    if (state.currentGain <= 0.0f) state.currentGain = settings_[bus].gain;
    state.targetGain = settings_[bus].gain * (state.ducked ? settings_[bus].duckGain : 1.0f);
}

void AudioMixBus::setDuckGain(const std::string& bus, float linearGain) {
    settings_[bus].duckGain = std::clamp(linearGain, 0.0f, 1.0f);
    auto& state = buses_[bus];
    state.targetGain = settings_[bus].gain * (state.ducked ? settings_[bus].duckGain : 1.0f);
}

void AudioMixBus::triggerDuck(const std::string& bus, float seconds) {
    auto& state = buses_[bus];
    state.ducked = true;
    state.duckRemainingSeconds = std::max(state.duckRemainingSeconds, std::max(0.0f, seconds));
    state.targetGain = settings_[bus].gain * settings_[bus].duckGain;
}

void AudioMixBus::update(float deltaSeconds, float smoothingSeconds) {
    const float dt = std::max(0.0f, deltaSeconds);
    for (auto& [name, state] : buses_) {
        const AudioBusSettings& busSettings = settings_[name];
        if (state.ducked) {
            state.duckRemainingSeconds = std::max(0.0f, state.duckRemainingSeconds - dt);
            if (state.duckRemainingSeconds <= 0.0f) state.ducked = false;
        }
        state.targetGain = busSettings.gain * (state.ducked ? busSettings.duckGain : 1.0f);
        if (smoothingSeconds <= 0.0f) {
            state.currentGain = state.targetGain;
        } else {
            const float t = std::clamp(dt / smoothingSeconds, 0.0f, 1.0f);
            state.currentGain += (state.targetGain - state.currentGain) * t;
        }
    }
}

float AudioMixBus::gainOf(const std::string& bus) const {
    const auto it = buses_.find(bus);
    return (it == buses_.end()) ? 0.0f : it->second.currentGain;
}

float AudioMixBus::effectiveGain(const std::string& bus, float masterGain) const {
    const auto it = buses_.find(bus);
    if (it == buses_.end()) return 0.0f;
    const float linear = std::clamp(masterGain * it->second.currentGain, 0.0f, 1.0f);
    // Square for a perceptual taper (halving the slider sounds like half the loudness).
    return linear * linear;
}

void AudioMixBus::equalPowerCrossfade(float t, float& outWeight, float& inWeight) {
    const float clamped = std::clamp(t, 0.0f, 1.0f);
    const float angle = clamped * 1.57079632679f; // pi/2
    outWeight = std::cos(angle);
    inWeight = std::sin(angle);
}

float AudioMixBus::softLimit(float sample, float threshold) {
    const float limit = std::clamp(threshold, 0.1f, 0.999f);
    if (std::abs(sample) <= limit) return sample;
    const float sign = (sample < 0.0f) ? -1.0f : 1.0f;
    const float over = std::abs(sample) - limit;
    // Knee compresses the overshoot into the remaining headroom.
    const float headroom = 1.0f - limit;
    return sign * (limit + headroom * (over / (over + headroom)));
}

// ===========================================================================
// AI perception + cover
// ===========================================================================
void PerceptionMemory::configure(float forgetSeconds, float extendSeconds) {
    forgetSeconds_ = std::max(0.25f, forgetSeconds);
    extendSeconds_ = std::max(0.1f, extendSeconds);
}

void PerceptionMemory::observe(std::uint32_t id, Vec3 position, Vec3 velocity, float nowSeconds,
                               float confidence) {
    PerceivedActor& actor = actors_[id];
    actor.id = id;
    actor.lastKnownPosition = position;
    actor.lastKnownVelocity = velocity;
    actor.confidence = std::clamp(confidence, 0.0f, 1.0f);
    actor.lastSeenSeconds = nowSeconds;
    actor.currentlyVisible = true;
}

void PerceptionMemory::decay(float nowSeconds) {
    for (auto& [id, actor] : actors_) {
        const float unseenFor = nowSeconds - actor.lastSeenSeconds;
        if (unseenFor <= 0.0f) continue;
        actor.currentlyVisible = false;
        // Confidence halves every (forgetSeconds/2) of being unseen, then hits zero at forget.
        const float ratio = std::clamp(unseenFor / forgetSeconds_, 0.0f, 1.0f);
        actor.confidence *= std::max(0.0f, 1.0f - ratio * 0.5f);
        if (unseenFor >= forgetSeconds_ + extendSeconds_) actor.confidence = 0.0f;
    }
}

void PerceptionMemory::prune(float nowSeconds) {
    for (auto it = actors_.begin(); it != actors_.end();) {
        if (it->second.confidence <= 0.0f && (nowSeconds - it->second.lastSeenSeconds) > forgetSeconds_) {
            it = actors_.erase(it);
        } else {
            ++it;
        }
    }
}

bool PerceptionMemory::isVisible(std::uint32_t id) const {
    const auto it = actors_.find(id);
    return it != actors_.end() && it->second.currentlyVisible;
}

const PerceivedActor* PerceptionMemory::actor(std::uint32_t id) const {
    const auto it = actors_.find(id);
    return (it == actors_.end()) ? nullptr : &it->second;
}

Vec3 PerceptionMemory::predictedPosition(std::uint32_t id, float nowSeconds,
                                         float maxExtrapolationSeconds) const {
    const auto it = actors_.find(id);
    if (it == actors_.end()) return {};
    const float elapsed = std::clamp(nowSeconds - it->second.lastSeenSeconds, 0.0f, maxExtrapolationSeconds);
    return it->second.lastKnownPosition + it->second.lastKnownVelocity * elapsed;
}

float PerceptionMemory::threatLevel(Vec3 viewer) const {
    float total = 0.0f;
    for (const auto& [id, actor] : actors_) {
        if (actor.confidence <= 0.0f) continue;
        const float distance = lenf(actor.lastKnownPosition - viewer);
        // Full weight inside 8 m, tapering to zero at 40 m.
        const float proximity = std::clamp(1.0f - (distance - 8.0f) / 32.0f, 0.0f, 1.0f);
        total += actor.confidence * proximity;
    }
    return std::clamp(total, 0.0f, 1.0f);
}

CoverChoice pickCover(const std::vector<CoverCandidate>& candidates, Vec3 threatPosition, Vec3 agentPosition,
                      float maxTravel) {
    CoverChoice best{};
    float bestScore = -1.0f;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const CoverCandidate& candidate = candidates[i];
        const float travel = lenf(candidate.position - agentPosition);
        if (maxTravel > 0.0f && travel > maxTravel) continue;
        const float normalisedDistance = (maxTravel > 0.0f) ? std::clamp(travel / maxTravel, 0.0f, 1.0f) : 0.0f;
        // Being close to the threat is only good when the cover actually blocks it.
        const float threatDistance = lenf(candidate.position - threatPosition);
        const float exposure = std::clamp(threatDistance / 30.0f, 0.0f, 1.0f) * 0.15f;
        const float score = candidate.protection * candidate.protection * 0.7f +
                            (1.0f - normalisedDistance) * 0.3f - exposure;
        if (score > bestScore + 1.0e-6f) {
            bestScore = score;
            best.found = true;
            best.index = i;
            best.score = score;
        }
    }
    return best;
}

// ===========================================================================
// Dialogue director
// ===========================================================================
void DialogueDirector::loadGraph(std::vector<BranchNode> nodes, const std::string& startNode) {
    nodes_.clear();
    for (BranchNode& node : nodes) {
        const std::string id = node.id;
        nodes_[id] = std::move(node);
    }
    startNode_ = startNode;
    currentId_.clear();
    history_.clear();
    flags_.clear();
    affection_ = 0;
    finished_ = false;
    reveal_ = 0.0f;
}

bool DialogueDirector::start() {
    if (nodes_.find(startNode_) == nodes_.end()) return false;
    currentId_ = startNode_;
    history_.clear();
    flags_.clear();
    affection_ = 0;
    finished_ = false;
    reveal_ = 0.0f;
    applyNodeEffects(nodes_.at(currentId_));
    DialogueHistoryEntry entry{};
    entry.nodeId = currentId_;
    entry.speaker = nodes_.at(currentId_).speaker;
    entry.visibleText = nodes_.at(currentId_).text;
    for (const BranchChoice& choice : availableChoices()) entry.offeredChoices.push_back(choice.text);
    entry.affectionAtEntry = affection_;
    history_.push_back(std::move(entry));
    return true;
}

void DialogueDirector::applyNodeEffects(const BranchNode& node) {
    if (!node.setsFlag.empty()) flags_[node.setsFlag] = flags_[node.setsFlag] + 1;
    affection_ += node.affectionDelta;
    reveal_ = 0.0f;
}

bool DialogueDirector::hasFlag(const std::string& flag) const {
    const auto it = flags_.find(flag);
    return it != flags_.end() && it->second > 0;
}

std::vector<BranchChoice> DialogueDirector::availableChoices() const {
    std::vector<BranchChoice> out;
    const BranchNode* node = currentNode();
    if (node == nullptr) return out;
    for (const BranchChoice& choice : node->choices) {
        if (!choice.requiredFlag.empty() && !hasFlag(choice.requiredFlag)) continue;
        if (choice.requiredAffection > 0 && affection_ < choice.requiredAffection) continue;
        out.push_back(choice);
    }
    return out;
}

bool DialogueDirector::advance() {
    const BranchNode* node = currentNode();
    if (node == nullptr) return false;
    if (!node->choices.empty()) return false; // must pick a choice first
    if (node->next.empty() || nodes_.find(node->next) == nodes_.end()) {
        finished_ = true;
        return true;
    }
    currentId_ = node->next;
    applyNodeEffects(nodes_.at(currentId_));
    DialogueHistoryEntry entry{};
    entry.nodeId = currentId_;
    entry.speaker = nodes_.at(currentId_).speaker;
    entry.visibleText = nodes_.at(currentId_).text;
    for (const BranchChoice& choice : availableChoices()) entry.offeredChoices.push_back(choice.text);
    entry.affectionAtEntry = affection_;
    history_.push_back(std::move(entry));
    return true;
}

bool DialogueDirector::selectChoice(std::size_t index) {
    const std::vector<BranchChoice> choices = availableChoices();
    if (index >= choices.size()) return false;
    const BranchChoice& choice = choices[index];
    if (!history_.empty()) history_.back().chosenChoice = choice.text;
    if (choice.gotoNode.empty() || nodes_.find(choice.gotoNode) == nodes_.end()) {
        finished_ = true;
        return true;
    }
    currentId_ = choice.gotoNode;
    applyNodeEffects(nodes_.at(currentId_));
    DialogueHistoryEntry entry{};
    entry.nodeId = currentId_;
    entry.speaker = nodes_.at(currentId_).speaker;
    entry.visibleText = nodes_.at(currentId_).text;
    for (const BranchChoice& offered : availableChoices()) entry.offeredChoices.push_back(offered.text);
    entry.affectionAtEntry = affection_;
    history_.push_back(std::move(entry));
    return true;
}

void DialogueDirector::restoreFromHistory(std::size_t index) {
    // Rebuild flags/affection by replaying the entries that remain.
    flags_.clear();
    affection_ = 0;
    for (std::size_t i = 0; i <= index && i < history_.size(); ++i) {
        const auto nodeIt = nodes_.find(history_[i].nodeId);
        if (nodeIt != nodes_.end() && !nodeIt->second.setsFlag.empty()) {
            flags_[nodeIt->second.setsFlag] = flags_[nodeIt->second.setsFlag] + 1;
        }
        affection_ += (nodeIt != nodes_.end()) ? nodeIt->second.affectionDelta : 0;
    }
    if (history_.size() > index + 1) history_.resize(index + 1);
    currentId_ = history_.back().nodeId;
    finished_ = false;
    reveal_ = 1.0f;
}

bool DialogueDirector::rewind(std::size_t steps) {
    if (history_.empty() || steps == 0u) return false;
    if (steps >= history_.size()) {
        // Rewinding past the start restarts the conversation deterministically.
        return start();
    }
    const std::size_t target = history_.size() - 1u - steps;
    history_[target].chosenChoice.clear();
    restoreFromHistory(target);
    return true;
}

void DialogueDirector::tickTypewriter(float deltaSeconds, float charsPerSecond) {
    const BranchNode* node = currentNode();
    if (node == nullptr) return;
    if (charsPerSecond <= 0.0f) {
        reveal_ = 1.0f;
        return;
    }
    const float totalChars = static_cast<float>(std::max<std::size_t>(1u, node->text.size()));
    reveal_ = std::clamp(reveal_ + (charsPerSecond * std::max(0.0f, deltaSeconds)) / totalChars, 0.0f, 1.0f);
}

void DialogueDirector::skipTypewriter() { reveal_ = 1.0f; }

const BranchNode* DialogueDirector::currentNode() const {
    if (currentId_.empty()) return nullptr;
    const auto it = nodes_.find(currentId_);
    return (it == nodes_.end()) ? nullptr : &it->second;
}

std::string DialogueDirector::visibleText() const {
    const BranchNode* node = currentNode();
    if (node == nullptr) return {};
    if (reveal_ >= 1.0f) return node->text;
    // Count UTF-8 boundaries so kana/kanji reveal whole codepoints, never half a glyph.
    const std::size_t targetChars = static_cast<std::size_t>(
        std::ceil(reveal_ * static_cast<float>(node->text.size())));
    std::size_t bytes = 0u;
    std::size_t chars = 0u;
    while (bytes < node->text.size() && chars < targetChars) {
        const unsigned char c = static_cast<unsigned char>(node->text[bytes]);
        std::size_t step = 1u;
        if ((c & 0xE0u) == 0xC0u) step = 2u;
        else if ((c & 0xF0u) == 0xE0u) step = 3u;
        else if ((c & 0xF8u) == 0xF0u) step = 4u;
        bytes = std::min(node->text.size(), bytes + step);
        ++chars;
    }
    return node->text.substr(0, bytes);
}

bool DialogueDirector::waitingForChoice() const {
    const BranchNode* node = currentNode();
    return node != nullptr && !availableChoices().empty();
}

std::string DialogueDirector::formatHistory(const std::vector<DialogueHistoryEntry>& history) {
    std::ostringstream out;
    for (const DialogueHistoryEntry& entry : history) {
        out << '[' << entry.speaker << "] " << entry.visibleText << '\n';
        if (!entry.chosenChoice.empty()) out << "    -> " << entry.chosenChoice << '\n';
    }
    return out.str();
}

} // namespace sakura
