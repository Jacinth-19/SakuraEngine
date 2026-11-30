#pragma once

#include "sakura/engine/BinaryContainerWriter.hpp"
#include "sakura/engine/SmtpMailTransport.hpp"


#include "sakura/core/Math.hpp"
#include "sakura/core/Scene.hpp"
#include "sakura/engine/AnimStateMachine.hpp"
#include "sakura/engine/AssetPackaging.hpp"
#include "sakura/engine/ECSAnimation.hpp"
#include "sakura/engine/GameplayInput.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace sakura {

// ============================================================================
// 1. Humanoid Animation Retargeter (Unity Avatar / VRM Humanoid Bone Retargeting)
// ============================================================================
struct HumanoidRigProfile {
    std::string rigName = "Victoria_Standard_162cm";
    float hipHeightMeters = 0.88f;
    float armSpanScale = 1.0f;
    float strideScale = 1.0f;
    float shoulderAPoseOffsetRad = 0.0f; // A-pose <-> T-pose retarget compensation
    float spineFlexibility = 1.0f;
    std::unordered_map<std::string, std::string> boneAliases; // e.g. mixamorig:Hips -> hips

    static HumanoidRigProfile makeVictoriaStandard();
    static HumanoidRigProfile makeTallSamuraiBoss();
    static HumanoidRigProfile makeCompactChibiSpirit();
    static HumanoidRigProfile makeMixamoExternalRig();
};

class HumanoidAnimRetargeter {
public:
    // Retargets a HumanoidPoseSample authored on `sourceRig` cleanly onto `targetRig`,
    // scaling hip translation & root motion by leg-length ratio (foot-skate prevention!)
    // and compensating T-pose / A-pose shoulder rest offsets & spine flexibility!
    static HumanoidPoseSample retargetPose(const HumanoidPoseSample& sourcePose,
                                           const HumanoidRigProfile& sourceRig,
                                           const HumanoidRigProfile& targetRig) noexcept;

    static std::string resolveCanonicalBone(const HumanoidRigProfile& rig,
                                            const std::string& rawBoneName);
};

// ============================================================================
// 2. Cross-Device & Accessibility Input Retargeter
// ============================================================================
enum class InputDeviceProfile : std::uint8_t {
    KeyboardAndMouse = 0,
    XboxController = 1,
    PlayStationDualSense = 2,
    NintendoSwitchPro = 3,
    OneHandedAccessibility = 4,
    TouchVirtualPad = 5,
};

const char* inputDeviceProfileName(InputDeviceProfile profile) noexcept;

struct RetargetedMoveOutput {
    Vec2 worldMoveXZ{0.0f, 0.0f};
    Vec2 lookDelta{0.0f, 0.0f};
    bool jumpPressed = false;
    bool lightAttackPressed = false;
    bool heavySlashPressed = false;
    bool dashPressed = false;
    bool lockOnToggled = false;
    bool burstUltimatePressed = false;
};

class InputRetargeter {
public:
    InputDeviceProfile activeProfile = InputDeviceProfile::KeyboardAndMouse;
    bool swapConfirmCancel = false; // Japanese / Switch East-Confirm vs Western South-Confirm
    bool invertLookY = false;
    float stickResponseExponent = 1.35f;
    float cameraRigYawRadians = 0.0f;

    // Auto-detects active hardware profile from last pressed input or applies chosen override,
    // and retargets stick/WASD axes into camera-relative world space + semantic actions!
    RetargetedMoveOutput evaluate(const GameplayInputSystem& input);

    // Returns human-friendly prompt glyph for HUD & tutorials (e.g. "[Space]", "(A)", "[Cross]", "(B)")
    std::string promptGlyphForAction(const std::string& actionName) const;
    void applyProfileToInputSystem(GameplayInputSystem& input) const;
};

// ============================================================================
// 3. Multi-Track Timeline Sequencer (Cutscenes, Boss Intros, VFX & Shader Cues)
// ============================================================================
enum class TimelineTrackType : std::uint8_t {
    CameraShot = 0,
    CharacterAnimation = 1,
    AaaVfxTrigger = 2,
    AudioAndLipSync = 3,
    MaterialProperty = 4,
};

const char* timelineTrackTypeName(TimelineTrackType t) noexcept;

struct TimelineClip {
    std::string label = "Intro_WideShot";
    float startTime = 0.0f;
    float duration = 2.0f;
    std::string payloadName;     // Anim state, VFX preset, Audio cue, or Shader property
    Vec4 startValue{0.0f, 0.0f, 0.0f, 1.0f};
    Vec4 endValue{1.0f, 1.0f, 1.0f, 1.0f};
};

struct TimelineTrack {
    std::string name = "Director Camera";
    TimelineTrackType type = TimelineTrackType::CameraShot;
    bool muted = false;
    std::vector<TimelineClip> clips;
};

struct TimelineEvaluatedFrame {
    bool hasCameraOverride = false;
    Vec3 cameraPos{0.0f, 1.6f, 4.0f};
    Vec3 cameraTarget{0.0f, 1.3f, 0.0f};
    std::string activeAnimClip;
    std::vector<std::string> triggeredVfxThisStep;
    std::string activeDialogueCue;
    float evaluatedShaderFloat = 0.0f;
};

class TimelineSequencer {
public:
    std::string sequenceName = "ShrineBossIntro_Cutscene";
    float durationSeconds = 8.0f;
    float playheadSeconds = 0.0f;
    bool playing = false;
    bool looping = true;
    std::vector<TimelineTrack> tracks;

    static TimelineSequencer makeShrineBossIntroPreset();

    TimelineEvaluatedFrame step(float dtSeconds);
    TimelineEvaluatedFrame scrubTo(float timeSeconds);
};

// ============================================================================
// 4. GTA VI-Inspired Living World NPC AI System
//    (24h Circadian Schedules + Vision/Acoustic Perception + Utility/GOAP +
//     Social Panic/Curiosity Contagion + RVO Crowd Steering + Gaze/Flinch)
// ============================================================================
enum class GtaNpcArchetype : std::uint8_t {
    ShrineMaiden = 0,
    StreetMerchant = 1,
    TownGuard = 2,
    CuriousTourist = 3,
    WanderingRonin = 4,
};

enum class GtaNpcEmotionState : std::uint8_t {
    CalmRoutine = 0,
    SocialChatting = 1,
    CuriousObserving = 2,
    RecordingOrPointing = 3, // GTA VI trademark onlooker reaction!
    StartledFlinch = 4,
    PanickedFleeing = 5,
    AlertConfronting = 6,
};

const char* gtaNpcArchetypeName(GtaNpcArchetype a) noexcept;
const char* gtaNpcEmotionName(GtaNpcEmotionState s) noexcept;

struct WorldStimulusEvent {
    enum class Kind : std::uint8_t {
        KatanaSlash = 0,
        ExplosionShockwave = 1,
        VfxSpectacle = 2,
        FriendlyGreeting = 3,
        RainStarted = 4
    };
    Kind kind = Kind::KatanaSlash;
    Vec3 position{0.0f, 0.0f, 0.0f};
    float acousticRadius = 12.0f;
    float threatLevel = 0.75f; // [0..1]
};

struct LivingWorldNpc {
    std::uint32_t id = 0;
    std::string name = "Miko_Aoi";
    GtaNpcArchetype archetype = GtaNpcArchetype::ShrineMaiden;
    GtaNpcEmotionState emotion = GtaNpcEmotionState::CalmRoutine;

    Vec3 position{0.0f, 0.0f, 0.0f};
    Vec3 velocity{0.0f, 0.0f, 0.0f};
    Vec3 forward{0.0f, 0.0f, 1.0f};
    Vec3 gazeTarget{0.0f, 1.5f, 0.0f};

    // 24h Circadian anchors
    Vec3 homeAnchor{-4.0f, 0.0f, -3.0f};
    Vec3 workAnchor{2.5f, 0.0f, -1.5f};
    Vec3 leisureAnchor{0.8f, 0.0f, 2.2f};
    Vec3 shelterAnchor{-2.5f, 0.0f, -4.2f};

    // Perception & Utility Brain meters [0..1]
    float fearLevel = 0.0f;
    float curiosityLevel = 0.15f;
    float socialEnergy = 0.65f;
    float flinchTimer = 0.0f;
    Vec3 lastKnownThreatPos{0.0f, 0.0f, 0.0f};

    std::string activeGoapGoal = "PerformDailyDuty";
    std::string activeBarkText = "The cherry blossoms are peaceful today.";
};

// GTA VI-style witness / wanted escalation. Crimes are only known to the authorities when a
// living NPC actually witnesses them, exactly the "witness-then-report" loop Rockstar described.
struct CrimeReport {
    Vec3 position{0.0f, 0.0f, 0.0f};
    std::uint32_t witnessId = 0u;
    std::string witnessName;
    float severity = 0.0f;       // [0..1] how serious the witnessed act was
    float secondsAgo = 0.0f;
    bool calledAuthorities = false; // witness reached for a phone / shrine sentinel
    std::string suspectDescription = "Pink kimono, drawn katana"; // modular suspect profile tokens
};

// ============================================================================
// 4b. CCTV cameras & alarm panels -- crime sources that do not need an NPC
//     witness in the street. A camera inside its cone files a report with its
//     own label; a tripped alarm dispatches responders without any witness at
//     all. Both feed the same CrimeReport ledger as a living NPC.
// ============================================================================
enum class CctvState : std::uint8_t {
    Online = 0,     // powered, not yet recording this incident
    Recording = 1,  // rolling, footage timer running
    Degraded = 2,   // powered but low confidence (rain / signal loss)
    Offline = 3,    // shot out / unplugged: sees nothing
    Count = 4
};

const char* cctvStateName(CctvState state) noexcept;

struct CctvCamera {
    std::uint32_t id = 0u;
    std::string label = "Cam_Torii_Gate";
    Vec3 position{0.0f, 3.1f, 0.0f};
    Vec3 forward{0.0f, -0.30f, 1.0f};
    float fovDegrees = 68.0f;
    float rangeMeters = 24.0f;
    CctvState state = CctvState::Recording;
    float recordedSeconds = 0.0f;   // accumulated footage for this shift
    std::uint32_t sightings = 0u;   // incidents this camera has filed

    bool seesPoint(const Vec3& worldPoint) const noexcept;
};

struct AlarmPanel {
    std::uint32_t id = 0u;
    std::string label = "Alarm_Shrine_Vault";
    Vec3 position{0.0f, 0.0f, 0.0f};
    float triggerRadiusMeters = 6.0f;
    bool armed = true;
    bool triggered = false;
    float sirenSeconds = 0.0f;      // counts down from sirenDurationSeconds
    float sirenDurationSeconds = 18.0f;
    int dispatchStars = 3;          // wanted stars this panel calls in on trip
    std::uint32_t tripCount = 0u;
};

struct SurveillanceEvent {
    enum class Kind : std::uint8_t { CctvSighting = 0, AlarmTrip = 1 };
    Kind kind = Kind::CctvSighting;
    Vec3 position{0.0f, 0.0f, 0.0f};
    std::uint32_t sourceId = 0u;
    std::string sourceLabel;
    float confidence = 1.0f;        // [0..1] degraded cameras are lower
    float severity = 0.5f;          // maps into CrimeReport::severity
    bool dispatchesResponders = false;
    std::string suspectDescription = "Pink kimono, drawn katana";
};

class SurveillanceNetwork {
public:
    std::uint32_t installCamera(const std::string& label, Vec3 position, Vec3 forward,
                                float fovDegrees = 68.0f, float rangeMeters = 24.0f);
    std::uint32_t installAlarm(const std::string& label, Vec3 position,
                               float triggerRadiusMeters = 6.0f, int dispatchStars = 3);

    bool setCameraState(std::uint32_t cameraId, CctvState state);
    bool armAlarm(std::uint32_t alarmId, bool armed);
    bool triggerAlarm(std::uint32_t alarmId);   // manual pull station / door contact

    // Sightings by every online camera whose cone covers `crimePos`.
    std::vector<SurveillanceEvent> observeCrime(const Vec3& crimePos, float severity) const;
    // Any armed panel within radius of `worldPos` trips; returns the events raised.
    std::vector<SurveillanceEvent> tripAlarmsNear(const Vec3& worldPos);

    // Advances footage, siren countdown and re-arming.
    void update(float dtSeconds);

    const std::vector<CctvCamera>& cameras() const noexcept { return cameras_; }
    std::vector<CctvCamera>& camerasMut() noexcept { return cameras_; }
    const std::vector<AlarmPanel>& alarms() const noexcept { return alarms_; }
    std::vector<AlarmPanel>& alarmsMut() noexcept { return alarms_; }

    std::uint32_t onlineCameraCount() const noexcept;
    std::uint32_t activeAlarmCount() const noexcept;
    const std::vector<SurveillanceEvent>& eventLog() const noexcept { return eventLog_; }
    void clearEventLog() { eventLog_.clear(); }

    // Installs the four-camera + two-panel set the shrine plaza ships with.
    void installDefaultShrineTownGrid();

private:
    std::vector<CctvCamera> cameras_{};
    std::vector<AlarmPanel> alarms_{};
    std::vector<SurveillanceEvent> eventLog_{};
    std::uint32_t nextCameraId_{1u};
    std::uint32_t nextAlarmId_{1u};
};

class GtaViNpcSystem {
public:
    float timeOfDayHours = 16.5f; // [0..24), e.g. 16.5 = 4:30 PM Golden Hour
    bool isRaining = false;
    float wantedDecayPerSecond = 0.055f; // stars cool down when nobody keeps calling it in

    void populateDefaultShrineTownPlaza();
    std::uint32_t spawnNpc(const std::string& name, GtaNpcArchetype archetype, Vec3 startPos);
    void broadcastStimulus(const WorldStimulusEvent& ev);

    // Advances schedules, perception cones, social panic/curiosity contagion, GOAP selection & RVO steering!
    void update(float dtSeconds, Vec3 playerWorldPos, bool playerWeaponDrawn = false);

    // Generates stylized color-coded humanoid proxy meshes so every Living NPC renders visibly in 3D!
    std::vector<MeshData> buildDebugCrowdMeshes() const;

    const std::vector<LivingWorldNpc>& npcs() const noexcept { return npcs_; }
    std::vector<LivingWorldNpc>& npcsMut() noexcept { return npcs_; }

    // --- Witness / wanted escalation (GTA VI parity) ---
    // Explicit "someone saw it and called it in" report, used by gameplay code and the editor.
    std::uint32_t reportCrime(const Vec3& crimePos, std::uint32_t witnessId, float severity);
    int wantedLevel() const noexcept { return wantedLevel_; }              // 0..5 stars
    bool policeResponding() const noexcept { return policeResponseTimer_ > 0.0f; }
    float policeResponseTimer() const noexcept { return policeResponseTimer_; }
    std::size_t witnessCount() const noexcept { return witnessReports_.size(); }
    const std::vector<CrimeReport>& crimeReports() const noexcept { return witnessReports_; }
    Vec3 lastCrimeScene() const noexcept { return lastCrimeScene_; }

    // --- CCTV / alarm crime sources ---
    SurveillanceNetwork& surveillance() noexcept { return surveillance_; }
    const SurveillanceNetwork& surveillance() const noexcept { return surveillance_; }
    // Files every camera sighting and alarm trip at `crimePos` through the same
    // witness ledger. Returns how many new reports were created.
    std::uint32_t reportSurveilledCrime(const Vec3& crimePos, float severity);

private:
    Vec3 scheduledTargetFor(const LivingWorldNpc& npc) const noexcept;
    std::vector<LivingWorldNpc> npcs_;
    std::uint32_t nextNpcId_ = 1u;
    std::vector<CrimeReport> witnessReports_;
    SurveillanceNetwork surveillance_{};
    Vec3 lastCrimeScene_{0.0f, 0.0f, 0.0f};
    int wantedLevel_ = 0;
    float policeResponseTimer_ = 0.0f;
    float wantedHeat_ = 0.0f; // continuous accumulator that maps onto the 0..5 star ladder
};

// ============================================================================
// 5. Crash Detection, Watchdog & Email Crash Report Dispatcher
// ============================================================================
struct CrashDiagnosticReport {
    std::string reportId;
    std::string timestampUtc;
    std::string faultReason = "Manual Diagnostic Snapshot";
    std::string activeSceneName = "SakuraTwilightShrine";
    std::string rendererBackend = "Vulkan 1.3 + AgX Software Hybrid";
    std::string platformSummary = "Linux x86_64 (C++20)";
    double lastFrameMs = 16.6;
    std::vector<std::string> stackFrames;
    std::vector<std::string> recentConsoleLogs;
    std::string savedJsonPath;
};

struct EmailDispatchResult {
    bool queuedOrSent = false;
    std::string transportUsed; // "SMTP-Socket", "Outbox-RFC5322-EML", or "mailto-URI"
    std::string outboxFilePath;
    std::string mailtoUri;
    std::string statusMessage;
};

class CrashReporterSystem {
public:
    std::string supportRecipientEmail = "crash-reports@sakuraengine.dev";
    std::string smtpServerHost = "smtp.sakuraengine.dev";
    int smtpServerPort = 587;
    // Real submission settings (v0.9.0). Empty credentials => AUTH is skipped, and the
    // mailer degrades to the `.eml` outbox when no `openssl` CLI is available.
    std::string smtpUsername = "crash-bot@sakuraengine.dev";
    std::string smtpPassword{};
    std::string smtpFromAddress = "noreply@sakuraengine.dev";
    SmtpSecurity smtpSecurity = SmtpSecurity::StartTls;
    int smtpTimeoutMs = 5000;
    bool autoCaptureOnSignal = true;
    float hangWatchdogThresholdSec = 5.0f;

    // Installs POSIX signal handlers (SIGSEGV/SIGABRT/SIGFPE/SIGILL) + std::set_terminate
    void installProcessHandlers(const std::string& outputDir = "build/crash_reports");
    void heartbeatFrame(double frameMs, const std::string& activeScene);

    // Captures live stacktrace (execinfo backtrace), engine state & console tail to JSON on disk!
    CrashDiagnosticReport captureReport(const std::string& reason,
                                        const std::string& activeScene = "SakuraTwilightShrine",
                                        double lastFrameMs = 16.6);

    // Formats RFC-5322 MIME email report, writes `.eml` spool to outbox, builds `mailto:` URI,
    // and optionally attempts non-blocking SMTP submission!
    EmailDispatchResult sendCrashReportEmail(const CrashDiagnosticReport& report,
                                             const std::string& recipientOverride = {},
                                             const std::string& userDescription = {},
                                             bool attemptNetworkSmtp = false) const;

    // Transcript of the most recent SMTP attempt (password redacted), for the editor
    // diagnostics page and for post-mortem auditing of delivery failures.
    const SmtpDeliveryReport& lastSmtpDelivery() const noexcept { return lastSmtpDelivery_; }

    const std::vector<CrashDiagnosticReport>& capturedReports() const noexcept { return history_; }

private:
    std::string reportDirectory_ = "build/crash_reports";
    double lastHeartbeatMs_ = 16.6;
    std::string currentScene_ = "SakuraTwilightShrine";
    std::vector<CrashDiagnosticReport> history_;
    mutable SmtpDeliveryReport lastSmtpDelivery_{};
};

// ============================================================================
// 6. Defold `Bob`-Inspired Multi-Platform Bundler + LiveUpdate Split Archives
// ============================================================================
enum class TargetBuildPlatform : std::uint8_t {
    Windows_x86_64 = 0,
    Linux_x86_64 = 1,
    macOS_Universal2 = 2,
    Web_HTML5_WASM = 3,
    Android_arm64 = 4,
    iOS_arm64 = 5,
    // Console targets exist so the bundler emits a submission-ready descriptor and
    // asset payload. The executable itself must be linked against the vendor SDK,
    // which is under NDA and cannot be present in this repository.
    PlayStation5 = 6,
    XboxSeriesXS = 7,
    Switch2 = 8,
};

const char* targetBuildPlatformName(TargetBuildPlatform p) noexcept;
const char* targetBuildBinaryFilename(TargetBuildPlatform p, const std::string& appTitle) noexcept;

struct DefoldBundleConfig {
    std::string projectTitle = "SakuraShrineArena";
    std::string bundleIdentifier = "com.sakuraengine.shrinearena";
    std::string version = "0.8.0";
    TargetBuildPlatform platform = TargetBuildPlatform::Linux_x86_64;
    bool stripDebugSymbols = true;
    bool compressTexturesAstcOrBc7 = true;
    bool enableLiveUpdateSplitArchive = true; // Defold LiveUpdate streaming pack!
    // Root scanned for content. Relative paths keep their prefix in the resource graph, so a
    // test can point this at a scratch directory instead of the repository's assets/.
    std::string assetSourceRoot = "assets";
    std::vector<std::string> liveUpdateExcludedPrefixes = {"assets/dialogue/", "assets/textures/vfx/"};
    // Mobile packaging inputs. Signing material is optional: without it the APK is
    // produced unsigned and the report says so instead of pretending it installs.
    std::string nativeLibraryPath{};        // e.g. build/android/libmain.so
    std::string androidPrivateKeyPemPath{}; // PEM RSA/EC key
    std::string androidCertificatePemPath{};// matching PEM certificate
    std::string iosExecutablePath{};        // Mach-O from an Xcode build
    std::string iosProvisioningProfilePath{};
    int versionCode = 1;
};

// HTML5 export detail: the shell is real WebGPU boot code; the engine binary is a
// separate Emscripten build product that this repository does not contain.
struct WebGpuExportInfo {
    bool wroteShell = false;
    bool engineWasmPresent = false;
    std::string shellPath{};
    std::string featureManifestPath{};
    std::vector<std::string> requiredBrowserFeatures{}; // navigator.gpu + limits we rely on
    std::string note{};
};

// Console export detail: descriptors + asset packs are produced; the executable is not.
struct ConsoleExportInfo {
    bool wroteSubmissionDescriptor = false;
    bool executableProduced = false;
    std::string vendorSdkName{};
    std::string descriptorPath{};
    std::string note{};
};

struct DefoldBundleReport {
    bool succeeded = false;
    WebGpuExportInfo web{};
    ConsoleExportInfo console{};
    // Installable mobile artifacts (v0.9.0). `apk`/`ipa` are empty for desktop and web
    // targets. `installabilityNote` states exactly what a device will do with them.
    MobilePackagingResult apk{};
    MobilePackagingResult ipa{};
    TargetBuildPlatform platform = TargetBuildPlatform::Linux_x86_64;
    std::string outputDirectory;
    std::string gameProjectManifestPath;
    std::string coreArchivePath;
    std::string liveUpdateArchivePath;
    // Defold-parity content addressing: `game.graph.json` lists every resource with its
    // SHA-1 hex digest, and `liveupdate.game.dmanifest` carries the excluded-resource
    // list that the published (downloadable) archive ships.
    std::string resourceGraphPath;
    std::string liveUpdateManifestPath;
    std::size_t graphResourceCount = 0u;
    std::string mountName;   // liveupdate.add_mount(name, uri, priority)
    int mountPriority = 0;
    std::size_t coreAssetCount = 0;
    std::size_t liveUpdateAssetCount = 0;
    std::uint64_t totalBytesWritten = 0;
    std::string summaryLog;
};

class DefoldPlatformBundler {
public:
    static DefoldBundleReport buildPlatformBundle(const DefoldBundleConfig& cfg,
                                                  const std::string& buildRootDir = "build/bundles");
};

// ============================================================================
// 7. External Script IDE Launcher, Scene Lifecycle/Presets & Editor Preferences
// ============================================================================
enum class ExternalIdeKind : std::uint8_t {
    VSCode = 0,        // code -g "{file}:{line}"
    Cursor = 1,        // cursor -g "{file}:{line}"
    CLion = 2,         // clion --line {line} "{file}"
    NeovimTerminal = 3,// nvim +{line} "{file}"
    SublimeText = 4,   // subl "{file}:{line}"
    CustomCommand = 5,
};

const char* externalIdeKindName(ExternalIdeKind k) noexcept;

struct EditorPreferences {
    int uiThemeIndex = 0; // 0 = Godot-Minimal Dark, 1 = Unity Charcoal, 2 = Daylight Clean
    ExternalIdeKind externalIde = ExternalIdeKind::VSCode;
    std::string customIdeCommand = "code -g \"{file}:{line}\"";
    Vec4 selectionOutlineColor{1.0f, 0.55f, 0.10f, 1.0f}; // Unity #FF8C1A Orange!
    float selectionOutlineThickness = 2.5f;
    float assetThumbnailSize = 86.0f;
    bool showGridInViewport = true;
    bool clearConsoleOnPlay = false;
    bool collapseDuplicateLogs = true;
    float autoSaveMinutes = 5.0f;
    std::string editorLocale = "en";

    bool saveYaml(const std::string& path = "assets/editor_preferences.yaml") const;
    bool loadYaml(const std::string& path = "assets/editor_preferences.yaml");
};

class ExternalIdeLauncher {
public:
    static std::string buildLaunchCommand(const EditorPreferences& prefs,
                                          const std::string& filePath,
                                          int lineNumber = 1);

    // Spawns external IDE asynchronously (or logs exact command cleanly in headless CI/sandbox!)
    static bool openScriptInIde(const EditorPreferences& prefs,
                                const std::string& filePath,
                                int lineNumber,
                                std::string* outStatusMsg = nullptr);
};

enum class ScenePresetId : std::uint8_t {
    SakuraTwilightShrine = 0,
    SciFiNeonCyberLab = 1,
    SunsetBossDuelArena = 2,
    LivingTownNpcPlaza = 3,
    CleanStudioSandbox = 4,
};

const char* scenePresetName(ScenePresetId id) noexcept;
const char* scenePresetDescription(ScenePresetId id) noexcept;

struct ManagedSceneEntry {
    std::string name;
    std::string filePath;
    ScenePresetId presetOrigin = ScenePresetId::SakuraTwilightShrine;
    int skyMood = 0;
    bool sunFlareEnabled = true;
};

class ScenePresetManager {
public:
    ScenePresetManager();

    void scanOrInitScenes(const std::string& scenesDir = "assets/scenes");
    bool createSceneFromPreset(const std::string& sceneName,
                               ScenePresetId preset,
                               ECSWorld& outEcs,
                               int& outSkyMood,
                               bool& outSunFlareEnabled);
    bool deleteScene(const std::string& sceneName);
    const std::vector<ManagedSceneEntry>& scenes() const noexcept { return scenes_; }

private:
    std::string scenesDir_ = "assets/scenes";
    std::vector<ManagedSceneEntry> scenes_;
};

} // namespace sakura
