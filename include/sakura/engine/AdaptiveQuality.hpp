#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace sakura {

// ============================================================================
// 1. Quality Ladder & Scalers
//    Modelled on the Call of Duty: Mobile / TiMi "scalable pipeline + Adaptive
//    Performance" approach: degrade fast, recover slowly, and never let a tier
//    change reload assets. Characters stay on the full path at every tier; only
//    environment-side knobs (resolution, shadows, foliage, particles) move.
// ============================================================================
enum class QualityTier : std::uint8_t {
    Max = 0,      // flagship: full post stack, 3 cascades, 80 m shadows
    High = 1,
    Medium = 2,
    Low = 3,
    Critical = 4, // thermal emergency: baked shadows only, 30 fps ceiling
    Count = 5
};

const char* qualityTierName(QualityTier tier) noexcept;

enum class ThermalState : std::uint8_t {
    Nominal = 0,
    Fair = 1,
    Serious = 2,
    Critical = 3,
    Count = 4
};

const char* thermalStateName(ThermalState state) noexcept;

enum class PerformanceBottleneck : std::uint8_t {
    Unknown = 0,
    CpuBound = 1,
    GpuBound = 2,
    FrameRateCapped = 3
};

const char* performanceBottleneckName(PerformanceBottleneck bottleneck) noexcept;

struct QualityScalers {
    float renderScale = 1.0f;            // internal resolution multiplier
    bool supersample2x = true;           // 2x2 SSAA (first thing to go on mobile)
    float shadowDistanceMeters = 80.0f;  // CoD Mobile ships 80 m -> 50 m under pressure
    int cascadeCount = 3;
    float foliageLodBias = 0.0f;         // 0.0 = authored LOD0, 0.8 pushes LODs out
    int animationLod = 0;                // 0 = every frame, 1 = every 2nd, 2 = every 3rd
    float particleDensity = 1.0f;
    float vfxOverdrawBudget = 1.0f;      // billboard layer budget for the VFX compositor
    bool postProcessEnabled = true;
    bool hairSpringsEnabled = true;      // jiggle bones off on the lowest tier
    int targetFps = 60;
};

// Monotonic ladder: every value is <= the tier above it.
const QualityScalers& scalersForTier(QualityTier tier) noexcept;

// ============================================================================
// 2. Frame-Time Probe (p95, not mean: single spikes must not move the tier)
// ============================================================================
class FrameTimeProbe {
public:
    explicit FrameTimeProbe(std::size_t capacity = 120u) : capacity_(capacity == 0u ? 1u : capacity) {}

    void push(double frameMs);
    void clear();

    std::size_t sampleCount() const noexcept { return samples_.size(); }
    double p95Ms() const;
    double meanMs() const;
    double maxMs() const;
    double lastMs() const noexcept { return samples_.empty() ? 0.0 : samples_.back(); }

private:
    std::size_t capacity_;
    std::deque<double> samples_;
};

// ============================================================================
// 3. Tier-Switch Bookkeeping
// ============================================================================
struct QualityTierTransition {
    QualityTier from = QualityTier::Max;
    QualityTier to = QualityTier::Max;
    double atSeconds = 0.0;
    double frameP95Ms = 0.0;
    ThermalState thermal = ThermalState::Nominal;
    PerformanceBottleneck bottleneck = PerformanceBottleneck::Unknown;
    std::string reason;
};

// ============================================================================
// 4. Adaptive Quality Governor
//    - proactive: drops a tier on "throttling imminent" or a rising thermal
//      trend with shrinking headroom, before the OS starts clamping clocks
//    - asymmetric hysteresis: degrade after sustained p95 misses, recover one
//      tier at a time after a much longer calm window
//    - bottleneck aware: GPU pressure spends resolution/shadow/foliage budget,
//      CPU pressure spends animation-LOD/particle budget first
// ============================================================================
class AdaptiveQualityGovernor {
public:
    // --- policy knobs ---
    bool enabled = true;
    float minDwellSeconds = 5.0f;         // never change tier faster than this
    float recoveryDwellSeconds = 10.0f;   // ...and recovery waits twice as long
    float degradeFrameRatio = 1.15f;      // p95 > budget * this  => degrade
    float recoverFrameRatio = 0.70f;      // p95 < budget * this  => recovery candidate
    int degradationSamplesRequired = 2;   // consecutive evaluations to confirm heat
    int recoverySamplesRequired = 3;
    float thermalTrendThreshold = 0.05f;  // deg/s of "getting hotter"
    float thermalHeadroomFloor = 0.70f;   // proactive degrade below this headroom
    double evaluationIntervalSeconds = 0.5;

    explicit AdaptiveQualityGovernor(QualityTier startTier = QualityTier::Max);

    void reset(QualityTier startTier = QualityTier::Max, double startSeconds = 0.0);

    // Per-frame bookkeeping (call every rendered frame, even while paused).
    void beginFrame();
    void endFrame(double frameMs);

    // Sensors. `headroom01` is the platform's GPU/CPU headroom estimate (1 = idle,
    // 0 = saturated). `trendCelsiusPerSecond` is the temperature slope, the leading
    // indicator CoD Mobile acts on before the throttle warning fires.
    void notifyThermal(ThermalState state, float headroom01, float trendCelsiusPerSecond);
    void setBottleneck(PerformanceBottleneck bottleneck);

    // Evaluates the ladder. Returns true when the tier changed this call.
    bool update(float deltaSeconds);

    // Manual override (debug console, device-farm runs, cinematic mode).
    void forceTier(QualityTier tier, const char* reason = nullptr);

    QualityTier tier() const noexcept { return tier_; }
    const QualityScalers& scalers() const noexcept { return scalers_; }
    ThermalState thermalState() const noexcept { return thermal_; }
    PerformanceBottleneck bottleneck() const noexcept { return bottleneck_; }
    float headroom() const noexcept { return headroom_; }
    float thermalTrend() const noexcept { return thermalTrend_; }
    double elapsedSeconds() const noexcept { return elapsedSeconds_; }

    const FrameTimeProbe& probe() const noexcept { return probe_; }
    double frameBudgetMs() const noexcept;
    bool isThrottling() const noexcept { return thermal_ >= ThermalState::Serious; }

    // Animation LOD: true when the rig/AI should be stepped on this frame index.
    bool shouldStepAnimation(std::uint64_t frameIndex) const noexcept;
    float particleDensity() const noexcept { return scalers_.particleDensity; }

    const std::vector<QualityTierTransition>& transitions() const noexcept { return transitions_; }
    std::string statusLine() const;

    // Frames the governor analyses per second (updates, not renders).
    std::uint32_t tierChanges() const noexcept { return static_cast<std::uint32_t>(transitions_.size()); }
    std::uint64_t frameIndex() const noexcept { return frameIndex_; }
    std::uint32_t degradeCount() const noexcept { return degrades_; }
    std::uint32_t recoverCount() const noexcept { return recovers_; }

private:
    void applyTier(QualityTier next, const std::string& reason, double p95);

    QualityTier tier_ = QualityTier::Max;
    QualityScalers scalers_{};
    FrameTimeProbe probe_{};
    ThermalState thermal_ = ThermalState::Nominal;
    PerformanceBottleneck bottleneck_ = PerformanceBottleneck::Unknown;
    float headroom_ = 1.0f;
    float thermalTrend_ = 0.0f;

    double elapsedSeconds_ = 0.0;
    double lastTierChangeSeconds_ = -1000.0;
    double recoveryAnchorSeconds_ = 0.0; // last change or boot: recovery dwell counts from here
    double lastEvaluationSeconds_ = 0.0;
    int unhealthySamples_ = 0;
    int healthySamples_ = 0;

    std::vector<QualityTierTransition> transitions_{};
    std::uint32_t degrades_ = 0;
    std::uint32_t recovers_ = 0;
    std::uint64_t frameIndex_ = 0u;
};

} // namespace sakura
