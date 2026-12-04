#include "sakura/engine/AdaptiveQuality.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace sakura {

namespace {

// CoD Mobile's documented tier behaviour, generalised into a single monotonic ladder:
//   high end : shadow 80 m, 3 cascades, full post, 60 fps
//   pressured: shadow 50 m, 2 cascades, bloom+tonemap, 57-60 fps
//   critical : baked shadows only, tonemap only, 30 fps
const QualityScalers kTierScalers[static_cast<std::size_t>(QualityTier::Count)] = {
    // Max
    {1.00f, true,  80.0f, 3, 0.0f,  0, 1.00f, 1.00f, true,  true,  60},
    // High
    {0.90f, false, 65.0f, 2, 0.4f,  0, 1.00f, 0.90f, true,  true,  60},
    // Medium
    {0.80f, false, 50.0f, 2, 0.8f,  1, 0.70f, 0.70f, true,  true,  60},
    // Low
    {0.75f, false, 50.0f, 1, 1.4f,  2, 0.50f, 0.55f, false, true,  45},
    // Critical
    {0.66f, false, 30.0f, 0, 2.0f,  2, 0.30f, 0.35f, false, false, 30},
};

} // namespace

const char* qualityTierName(QualityTier tier) noexcept {
    switch (tier) {
    case QualityTier::Max:      return "MAX";
    case QualityTier::High:     return "HIGH";
    case QualityTier::Medium:   return "MEDIUM";
    case QualityTier::Low:      return "LOW";
    case QualityTier::Critical: return "CRITICAL";
    default:                    return "MAX";
    }
}

const char* thermalStateName(ThermalState state) noexcept {
    switch (state) {
    case ThermalState::Nominal:  return "NOMINAL";
    case ThermalState::Fair:     return "FAIR";
    case ThermalState::Serious:  return "SERIOUS";
    case ThermalState::Critical: return "CRITICAL";
    default:                     return "NOMINAL";
    }
}

const char* performanceBottleneckName(PerformanceBottleneck bottleneck) noexcept {
    switch (bottleneck) {
    case PerformanceBottleneck::CpuBound:       return "CPU-BOUND";
    case PerformanceBottleneck::GpuBound:       return "GPU-BOUND";
    case PerformanceBottleneck::FrameRateCapped:return "FPS-CAPPED";
    default:                                    return "UNKNOWN";
    }
}

const QualityScalers& scalersForTier(QualityTier tier) noexcept {
    const auto idx = static_cast<std::size_t>(tier);
    return kTierScalers[std::min(idx, static_cast<std::size_t>(QualityTier::Critical))];
}

// ---------------------------------------------------------------------------
// FrameTimeProbe
// ---------------------------------------------------------------------------
void FrameTimeProbe::push(double frameMs) {
    if (!(frameMs > 0.0)) return;
    samples_.push_back(frameMs);
    while (samples_.size() > capacity_) samples_.pop_front();
}

void FrameTimeProbe::clear() { samples_.clear(); }

double FrameTimeProbe::p95Ms() const {
    if (samples_.empty()) return 0.0;
    std::vector<double> sorted(samples_.begin(), samples_.end());
    std::sort(sorted.begin(), sorted.end());
    const std::size_t idx = static_cast<std::size_t>(
        std::min<double>(static_cast<double>(sorted.size() - 1u),
                         std::ceil(0.95 * static_cast<double>(sorted.size())) - 1.0));
    return sorted[idx];
}

double FrameTimeProbe::meanMs() const {
    if (samples_.empty()) return 0.0;
    double sum = 0.0;
    for (double s : samples_) sum += s;
    return sum / static_cast<double>(samples_.size());
}

double FrameTimeProbe::maxMs() const {
    if (samples_.empty()) return 0.0;
    return *std::max_element(samples_.begin(), samples_.end());
}

// ---------------------------------------------------------------------------
// AdaptiveQualityGovernor
// ---------------------------------------------------------------------------
AdaptiveQualityGovernor::AdaptiveQualityGovernor(QualityTier startTier) {
    reset(startTier);
}

void AdaptiveQualityGovernor::reset(QualityTier startTier, double startSeconds) {
    tier_ = startTier;
    scalers_ = scalersForTier(startTier);
    probe_.clear();
    thermal_ = ThermalState::Nominal;
    bottleneck_ = PerformanceBottleneck::Unknown;
    headroom_ = 1.0f;
    thermalTrend_ = 0.0f;
    elapsedSeconds_ = startSeconds;
    lastTierChangeSeconds_ = startSeconds - 1000.0; // a heat spike may step down immediately
    recoveryAnchorSeconds_ = startSeconds;          // ...but recovery always waits the full dwell
    lastEvaluationSeconds_ = startSeconds;
    unhealthySamples_ = 0;
    healthySamples_ = 0;
    transitions_.clear();
    degrades_ = 0;
    recovers_ = 0;
    frameIndex_ = 0u;
}

void AdaptiveQualityGovernor::beginFrame() { ++frameIndex_; }

void AdaptiveQualityGovernor::endFrame(double frameMs) { probe_.push(frameMs); }

void AdaptiveQualityGovernor::notifyThermal(ThermalState state, float headroom01, float trendCelsiusPerSecond) {
    thermal_ = state;
    headroom_ = std::clamp(headroom01, 0.0f, 1.0f);
    thermalTrend_ = trendCelsiusPerSecond;
}

void AdaptiveQualityGovernor::setBottleneck(PerformanceBottleneck bottleneck) { bottleneck_ = bottleneck; }

double AdaptiveQualityGovernor::frameBudgetMs() const noexcept {
    return 1000.0 / static_cast<double>(std::max(1, scalers_.targetFps));
}

bool AdaptiveQualityGovernor::shouldStepAnimation(std::uint64_t frameIndex) const noexcept {
    const int lod = std::max(0, scalers_.animationLod);
    if (lod <= 0) return true;
    return (frameIndex % static_cast<std::uint64_t>(lod + 1u)) == 0u;
}

void AdaptiveQualityGovernor::applyTier(QualityTier next, const std::string& reason, double p95) {
    if (next == tier_) return;
    QualityTierTransition tr{};
    tr.from = tier_;
    tr.to = next;
    tr.atSeconds = elapsedSeconds_;
    tr.frameP95Ms = p95;
    tr.thermal = thermal_;
    tr.bottleneck = bottleneck_;
    tr.reason = reason;
    transitions_.push_back(tr);
    if (static_cast<int>(next) > static_cast<int>(tier_)) ++degrades_;
    else ++recovers_;

    tier_ = next;
    scalers_ = scalersForTier(tier_);
    lastTierChangeSeconds_ = elapsedSeconds_;
    recoveryAnchorSeconds_ = elapsedSeconds_;
    unhealthySamples_ = 0;
    healthySamples_ = 0;
}

bool AdaptiveQualityGovernor::update(float deltaSeconds) {
    const float dt = std::clamp(deltaSeconds, 0.0f, 0.5f);
    elapsedSeconds_ += dt;
    if (!enabled || probe_.sampleCount() < 8u) return false;

    // --- proactive thermal action: act BEFORE the platform throttles ---
    const bool trendRising = thermalTrend_ > thermalTrendThreshold;
    if (thermal_ >= ThermalState::Critical) {
        applyTier(QualityTier::Critical, "thermal critical", probe_.p95Ms());
        return true;
    }
    if (thermal_ == ThermalState::Serious) {
        applyTier(QualityTier::Low, "thermal serious", probe_.p95Ms());
        return true;
    }
    if (trendRising && headroom_ < thermalHeadroomFloor) {
        const auto next = static_cast<QualityTier>(
            std::min(static_cast<int>(tier_) + 1, static_cast<int>(QualityTier::Critical)));
        if (elapsedSeconds_ - lastTierChangeSeconds_ >= minDwellSeconds) {
            applyTier(next, "pre-emptive: rising thermal trend + low headroom", probe_.p95Ms());
            return true;
        }
    }

    // --- frame-time policy, evaluated at a fixed cadence ---
    if (elapsedSeconds_ - lastEvaluationSeconds_ < evaluationIntervalSeconds) return false;
    lastEvaluationSeconds_ = elapsedSeconds_;

    const double p95 = probe_.p95Ms();
    const double budget = frameBudgetMs();
    const bool missingBudget = p95 > budget * static_cast<double>(degradeFrameRatio);
    const bool comfortable = p95 < budget * static_cast<double>(recoverFrameRatio);
    const bool dwelled = (elapsedSeconds_ - lastTierChangeSeconds_) >= minDwellSeconds;
    const bool recoverDwelled = (elapsedSeconds_ - recoveryAnchorSeconds_) >= recoveryDwellSeconds;

    if (missingBudget) {
        ++unhealthySamples_;
        healthySamples_ = 0;
        if (unhealthySamples_ >= degradationSamplesRequired && dwelled && tier_ < QualityTier::Critical) {
            // Bottleneck-aware: under CPU pressure the animation-LOD / particle budget is
            // the first thing spent; under GPU pressure, resolution and shadows go first.
            std::string why = (bottleneck_ == PerformanceBottleneck::CpuBound)
                                  ? "p95 over budget (cpu-bound: anim LOD + particles)"
                                  : "p95 over budget (gpu-bound: render scale + shadows)";
            applyTier(static_cast<QualityTier>(static_cast<int>(tier_) + 1), why, p95);
            return true;
        }
        return false;
    }

    unhealthySamples_ = 0;
    if (comfortable && thermal_ <= ThermalState::Fair) {
        ++healthySamples_;
        if (healthySamples_ >= recoverySamplesRequired && recoverDwelled && tier_ > QualityTier::Max) {
            applyTier(static_cast<QualityTier>(static_cast<int>(tier_) - 1), "recovered: sustained headroom", p95);
            return true;
        }
    } else {
        healthySamples_ = 0;
    }
    return false;
}

void AdaptiveQualityGovernor::forceTier(QualityTier tier, const char* reason) {
    applyTier(tier, reason != nullptr ? reason : "forced", probe_.p95Ms());
}

std::string AdaptiveQualityGovernor::statusLine() const {
    std::ostringstream os;
    os.setf(std::ios::fixed);
    os.precision(1);
    os << qualityTierName(tier_) << " | p95 " << probe_.p95Ms() << "ms"
       << " (budget " << frameBudgetMs() << "ms)"
       << " | thermal " << thermalStateName(thermal_)
       << " | headroom " << (headroom_ * 100.0f) << "%"
       << " | " << performanceBottleneckName(bottleneck_)
       << " | scale " << (scalers_.renderScale * 100.0f) << "%"
       << " | shadows " << scalers_.shadowDistanceMeters << "m"
       << " | animLOD " << scalers_.animationLod
       << " | particles " << (scalers_.particleDensity * 100.0f) << "%"
       << " | target " << scalers_.targetFps << "fps";
    return os.str();
}

} // namespace sakura
