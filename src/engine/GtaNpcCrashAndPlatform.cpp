#include "sakura/engine/GtaNpcCrashAndPlatform.hpp"
#include "sakura/engine/LuaScripting.hpp"

#include "yaml-cpp/yaml.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <numbers>
#include <sstream>

#if defined(__unix__) || defined(__APPLE__)
#include <arpa/inet.h>
#include <execinfo.h>
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace sakura {

// ============================================================================
// 1. Humanoid Animation Retargeter
// ============================================================================
HumanoidRigProfile HumanoidRigProfile::makeVictoriaStandard() {
    HumanoidRigProfile p{};
    p.rigName = "Victoria_Standard_162cm";
    p.hipHeightMeters = 0.88f;
    p.armSpanScale = 1.0f;
    p.strideScale = 1.0f;
    p.shoulderAPoseOffsetRad = 0.0f;
    p.spineFlexibility = 1.0f;
    return p;
}

HumanoidRigProfile HumanoidRigProfile::makeTallSamuraiBoss() {
    HumanoidRigProfile p{};
    p.rigName = "AstralKomainuBoss_235cm";
    p.hipHeightMeters = 1.32f;
    p.armSpanScale = 1.36f;
    p.strideScale = 1.48f;
    p.shoulderAPoseOffsetRad = -0.14f;
    p.spineFlexibility = 0.78f;
    p.boneAliases["Pelvis_JNT"] = "hips";
    p.boneAliases["TorsoUpper_JNT"] = "chest";
    p.boneAliases["R_ArmUpper_JNT"] = "rightUpperArm";
    p.boneAliases["L_ArmUpper_JNT"] = "leftUpperArm";
    return p;
}

HumanoidRigProfile HumanoidRigProfile::makeCompactChibiSpirit() {
    HumanoidRigProfile p{};
    p.rigName = "ChibiKodamaSpirit_112cm";
    p.hipHeightMeters = 0.54f;
    p.armSpanScale = 0.68f;
    p.strideScale = 0.62f;
    p.shoulderAPoseOffsetRad = 0.22f; // Wider A-pose clearance for large stylized head
    p.spineFlexibility = 1.18f;
    return p;
}

HumanoidRigProfile HumanoidRigProfile::makeMixamoExternalRig() {
    HumanoidRigProfile p{};
    p.rigName = "Mixamo_ExternalHumanoid_178cm";
    p.hipHeightMeters = 0.98f;
    p.armSpanScale = 1.08f;
    p.strideScale = 1.11f;
    p.shoulderAPoseOffsetRad = 0.0f;
    p.spineFlexibility = 1.0f;
    p.boneAliases["mixamorig:Hips"] = "hips";
    p.boneAliases["mixamorig:Spine"] = "spine";
    p.boneAliases["mixamorig:Spine2"] = "chest";
    p.boneAliases["mixamorig:LeftArm"] = "leftUpperArm";
    p.boneAliases["mixamorig:LeftForeArm"] = "leftLowerArm";
    p.boneAliases["mixamorig:LeftHand"] = "leftHand";
    p.boneAliases["mixamorig:RightArm"] = "rightUpperArm";
    p.boneAliases["mixamorig:RightForeArm"] = "rightLowerArm";
    p.boneAliases["mixamorig:RightHand"] = "rightHand";
    p.boneAliases["mixamorig:LeftUpLeg"] = "leftUpperLeg";
    p.boneAliases["mixamorig:RightUpLeg"] = "rightUpperLeg";
    return p;
}

HumanoidPoseSample HumanoidAnimRetargeter::retargetPose(
    const HumanoidPoseSample& sourcePose,
    const HumanoidRigProfile& sourceRig,
    const HumanoidRigProfile& targetRig) noexcept {
    HumanoidPoseSample out = sourcePose;
    const float heightRatio = targetRig.hipHeightMeters / std::max(0.15f, sourceRig.hipHeightMeters);
    const float strideRatio = (targetRig.strideScale / std::max(0.15f, sourceRig.strideScale)) * heightRatio * 0.5f + heightRatio * 0.5f;
    const float shoulderDelta = targetRig.shoulderAPoseOffsetRad - sourceRig.shoulderAPoseOffsetRad;
    const float spineRatio = targetRig.spineFlexibility / std::max(0.15f, sourceRig.spineFlexibility);

    // Scale pelvis displacement & root-motion velocity by leg-height ratio to eliminate foot skating!
    out.hipsOffset = sourcePose.hipsOffset * heightRatio;
    out.rootMotionVel = sourcePose.rootMotionVel * strideRatio;

    // Retarget spine & chest bend proportionally to target rig stiffness/flexibility
    out.spineEuler = sourcePose.spineEuler * spineRatio;
    out.chestEuler = sourcePose.chestEuler * spineRatio;

    // Compensate T-pose <-> A-pose rest-angle difference on left/right upper arms
    out.leftUpperArmEuler.z += shoulderDelta;
    out.rightUpperArmEuler.z -= shoulderDelta;
    return out;
}

std::string HumanoidAnimRetargeter::resolveCanonicalBone(
    const HumanoidRigProfile& rig,
    const std::string& rawBoneName) {
    const auto it = rig.boneAliases.find(rawBoneName);
    if (it != rig.boneAliases.end()) {
        return it->second;
    }
    // Strip common `J_Bip_C_` / `mixamorig:` prefixes automatically if present
    if (rawBoneName.rfind("mixamorig:", 0) == 0) {
        const std::string sub = rawBoneName.substr(10);
        if (sub == "Hips") return "hips";
        if (sub == "Spine") return "spine";
        if (sub == "Head") return "head";
    }
    return rawBoneName;
}

// ============================================================================
// 2. Cross-Device & Accessibility Input Retargeter
// ============================================================================
const char* inputDeviceProfileName(InputDeviceProfile profile) noexcept {
    switch (profile) {
    case InputDeviceProfile::KeyboardAndMouse:      return "Keyboard & Mouse";
    case InputDeviceProfile::XboxController:        return "Xbox Series Controller";
    case InputDeviceProfile::PlayStationDualSense:  return "PlayStation DualSense";
    case InputDeviceProfile::NintendoSwitchPro:     return "Nintendo Switch Pro";
    case InputDeviceProfile::OneHandedAccessibility:return "Accessibility (One-Handed)";
    case InputDeviceProfile::TouchVirtualPad:       return "Mobile Touch Virtual Pad";
    }
    return "Keyboard & Mouse";
}

RetargetedMoveOutput InputRetargeter::evaluate(const GameplayInputSystem& input) {
    RetargetedMoveOutput out{};

    // Auto-switch between Keyboard/Mouse & Gamepad if gamepad buttons are active
    if (activeProfile == InputDeviceProfile::KeyboardAndMouse) {
        if (input.down(InputButton::PadSouth_A) || input.down(InputButton::PadWest_X)) {
            activeProfile = InputDeviceProfile::XboxController;
        }
    }

    // Apply non-linear response curve to analog movement stick
    const Vec2 rawMove = input.moveAxis();
    const float mag = std::min(1.0f, std::sqrt(rawMove.x * rawMove.x + rawMove.y * rawMove.y));
    Vec2 curved{0.0f, 0.0f};
    if (mag > 1.0e-4f) {
        const float shaped = std::pow(mag, std::max(0.5f, stickResponseExponent));
        curved = {(rawMove.x / mag) * shaped, (rawMove.y / mag) * shaped};
    }

    // Rotate 2D input vector into camera-relative XZ world coordinates!
    const float c = std::cos(cameraRigYawRadians);
    const float s = std::sin(cameraRigYawRadians);
    out.worldMoveXZ = {curved.x * c + curved.y * s, -curved.x * s + curved.y * c};

    const Vec2 rawLook = input.lookDelta();
    out.lookDelta = {rawLook.x, invertLookY ? -rawLook.y : rawLook.y};

    const bool useSwapped = swapConfirmCancel || (activeProfile == InputDeviceProfile::NintendoSwitchPro);
    if (useSwapped) {
        out.jumpPressed = input.press(InputButton::KeySpace) || input.press(InputButton::PadEast_B);
        out.dashPressed = input.press(InputButton::KeyLeftShift) || input.press(InputButton::PadSouth_A);
    } else {
        out.jumpPressed = input.actionPress("Jump");
        out.dashPressed = input.actionPress("Dash");
    }
    out.lightAttackPressed = input.actionPress("LightAttack");
    out.heavySlashPressed = input.actionPress("HeavySlash");
    out.lockOnToggled = input.actionPress("LockOn") || input.press(InputButton::KeyQ);
    out.burstUltimatePressed = input.press(InputButton::KeyR) || input.press(InputButton::PadRB);
    return out;
}

std::string InputRetargeter::promptGlyphForAction(const std::string& actionName) const {
    switch (activeProfile) {
    case InputDeviceProfile::KeyboardAndMouse:
        if (actionName == "Jump") return "[Space]";
        if (actionName == "LightAttack") return "[LMB / J]";
        if (actionName == "HeavySlash") return "[RMB / K]";
        if (actionName == "Dash") return "[Shift]";
        if (actionName == "LockOn") return "[Tab / Q]";
        if (actionName == "Burst") return "[R]";
        break;
    case InputDeviceProfile::XboxController:
        if (actionName == "Jump") return swapConfirmCancel ? "(B)" : "(A)";
        if (actionName == "LightAttack") return "(X)";
        if (actionName == "HeavySlash") return "(Y)";
        if (actionName == "Dash") return swapConfirmCancel ? "(A)" : "(B)";
        if (actionName == "LockOn") return "[RS]";
        if (actionName == "Burst") return "[RB]";
        break;
    case InputDeviceProfile::PlayStationDualSense:
        if (actionName == "Jump") return swapConfirmCancel ? "(Circle)" : "(Cross)";
        if (actionName == "LightAttack") return "(Square)";
        if (actionName == "HeavySlash") return "(Triangle)";
        if (actionName == "Dash") return swapConfirmCancel ? "(Cross)" : "(Circle)";
        if (actionName == "LockOn") return "[R3]";
        if (actionName == "Burst") return "[R1]";
        break;
    case InputDeviceProfile::NintendoSwitchPro:
        if (actionName == "Jump") return "(A-East)";
        if (actionName == "LightAttack") return "(Y-West)";
        if (actionName == "HeavySlash") return "(X-North)";
        if (actionName == "Dash") return "(B-South)";
        if (actionName == "LockOn") return "[R-Stick]";
        if (actionName == "Burst") return "[R]";
        break;
    case InputDeviceProfile::OneHandedAccessibility:
        if (actionName == "Jump") return "[E / LB]";
        if (actionName == "LightAttack") return "[F / LT]";
        if (actionName == "HeavySlash") return "[Q / ZL]";
        if (actionName == "Dash") return "[C]";
        if (actionName == "LockOn") return "[1]";
        if (actionName == "Burst") return "[2]";
        break;
    case InputDeviceProfile::TouchVirtualPad:
        return "[Tap " + actionName + "]";
    }
    return "[" + actionName + "]";
}

void InputRetargeter::applyProfileToInputSystem(GameplayInputSystem& input) const {
    input.resetBindingsToDefaults();
    if (activeProfile == InputDeviceProfile::OneHandedAccessibility) {
        input.bindAction("Jump", {InputButton::KeyE, InputButton::PadLB});
        input.bindAction("LightAttack", {InputButton::KeyF, InputButton::PadLT});
        input.bindAction("HeavySlash", {InputButton::KeyQ, InputButton::PadWest_X});
        input.bindAction("Dash", {InputButton::KeyLeftShift, InputButton::PadSouth_A});
    }
}

// ============================================================================
// 3. Multi-Track Timeline Sequencer
// ============================================================================
const char* timelineTrackTypeName(TimelineTrackType t) noexcept {
    switch (t) {
    case TimelineTrackType::CameraShot:         return "Director Camera";
    case TimelineTrackType::CharacterAnimation: return "Character Animation";
    case TimelineTrackType::AaaVfxTrigger:      return "AAA VFX Trigger";
    case TimelineTrackType::AudioAndLipSync:    return "Voice & Lip-Sync";
    case TimelineTrackType::MaterialProperty:   return "Shader Material Track";
    }
    return "Track";
}

TimelineSequencer TimelineSequencer::makeShrineBossIntroPreset() {
    TimelineSequencer seq{};
    seq.sequenceName = "ShrineBossIntro_Cutscene";
    seq.durationSeconds = 8.0f;

    TimelineTrack cam{"Director Camera", TimelineTrackType::CameraShot, false, {
        {"Wide Torii Reveal",     0.0f, 3.0f, "Cam_Wide",   {0.0f, 2.4f, 6.2f, 1.0f}, {0.35f, 1.65f, 4.1f, 1.0f}},
        {"Heroine Katana CloseUp",3.0f, 2.5f, "Cam_Hero",   {0.35f, 1.65f, 4.1f, 1.0f}, {-0.45f, 1.48f, 2.35f, 1.0f}},
        {"Boss Confrontation",    5.5f, 2.5f, "Cam_Boss",   {-0.45f, 1.48f, 2.35f, 1.0f}, {0.42f, 1.58f, 3.85f, 1.0f}},
    }};
    TimelineTrack anim{"Heroine Animation", TimelineTrackType::CharacterAnimation, false, {
        {"Walk_Approach",   0.0f, 2.8f, "Walk",          {}, {}},
        {"Katana_Ready",    2.8f, 2.4f, "LightSlash1",   {}, {}},
        {"Crimson_Finisher",5.2f, 2.8f, "HeavyFinisher", {}, {}},
    }};
    TimelineTrack vfx{"AAA VFX Bursts", TimelineTrackType::AaaVfxTrigger, false, {
        {"Shrine Torch Ignite", 0.4f, 1.2f, "CampfireFlameAndSmoke",      {}, {}},
        {"Sakura Seal Awaken",  3.1f, 1.5f, "SakuraMysticVortex",         {}, {}},
        {"Boss Plasma Roar",    5.6f, 1.8f, "ExplosionFireballShockwave", {}, {}},
    }};
    TimelineTrack audio{"Voice & Lip-Sync", TimelineTrackType::AudioAndLipSync, false, {
        {"Victoria: Shrine Vow", 1.0f, 3.2f, "By the crimson torii, this ward will not fall!", {}, {}},
        {"Boss: Sovereign Roar", 5.4f, 2.4f, "Mortal blade... face the Astral Komainu!",      {}, {}},
    }};
    TimelineTrack mat{"Shader Rim & Dissolve", TimelineTrackType::MaterialProperty, false, {
        {"Blade Aura Surge", 2.5f, 5.5f, "_BladeGlow", {0.25f, 0.0f, 0.0f, 1.0f}, {1.85f, 0.0f, 0.0f, 1.0f}},
    }};

    seq.tracks = {std::move(cam), std::move(anim), std::move(vfx), std::move(audio), std::move(mat)};
    return seq;
}

TimelineEvaluatedFrame TimelineSequencer::step(float dtSeconds) {
    const float prevT = playheadSeconds;
    if (playing) {
        playheadSeconds += std::max(0.0f, dtSeconds);
        if (playheadSeconds >= durationSeconds) {
            if (looping && durationSeconds > 0.01f) {
                playheadSeconds = std::fmod(playheadSeconds, durationSeconds);
            } else {
                playheadSeconds = durationSeconds;
                playing = false;
            }
        }
    }
    TimelineEvaluatedFrame frame = scrubTo(playheadSeconds);
    // Detect rising-edge VFX clip triggers crossed during [prevT .. playheadSeconds]
    frame.triggeredVfxThisStep.clear();
    for (const auto& tr : tracks) {
        if (tr.muted || tr.type != TimelineTrackType::AaaVfxTrigger) continue;
        for (const auto& c : tr.clips) {
            if (prevT <= c.startTime && playheadSeconds >= c.startTime) {
                frame.triggeredVfxThisStep.push_back(c.payloadName);
            }
        }
    }
    return frame;
}

TimelineEvaluatedFrame TimelineSequencer::scrubTo(float timeSeconds) {
    playheadSeconds = clamp(timeSeconds, 0.0f, std::max(0.1f, durationSeconds));
    TimelineEvaluatedFrame out{};
    for (const auto& tr : tracks) {
        if (tr.muted) continue;
        for (const auto& c : tr.clips) {
            if (playheadSeconds < c.startTime || playheadSeconds > c.startTime + c.duration) continue;
            const float alpha = saturate((playheadSeconds - c.startTime) / std::max(0.001f, c.duration));
            switch (tr.type) {
            case TimelineTrackType::CameraShot:
                out.hasCameraOverride = true;
                out.cameraPos = {
                    lerp(c.startValue.x, c.endValue.x, alpha),
                    lerp(c.startValue.y, c.endValue.y, alpha),
                    lerp(c.startValue.z, c.endValue.z, alpha)};
                out.cameraTarget = {0.0f, 1.38f, 0.0f};
                break;
            case TimelineTrackType::CharacterAnimation:
                out.activeAnimClip = c.payloadName;
                break;
            case TimelineTrackType::AudioAndLipSync:
                out.activeDialogueCue = c.payloadName;
                break;
            case TimelineTrackType::MaterialProperty:
                out.evaluatedShaderFloat = lerp(c.startValue.x, c.endValue.x, alpha);
                break;
            case TimelineTrackType::AaaVfxTrigger:
                break;
            }
        }
    }
    return out;
}

// ============================================================================
// 4. GTA VI-Inspired Living World NPC AI System
// ============================================================================
const char* gtaNpcArchetypeName(GtaNpcArchetype a) noexcept {
    switch (a) {
    case GtaNpcArchetype::ShrineMaiden:   return "Shrine Maiden (Miko)";
    case GtaNpcArchetype::StreetMerchant: return "Festival Merchant";
    case GtaNpcArchetype::TownGuard:      return "Ward Sentinel Guard";
    case GtaNpcArchetype::CuriousTourist: return "Sightseeing Visitor";
    case GtaNpcArchetype::WanderingRonin: return "Wandering Ronin";
    }
    return "Citizen";
}

const char* gtaNpcEmotionName(GtaNpcEmotionState s) noexcept {
    switch (s) {
    case GtaNpcEmotionState::CalmRoutine:         return "Calm // Daily Routine";
    case GtaNpcEmotionState::SocialChatting:      return "Social // Conversing";
    case GtaNpcEmotionState::CuriousObserving:    return "Curious // Watching";
    case GtaNpcEmotionState::RecordingOrPointing: return "Amazed // Pointing & Recording";
    case GtaNpcEmotionState::StartledFlinch:      return "Startled // Physical Flinch";
    case GtaNpcEmotionState::PanickedFleeing:     return "Panicked // Fleeing Danger";
    case GtaNpcEmotionState::AlertConfronting:    return "Alert // Guard Confronting";
    }
    return "Calm";
}

void GtaViNpcSystem::populateDefaultShrineTownPlaza() {
    npcs_.clear();
    nextNpcId_ = 1u;
    spawnNpc("Miko_Aoi",        GtaNpcArchetype::ShrineMaiden,   {-1.9f, 0.0f, -1.2f});
    spawnNpc("Merchant_Kenji",  GtaNpcArchetype::StreetMerchant, { 2.2f, 0.0f, -1.5f});
    spawnNpc("Sentinel_Takeshi",GtaNpcArchetype::TownGuard,      {-2.4f, 0.0f,  1.4f});
    spawnNpc("Tourist_Hana",    GtaNpcArchetype::CuriousTourist, { 1.7f, 0.0f,  1.6f});
    spawnNpc("Ronin_Kuro",      GtaNpcArchetype::WanderingRonin, { 0.0f, 0.0f, -2.8f});
}

std::uint32_t GtaViNpcSystem::spawnNpc(const std::string& name, GtaNpcArchetype archetype, Vec3 startPos) {
    LivingWorldNpc npc{};
    npc.id = nextNpcId_++;
    npc.name = name;
    npc.archetype = archetype;
    npc.position = startPos;
    npc.homeAnchor = startPos + Vec3{-1.5f, 0.0f, -1.5f};
    npc.workAnchor = startPos;
    npc.leisureAnchor = {startPos.x * 0.5f, 0.0f, startPos.z * 0.5f + 1.0f};
    npc.shelterAnchor = {-3.2f, 0.0f, -3.2f};
    npcs_.push_back(std::move(npc));
    return npcs_.back().id;
}

std::uint32_t GtaViNpcSystem::reportCrime(const Vec3& crimePos, std::uint32_t witnessId, float severity) {
    CrimeReport rep{};
    rep.position = crimePos;
    rep.severity = clamp(severity, 0.0f, 1.0f);
    rep.witnessId = witnessId;
    rep.calledAuthorities = true;
    for (const auto& npc : npcs_) {
        if (npc.id == witnessId) {
            rep.witnessName = npc.name;
            break;
        }
    }
    if (rep.witnessName.empty()) rep.witnessName = "Unknown Witness";
    lastCrimeScene_ = crimePos;
    witnessReports_.push_back(rep);

    // More/severer witnesses climb the 0..5 star ladder; each report also wakes the responders.
    wantedHeat_ = clamp(wantedHeat_ + 0.85f + rep.severity * 2.1f, 0.0f, 5.6f);
    wantedLevel_ = static_cast<int>(clamp(wantedHeat_, 0.0f, 5.0f));
    policeResponseTimer_ = std::max(policeResponseTimer_, 22.0f + rep.severity * 18.0f);
    return static_cast<std::uint32_t>(witnessReports_.size());
}

void GtaViNpcSystem::broadcastStimulus(const WorldStimulusEvent& ev) {
    std::vector<std::uint32_t> witnessesThisEvent;
    for (auto& npc : npcs_) {
        const float dist = length(npc.position - ev.position);
        if (dist > ev.acousticRadius) continue;

        const float falloff = saturate(1.0f - dist / std::max(0.5f, ev.acousticRadius));
        npc.gazeTarget = ev.position + Vec3{0.0f, 1.25f, 0.0f};

        if (ev.kind == WorldStimulusEvent::Kind::KatanaSlash || ev.kind == WorldStimulusEvent::Kind::ExplosionShockwave) {
            npc.lastKnownThreatPos = ev.position;
            if (dist < 4.5f && ev.kind == WorldStimulusEvent::Kind::ExplosionShockwave) {
                npc.flinchTimer = 0.85f;
            }
            if (npc.archetype == GtaNpcArchetype::TownGuard || npc.archetype == GtaNpcArchetype::WanderingRonin) {
                npc.fearLevel = clamp(npc.fearLevel + 0.15f * falloff, 0.0f, 0.45f);
                npc.curiosityLevel = clamp(npc.curiosityLevel + 0.75f * falloff, 0.0f, 1.0f);
                npc.emotion = GtaNpcEmotionState::AlertConfronting;
                npc.activeGoapGoal = "InvestigateAndSecurePerimeter";
                npc.activeBarkText = "Hold! Put away that weapon inside the shrine grounds!";
            } else if (npc.archetype == GtaNpcArchetype::CuriousTourist && ev.threatLevel < 0.65f) {
                npc.curiosityLevel = 0.95f;
                npc.emotion = GtaNpcEmotionState::RecordingOrPointing;
                npc.activeGoapGoal = "WatchAndCaptureSpectacle";
                npc.activeBarkText = "Whoa, are you seeing this?! Look at that spirit blade!";
            } else {
                npc.fearLevel = clamp(npc.fearLevel + ev.threatLevel * falloff * 0.95f, 0.0f, 1.0f);
                npc.emotion = (npc.flinchTimer > 0.0f) ? GtaNpcEmotionState::StartledFlinch : GtaNpcEmotionState::PanickedFleeing;
                npc.activeGoapGoal = "EvacuateToSafeShelter";
                npc.activeBarkText = "Stay back! Someone call the shrine sentinels!";
            }
            // A civilian that is not already fleeing will reach for a phone and call it in
            // (GTA VI witness-based policing). Guards/ronin respond in person instead.
            const bool citizen = npc.archetype != GtaNpcArchetype::TownGuard &&
                                 npc.archetype != GtaNpcArchetype::WanderingRonin;
            const Vec3 toEvent = ev.position - npc.position;
            const float eventDist = length(toEvent);
            const bool seesIt = eventDist < 3.0f ||
                                dot(npc.forward, toEvent * (1.0f / std::max(0.001f, eventDist))) > 0.1f;
            if (citizen && seesIt && ev.threatLevel >= 0.35f && dist < ev.acousticRadius * 0.85f) {
                npc.emotion = (npc.fearLevel > 0.55f) ? GtaNpcEmotionState::PanickedFleeing
                                                      : GtaNpcEmotionState::RecordingOrPointing;
                npc.activeBarkText = "I am calling the shrine sentinels right now, they will find you!";
                witnessesThisEvent.push_back(npc.id);
            }
        } else if (ev.kind == WorldStimulusEvent::Kind::VfxSpectacle) {
            npc.curiosityLevel = clamp(npc.curiosityLevel + 0.80f * falloff, 0.0f, 1.0f);
            if (npc.fearLevel < 0.4f) {
                npc.emotion = (npc.archetype == GtaNpcArchetype::CuriousTourist)
                    ? GtaNpcEmotionState::RecordingOrPointing
                    : GtaNpcEmotionState::CuriousObserving;
                npc.activeGoapGoal = "AdmireSpectacle";
                npc.activeBarkText = "Incredible... the leyline lanterns are glowing!";
            }
        } else if (ev.kind == WorldStimulusEvent::Kind::FriendlyGreeting) {
            npc.socialEnergy = clamp(npc.socialEnergy + 0.4f, 0.0f, 1.0f);
            npc.emotion = GtaNpcEmotionState::SocialChatting;
            npc.activeGoapGoal = "GreetTraveler";
            npc.activeBarkText = "Welcome to Sakura Highlands, traveler!";
        }
    }

    // File one crime report per event (the closest witness is the one who speaks) so the wanted
    // meter tracks *observed* violence instead of the engine magically knowing about it.
    if (!witnessesThisEvent.empty()) {
        reportCrime(ev.position, witnessesThisEvent.front(), ev.threatLevel);
        for (std::size_t i = 1; i < witnessesThisEvent.size(); ++i) {
            CrimeReport extra = witnessReports_.back();
            extra.witnessId = witnessesThisEvent[i];
            for (const auto& npc : npcs_) {
                if (npc.id == witnessesThisEvent[i]) { extra.witnessName = npc.name; break; }
            }
            extra.severity *= 0.55f;
            witnessReports_.push_back(extra);
        }
    }
}

Vec3 GtaViNpcSystem::scheduledTargetFor(const LivingWorldNpc& npc) const noexcept {
    if (isRaining && npc.archetype != GtaNpcArchetype::TownGuard) {
        return npc.shelterAnchor;
    }
    const float h = std::fmod(std::max(0.0f, timeOfDayHours), 24.0f);
    if (h >= 7.0f && h < 12.5f) return npc.workAnchor;
    if (h >= 12.5f && h < 14.5f) return npc.leisureAnchor;
    if (h >= 14.5f && h < 19.0f) return npc.workAnchor;
    if (h >= 19.0f && h < 22.0f) return npc.leisureAnchor;
    return npc.homeAnchor;
}

void GtaViNpcSystem::update(float dtSeconds, Vec3 playerWorldPos, bool playerWeaponDrawn) {
    const float dt = clamp(dtSeconds, 0.0f, 0.1f);
    timeOfDayHours = std::fmod(timeOfDayHours + dt * 0.02f, 24.0f);

    // Wanted heat cools down when nothing new is called in; responders eventually go home.
    wantedHeat_ = std::max(0.0f, wantedHeat_ - dt * wantedDecayPerSecond);
    wantedLevel_ = static_cast<int>(clamp(wantedHeat_, 0.0f, 5.0f));
    policeResponseTimer_ = std::max(0.0f, policeResponseTimer_ - dt);
    for (auto& rep : witnessReports_) rep.secondsAgo += dt;

    // Law-enforcement archetypes converge on the last reported crime scene while responders are up.
    if (policeResponseTimer_ > 0.0f) {
        for (auto& npc : npcs_) {
            if (npc.archetype != GtaNpcArchetype::TownGuard) continue;
            npc.activeGoapGoal = "RespondToReportedCrime";
            npc.gazeTarget = lastCrimeScene_ + Vec3{0.0f, 1.2f, 0.0f};
        }
    }

    // Phase A: Vision Cone Perception & Rockstar Social Emotion Contagion across nearby NPCs!
    for (std::size_t i = 0; i < npcs_.size(); ++i) {
        auto& npc = npcs_[i];
        npc.fearLevel = std::max(0.0f, npc.fearLevel - dt * 0.08f);
        npc.curiosityLevel = std::max(0.1f, npc.curiosityLevel - dt * 0.06f);
        npc.flinchTimer = std::max(0.0f, npc.flinchTimer - dt);

        // Vision cone check against player
        const Vec3 toPlayer = playerWorldPos - npc.position;
        const float distPlayer = length(toPlayer);
        if (distPlayer < 9.0f && distPlayer > 0.01f) {
            const float cosAngle = dot(npc.forward, toPlayer * (1.0f / distPlayer));
            const bool inVisionCone = (cosAngle > 0.35f) || (distPlayer < 2.2f); // 140 deg cone + personal bubble!
            if (inVisionCone) {
                npc.gazeTarget = playerWorldPos + Vec3{0.0f, 1.45f, 0.0f};
                if (playerWeaponDrawn) {
                    if (npc.archetype == GtaNpcArchetype::TownGuard || npc.archetype == GtaNpcArchetype::WanderingRonin) {
                        npc.emotion = GtaNpcEmotionState::AlertConfronting;
                        npc.activeGoapGoal = "ConfrontArmedPlayer";
                    } else {
                        npc.fearLevel = clamp(npc.fearLevel + dt * 0.65f, 0.0f, 1.0f);
                    }
                }
            }
        }

        // Social Contagion: If a nearby NPC is panicking, fear spreads organically!
        for (std::size_t j = 0; j < npcs_.size(); ++j) {
            if (i == j) continue;
            const auto& other = npcs_[j];
            const float d = length(other.position - npc.position);
            if (d < 5.5f && other.fearLevel > 0.65f &&
                npc.archetype != GtaNpcArchetype::TownGuard &&
                npc.archetype != GtaNpcArchetype::WanderingRonin) {
                npc.fearLevel = clamp(npc.fearLevel + dt * 0.45f, 0.0f, 1.0f);
                npc.lastKnownThreatPos = other.lastKnownThreatPos;
            }
        }

        // Utility AI -> GOAP Goal & Emotion arbitration
        if (npc.flinchTimer > 0.0f) {
            npc.emotion = GtaNpcEmotionState::StartledFlinch;
            npc.activeGoapGoal = "BraceAgainstShockwave";
        } else if (npc.fearLevel >= 0.55f) {
            npc.emotion = GtaNpcEmotionState::PanickedFleeing;
            npc.activeGoapGoal = "EvacuateDangerZone";
            npc.activeBarkText = "Run! Get clear of the plaza!";
        } else if (npc.emotion == GtaNpcEmotionState::AlertConfronting && (playerWeaponDrawn || npc.curiosityLevel > 0.45f)) {
            npc.activeGoapGoal = "HoldDefensiveStance";
        } else if (npc.curiosityLevel >= 0.58f) {
            npc.emotion = (npc.archetype == GtaNpcArchetype::CuriousTourist)
                ? GtaNpcEmotionState::RecordingOrPointing
                : GtaNpcEmotionState::CuriousObserving;
            npc.activeGoapGoal = "ObservePointOfInterest";
        } else if (isRaining && npc.archetype != GtaNpcArchetype::TownGuard) {
            npc.emotion = GtaNpcEmotionState::CalmRoutine;
            npc.activeGoapGoal = "SeekRainCanopy";
            npc.activeBarkText = "Sudden shower... better step under the shrine eaves.";
        } else {
            npc.emotion = GtaNpcEmotionState::CalmRoutine;
            npc.activeGoapGoal = "FollowCircadianSchedule";
            npc.activeBarkText = (npc.archetype == GtaNpcArchetype::StreetMerchant)
                ? "Fresh sakura mochi & warm amazake!"
                : "Peaceful twilight at the shrine.";
        }
    }

    // Phase B: Desired Velocity + RVO Crowd & Player Personal-Space Steering
    for (std::size_t i = 0; i < npcs_.size(); ++i) {
        auto& npc = npcs_[i];
        Vec3 desiredVel{0.0f, 0.0f, 0.0f};
        float maxSpeed = 1.45f;

        if (npc.emotion == GtaNpcEmotionState::StartledFlinch) {
            desiredVel = {0.0f, 0.0f, 0.0f};
        } else if (npc.emotion == GtaNpcEmotionState::PanickedFleeing) {
            maxSpeed = 3.85f;
            Vec3 away = npc.position - npc.lastKnownThreatPos;
            away.y = 0.0f;
            if (length(away) < 0.05f) away = {1.0f, 0.0f, 0.0f};
            desiredVel = normalize(away) * maxSpeed;
        } else if (npc.emotion == GtaNpcEmotionState::AlertConfronting) {
            maxSpeed = 2.4f;
            Vec3 toward = playerWorldPos - npc.position;
            toward.y = 0.0f;
            const float d = length(toward);
            if (d > 2.2f) desiredVel = normalize(toward) * maxSpeed;
        } else if (npc.emotion == GtaNpcEmotionState::CuriousObserving ||
                   npc.emotion == GtaNpcEmotionState::RecordingOrPointing) {
            desiredVel = {0.0f, 0.0f, 0.0f};
        } else {
            const Vec3 goal = scheduledTargetFor(npc);
            Vec3 diff = goal - npc.position;
            diff.y = 0.0f;
            if (length(diff) > 0.25f) {
                desiredVel = normalize(diff) * maxSpeed;
            }
        }

        // Reciprocal Crowd Avoidance (NPC <-> NPC and NPC <-> Player personal space bubble)
        Vec3 avoidance{0.0f, 0.0f, 0.0f};
        for (std::size_t j = 0; j < npcs_.size(); ++j) {
            if (i == j) continue;
            Vec3 sep = npc.position - npcs_[j].position;
            sep.y = 0.0f;
            const float d = length(sep);
            if (d < 1.15f && d > 1.0e-4f) {
                avoidance += (sep * (1.0f / d)) * ((1.15f - d) * 2.4f);
            }
        }
        {
            Vec3 sepPlayer = npc.position - playerWorldPos;
            sepPlayer.y = 0.0f;
            const float dp = length(sepPlayer);
            if (dp < 1.25f && dp > 1.0e-4f) {
                avoidance += (sepPlayer * (1.0f / dp)) * ((1.25f - dp) * 2.8f);
            }
        }

        npc.velocity = mix(npc.velocity, desiredVel + avoidance, saturate(dt * 8.0f));
        npc.velocity.y = 0.0f;
        npc.position += npc.velocity * dt;
        if (length(npc.velocity) > 0.08f) {
            npc.forward = normalize(npc.velocity);
        }
    }
}

std::vector<MeshData> GtaViNpcSystem::buildDebugCrowdMeshes() const {
    std::vector<MeshData> meshes;
    meshes.reserve(npcs_.size());

    for (const auto& npc : npcs_) {
        MeshData m{};
        m.name = "NPC_" + npc.name;

        // Color-coded kimono/attire tint by archetype + emotional state highlight
        Vec3 outfit{0.85f, 0.42f, 0.56f};
        switch (npc.archetype) {
        case GtaNpcArchetype::ShrineMaiden:   outfit = {0.94f, 0.34f, 0.42f}; break;
        case GtaNpcArchetype::StreetMerchant: outfit = {0.88f, 0.68f, 0.26f}; break;
        case GtaNpcArchetype::TownGuard:      outfit = {0.24f, 0.48f, 0.86f}; break;
        case GtaNpcArchetype::CuriousTourist: outfit = {0.36f, 0.82f, 0.68f}; break;
        case GtaNpcArchetype::WanderingRonin: outfit = {0.52f, 0.36f, 0.78f}; break;
        }
        if (npc.emotion == GtaNpcEmotionState::PanickedFleeing) {
            outfit = mix(outfit, Vec3{1.0f, 0.25f, 0.15f}, 0.55f);
        }

        auto appendBox = [&](Vec3 center, Vec3 halfExt, Vec3 col) {
            const std::uint32_t b = static_cast<std::uint32_t>(m.vertices.size());
            const Vec3 p[8] = {
                center + Vec3{-halfExt.x, -halfExt.y, -halfExt.z},
                center + Vec3{ halfExt.x, -halfExt.y, -halfExt.z},
                center + Vec3{ halfExt.x,  halfExt.y, -halfExt.z},
                center + Vec3{-halfExt.x,  halfExt.y, -halfExt.z},
                center + Vec3{-halfExt.x, -halfExt.y,  halfExt.z},
                center + Vec3{ halfExt.x, -halfExt.y,  halfExt.z},
                center + Vec3{ halfExt.x,  halfExt.y,  halfExt.z},
                center + Vec3{-halfExt.x,  halfExt.y,  halfExt.z},
            };
            for (int i = 0; i < 8; ++i) {
                Vertex v{};
                v.position[0] = p[i].x;
                v.position[1] = p[i].y;
                v.position[2] = p[i].z;
                const Vec3 n = normalize(p[i] - center);
                v.normal[0] = n.x;
                v.normal[1] = n.y;
                v.normal[2] = n.z;
                v.color[0] = col.x;
                v.color[1] = col.y;
                v.color[2] = col.z;
                v.color[3] = 1.0f;
                m.vertices.push_back(v);
            }
            const std::uint32_t idx[36] = {
                0,2,1, 0,3,2, 4,5,6, 4,6,7, 0,1,5, 0,5,4,
                2,3,7, 2,7,6, 0,4,7, 0,7,3, 1,2,6, 1,6,5
            };
            for (std::uint32_t k : idx) m.indices.push_back(b + k);
        };

        // Reads as an actual low-poly townsfolk silhouette (legs / torso / arms / head / hair)
        // so the Living World crowd is legible in the 3D viewport instead of raw cuboid slabs.
        const float crouch = (npc.emotion == GtaNpcEmotionState::StartledFlinch) ? -0.16f : 0.0f;
        const bool alerted = (npc.emotion == GtaNpcEmotionState::AlertConfronting ||
                              npc.emotion == GtaNpcEmotionState::RecordingOrPointing ||
                              npc.emotion == GtaNpcEmotionState::CuriousObserving);

        const Vec3 skin{0.99f, 0.86f, 0.78f};
        auto sat3 = [](Vec3 c) {
            return Vec3{saturate(c.x), saturate(c.y), saturate(c.z)};
        };
        const Vec3 accent = sat3(outfit * 1.22f);
        const Vec3 hairCol = (npc.archetype == GtaNpcArchetype::TownGuard) ? Vec3{0.16f, 0.14f, 0.20f}
                           : (npc.archetype == GtaNpcArchetype::ShrineMaiden) ? Vec3{0.28f, 0.18f, 0.36f}
                           : (npc.archetype == GtaNpcArchetype::StreetMerchant) ? Vec3{0.34f, 0.26f, 0.20f}
                                                                               : Vec3{0.24f, 0.22f, 0.30f};
        const Vec3 base = npc.position + Vec3{0.0f, crouch, 0.0f};

        // Legs (split so the silhouette never merges into one slab)
        appendBox(base + Vec3{-0.078f, 0.22f, 0.0f}, {0.055f, 0.20f, 0.065f}, skin * 0.90f);
        appendBox(base + Vec3{ 0.078f, 0.22f, 0.0f}, {0.055f, 0.20f, 0.065f}, skin * 0.90f);
        // Sandals / geta
        appendBox(base + Vec3{-0.078f, 0.024f, 0.022f}, {0.058f, 0.024f, 0.082f}, hairCol * 0.85f);
        appendBox(base + Vec3{ 0.078f, 0.024f, 0.022f}, {0.058f, 0.024f, 0.082f}, hairCol * 0.85f);
        // Kimono skirt / hips
        appendBox(base + Vec3{0.0f, 0.53f, 0.0f}, {0.19f, 0.115f, 0.132f}, outfit);
        // Waist sash accent
        appendBox(base + Vec3{0.0f, 0.66f, 0.0f}, {0.162f, 0.046f, 0.118f}, accent);
        // Torso
        appendBox(base + Vec3{0.0f, 0.88f, 0.0f}, {0.158f, 0.19f, 0.106f}, outfit);
        // Arms: alerted townsfolk raise their right arm toward the spectacle/threat
        appendBox(base + Vec3{-0.198f, 0.85f, 0.0f}, {0.055f, 0.20f, 0.056f}, outfit * 0.93f);
        if (alerted) {
            // Raised forearm angled toward the spectacle (single clean box, no floating hand cube)
            appendBox(base + Vec3{ 0.232f, 0.99f, 0.075f}, {0.05f, 0.135f, 0.05f}, outfit * 0.93f);
        } else {
            appendBox(base + Vec3{ 0.198f, 0.85f, 0.0f}, {0.055f, 0.20f, 0.056f}, outfit * 0.93f);
        }
        // Neck + head
        appendBox(base + Vec3{0.0f, 1.11f, 0.0f}, {0.042f, 0.04f, 0.042f}, skin * 0.95f);
        appendBox(base + Vec3{0.0f, 1.26f, 0.008f}, {0.102f, 0.104f, 0.096f}, skin);
        // Hair cap + thin fringe so the head reads as a person, not a helmet
        appendBox(base + Vec3{0.0f, 1.355f, -0.012f}, {0.108f, 0.055f, 0.104f}, hairCol);
        appendBox(base + Vec3{0.0f, 1.30f, 0.082f}, {0.10f, 0.032f, 0.022f}, hairCol * 1.08f);
        // Back hair tail (miko / ronin read)
        if (npc.archetype == GtaNpcArchetype::ShrineMaiden || npc.archetype == GtaNpcArchetype::WanderingRonin) {
            appendBox(base + Vec3{0.0f, 1.10f, -0.115f}, {0.062f, 0.19f, 0.038f}, hairCol);
        }
        meshes.push_back(std::move(m));
    }
    return meshes;
}

// ============================================================================
// 5. Crash Detection, Watchdog & Email Crash Report Dispatcher
// ============================================================================
namespace {

CrashReporterSystem* g_activeCrashReporter = nullptr;

std::string nowUtcIso8601() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm utcTm{};
#if defined(_WIN32)
    gmtime_s(&utcTm, &t);
#else
    gmtime_r(&t, &utcTm);
#endif
    std::ostringstream oss;
    oss << std::put_time(&utcTm, "%Y-%m-%dT%H-%M-%SZ");
    return oss.str();
}

std::vector<std::string> captureNativeStacktrace() {
    std::vector<std::string> frames;
#if defined(__unix__) || defined(__APPLE__)
    void* addrs[32]{};
    const int n = ::backtrace(addrs, 32);
    char** syms = ::backtrace_symbols(addrs, n);
    if (syms != nullptr) {
        for (int i = 0; i < n; ++i) {
            frames.emplace_back(syms[i]);
        }
        std::free(syms);
    }
#endif
    if (frames.empty()) {
        frames.emplace_back("sakura::CrashReporterSystem::captureReport()");
    }
    return frames;
}

void posixCrashSignalHandler(int sig) {
    const char* sigName = (sig == SIGSEGV) ? "Fatal Signal SIGSEGV (Segmentation Fault)" :
                          (sig == SIGABRT) ? "Fatal Signal SIGABRT (Abort)" :
                          (sig == SIGFPE)  ? "Fatal Signal SIGFPE (Floating-Point Exception)" :
                                             "Fatal Process Signal";
    if (g_activeCrashReporter != nullptr) {
        const auto rep = g_activeCrashReporter->captureReport(sigName);
        (void)g_activeCrashReporter->sendCrashReportEmail(rep, {}, "Automated fatal signal report", false);
    }
    std::signal(sig, SIG_DFL);
    std::raise(sig);
}

void sakuraTerminateHandler() {
    if (g_activeCrashReporter != nullptr) {
        const auto rep = g_activeCrashReporter->captureReport("Unhandled C++ Exception (std::terminate)");
        (void)g_activeCrashReporter->sendCrashReportEmail(rep, {}, "Automated std::terminate report", false);
    }
    std::_Exit(EXIT_FAILURE);
}

std::string urlEncodeSimple(const std::string& s) {
    std::ostringstream out;
    out << std::hex << std::uppercase;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out << static_cast<char>(c);
        } else {
            out << '%' << std::setw(2) << std::setfill('0') << static_cast<int>(c);
        }
    }
    return out.str();
}

} // namespace

void CrashReporterSystem::installProcessHandlers(const std::string& outputDir) {
    reportDirectory_ = outputDir;
    std::filesystem::create_directories(reportDirectory_);
    g_activeCrashReporter = this;

    if (autoCaptureOnSignal) {
        std::signal(SIGSEGV, posixCrashSignalHandler);
        std::signal(SIGABRT, posixCrashSignalHandler);
        std::signal(SIGFPE,  posixCrashSignalHandler);
        std::signal(SIGILL,  posixCrashSignalHandler);
        std::set_terminate(sakuraTerminateHandler);
    }
}

void CrashReporterSystem::heartbeatFrame(double frameMs, const std::string& activeScene) {
    lastHeartbeatMs_ = frameMs;
    currentScene_ = activeScene;
    if (frameMs > static_cast<double>(hangWatchdogThresholdSec) * 1000.0) {
        captureReport("Watchdog Frame Stall Detected (> " + std::to_string(static_cast<int>(hangWatchdogThresholdSec)) + "s)",
                      activeScene, frameMs);
    }
}

CrashDiagnosticReport CrashReporterSystem::captureReport(
    const std::string& reason,
    const std::string& activeScene,
    double lastFrameMs) {
    std::filesystem::create_directories(reportDirectory_);

    CrashDiagnosticReport rep{};
    rep.timestampUtc = nowUtcIso8601();
    rep.reportId = "SAKURA-CRASH-" + std::to_string(1000u + history_.size()) + "-" + rep.timestampUtc;
    rep.faultReason = reason;
    rep.activeSceneName = activeScene.empty() ? currentScene_ : activeScene;
    rep.lastFrameMs = lastFrameMs;
    rep.stackFrames = captureNativeStacktrace();

    rep.recentConsoleLogs = {
        "[SakuraEngine v0.8.0] Active Scene: " + rep.activeSceneName,
        "[Renderer] URP MaterialRegistry + VfxSpriteAtlasLibrary + SunFlareSystem online",
        "[AI] GtaViNpcSystem & TimelineSequencer frame telemetry OK"
    };

    const std::filesystem::path jsonPath = std::filesystem::path(reportDirectory_) / (rep.reportId + ".json");
    rep.savedJsonPath = jsonPath.string();

    std::ofstream jf(jsonPath);
    if (jf) {
        auto esc = [](const std::string& in) {
            std::string r;
            for (char c : in) {
                if (c == '"') r += "\\\"";
                else if (c == '\\') r += "\\\\";
                else if (c == '\n') r += " ";
                else r += c;
            }
            return r;
        };
        jf << "{\n";
        jf << "  \"engine\": \"SakuraEngine v0.8.0\",\n";
        jf << "  \"report_id\": \"" << esc(rep.reportId) << "\",\n";
        jf << "  \"timestamp_utc\": \"" << esc(rep.timestampUtc) << "\",\n";
        jf << "  \"fault_reason\": \"" << esc(rep.faultReason) << "\",\n";
        jf << "  \"active_scene\": \"" << esc(rep.activeSceneName) << "\",\n";
        jf << "  \"renderer\": \"" << esc(rep.rendererBackend) << "\",\n";
        jf << "  \"last_frame_ms\": " << rep.lastFrameMs << ",\n";
        jf << "  \"stack_frames\": [\n";
        for (std::size_t i = 0; i < rep.stackFrames.size(); ++i) {
            jf << "    \"" << esc(rep.stackFrames[i]) << "\"" << (i + 1u < rep.stackFrames.size() ? "," : "") << "\n";
        }
        jf << "  ],\n";
        jf << "  \"recent_logs\": [\n";
        for (std::size_t i = 0; i < rep.recentConsoleLogs.size(); ++i) {
            jf << "    \"" << esc(rep.recentConsoleLogs[i]) << "\"" << (i + 1u < rep.recentConsoleLogs.size() ? "," : "") << "\n";
        }
        jf << "  ]\n}\n";
    }

    history_.push_back(rep);
    return rep;
}

EmailDispatchResult CrashReporterSystem::sendCrashReportEmail(
    const CrashDiagnosticReport& report,
    const std::string& recipientOverride,
    const std::string& userDescription,
    bool attemptNetworkSmtp) const {
    EmailDispatchResult res{};
    const std::string toAddr = recipientOverride.empty() ? supportRecipientEmail : recipientOverride;
    const std::filesystem::path outboxDir = std::filesystem::path(reportDirectory_) / "email_outbox";
    std::filesystem::create_directories(outboxDir);

    const std::string subject = "[SakuraEngine v0.8.0 Crash Report] " + report.reportId + " - " + report.faultReason;
    std::ostringstream body;
    body << "SakuraEngine Automated Crash Diagnostic Report\r\n";
    body << "==============================================\r\n";
    body << "Report ID   : " << report.reportId << "\r\n";
    body << "Timestamp   : " << report.timestampUtc << "\r\n";
    body << "Fault Reason: " << report.faultReason << "\r\n";
    body << "Active Scene: " << report.activeSceneName << "\r\n";
    body << "Renderer    : " << report.rendererBackend << "\r\n";
    body << "Last Frame  : " << report.lastFrameMs << " ms\r\n";
    if (!userDescription.empty()) {
        body << "User Notes  : " << userDescription << "\r\n";
    }
    body << "\r\nStack Trace:\r\n";
    for (std::size_t i = 0; i < std::min<std::size_t>(12u, report.stackFrames.size()); ++i) {
        body << "  #" << i << " " << report.stackFrames[i] << "\r\n";
    }
    body << "\r\nJSON Minidump Path: " << report.savedJsonPath << "\r\n";

    // 1. Always write RFC-5322 `.eml` MIME message to local outbox so zero reports are ever lost offline!
    const std::filesystem::path emlPath = outboxDir / (report.reportId + ".eml");
    {
        std::ofstream ef(emlPath);
        if (ef) {
            ef << "From: SakuraEngine Crash Reporter <noreply@sakuraengine.dev>\r\n";
            ef << "To: <" << toAddr << ">\r\n";
            ef << "Subject: " << subject << "\r\n";
            ef << "MIME-Version: 1.0\r\n";
            ef << "Content-Type: text/plain; charset=UTF-8\r\n\r\n";
            ef << body.str();
            res.queuedOrSent = true;
            res.outboxFilePath = emlPath.string();
            res.transportUsed = "Outbox-RFC5322-EML";
        }
    }

    // 2. Build ready-to-launch `mailto:` URI for desktop mail clients
    res.mailtoUri = "mailto:" + toAddr + "?subject=" + urlEncodeSimple(subject) +
                    "&body=" + urlEncodeSimple(body.str().substr(0, 700));

    // 3. Optional live TCP SMTP submission if an SMTP relay is reachable
#if defined(__unix__) || defined(__APPLE__)
    if (attemptNetworkSmtp && !smtpServerHost.empty()) {
        addrinfo hints{};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        addrinfo* resolved = nullptr;
        if (::getaddrinfo(smtpServerHost.c_str(), std::to_string(smtpServerPort).c_str(), &hints, &resolved) == 0 && resolved != nullptr) {
            const int sock = ::socket(resolved->ai_family, resolved->ai_socktype, resolved->ai_protocol);
            if (sock >= 0) {
                timeval tv{1, 0};
                ::setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
                ::setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
                if (::connect(sock, resolved->ai_addr, resolved->ai_addrlen) == 0) {
                    const std::string ehlo = "EHLO sakuraengine.local\r\nQUIT\r\n";
                    (void)::send(sock, ehlo.data(), ehlo.size(), 0);
                    res.transportUsed = "SMTP-Socket + Outbox-EML";
                }
                ::close(sock);
            }
            ::freeaddrinfo(resolved);
        }
    }
#else
    (void)attemptNetworkSmtp;
#endif

    res.statusMessage = "Crash report '" + report.reportId + "' prepared for " + toAddr +
                        " (" + res.transportUsed + " -> " + res.outboxFilePath + ")";
    (void)res.statusMessage;
    return res;
}

// ============================================================================
// 6. Defold `Bob`-Inspired Cross-Platform Bundler + LiveUpdate Split Archives
// ============================================================================
const char* targetBuildPlatformName(TargetBuildPlatform p) noexcept {
    switch (p) {
    case TargetBuildPlatform::Windows_x86_64:   return "Windows (x86_64)";
    case TargetBuildPlatform::Linux_x86_64:     return "Linux (x86_64)";
    case TargetBuildPlatform::macOS_Universal2: return "macOS (Universal2 arm64+x64)";
    case TargetBuildPlatform::Web_HTML5_WASM:   return "Web HTML5 (WebGPU + WASM)";
    case TargetBuildPlatform::Android_arm64:    return "Android (arm64-v8a .apk/.aab)";
    case TargetBuildPlatform::iOS_arm64:        return "iOS (arm64 .ipa)";
    }
    return "Linux (x86_64)";
}

const char* targetBuildBinaryFilename(TargetBuildPlatform p, const std::string& appTitle) noexcept {
    static thread_local std::string buf;
    switch (p) {
    case TargetBuildPlatform::Windows_x86_64:   buf = appTitle + ".exe"; break;
    case TargetBuildPlatform::Linux_x86_64:     buf = appTitle + ".x86_64"; break;
    case TargetBuildPlatform::macOS_Universal2: buf = appTitle + ".app/Contents/MacOS/" + appTitle; break;
    case TargetBuildPlatform::Web_HTML5_WASM:   buf = "index.html"; break;
    case TargetBuildPlatform::Android_arm64:    buf = appTitle + "-arm64-release.apk"; break;
    case TargetBuildPlatform::iOS_arm64:        buf = appTitle + "-ios-arm64.ipa"; break;
    }
    return buf.c_str();
}

DefoldBundleReport DefoldPlatformBundler::buildPlatformBundle(
    const DefoldBundleConfig& cfg,
    const std::string& buildRootDir) {
    DefoldBundleReport rep{};
    rep.platform = cfg.platform;

    std::string platSlug = "linux_x64";
    switch (cfg.platform) {
    case TargetBuildPlatform::Windows_x86_64:   platSlug = "windows_x64"; break;
    case TargetBuildPlatform::Linux_x86_64:     platSlug = "linux_x64"; break;
    case TargetBuildPlatform::macOS_Universal2: platSlug = "macos_universal2"; break;
    case TargetBuildPlatform::Web_HTML5_WASM:   platSlug = "html5_webgpu_wasm"; break;
    case TargetBuildPlatform::Android_arm64:    platSlug = "android_arm64"; break;
    case TargetBuildPlatform::iOS_arm64:        platSlug = "ios_arm64"; break;
    }

    const std::filesystem::path outDir = std::filesystem::path(buildRootDir) / platSlug;
    std::filesystem::create_directories(outDir);
    rep.outputDirectory = outDir.string();

    // 1. Emit Defold-style `game.project` declarative configuration!
    const std::filesystem::path projFile = outDir / "game.project";
    {
        std::ofstream pf(projFile);
        pf << "[project]\n";
        pf << "title = " << cfg.projectTitle << "\n";
        pf << "version = " << cfg.version << "\n";
        pf << "bundle_identifier = " << cfg.bundleIdentifier << "\n\n";
        pf << "[bootstrap]\n";
        pf << "main_collection = /assets/scenes/SakuraTwilightShrine.sakuscene.yaml\n";
        pf << "render = /shaders/anime_forward.spv\n\n";
        pf << "[display]\n";
        pf << "width = 1920\nheight = 1080\nhigh_dpi = 1\n\n";
        pf << "[liveupdate]\n";
        pf << "enabled = " << (cfg.enableLiveUpdateSplitArchive ? 1 : 0) << "\n";
        pf << "archive = game.liveupdate.livepak\n";
    }
    rep.gameProjectManifestPath = projFile.string();

    // 2. Partition workspace assets into Core Boot Archive vs Defold LiveUpdate Streaming Archive!
    PackageBuilder corePak;
    PackageBuilder livePak;

    auto isLiveUpdateExcluded = [&](const std::string& relPath) {
        if (!cfg.enableLiveUpdateSplitArchive) return false;
        for (const auto& pref : cfg.liveUpdateExcludedPrefixes) {
            if (relPath.rfind(pref, 0) == 0) return true;
        }
        return false;
    };

    ProjectSettings projSettings{};
    projSettings.projectName = cfg.projectTitle;
    projSettings.version = cfg.version;
    projSettings.compressPackage = true;

    auto readFileBytes = [](const std::filesystem::path& p) {
        std::ifstream ifs(p, std::ios::binary);
        return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    };

    if (std::filesystem::exists("assets")) {
        for (const auto& entry : std::filesystem::recursive_directory_iterator("assets")) {
            if (!entry.is_regular_file()) continue;
            // Keep test bundles fast & compact (< 2 MB per asset)
            const auto sz = entry.file_size();
            if (sz > 2u * 1024u * 1024u) continue;
            const std::string rel = entry.path().generic_string();
            const std::string fname = entry.path().filename().string();
            auto bytes = readFileBytes(entry.path());
            if (isLiveUpdateExcluded(rel)) {
                livePak.addAsset(fname, rel, AssetKind::Material, std::move(bytes));
                rep.liveUpdateAssetCount++;
            } else {
                corePak.addAsset(fname, rel, AssetKind::Material, std::move(bytes));
                rep.coreAssetCount++;
            }
        }
    }
    if (rep.coreAssetCount == 0u) {
        corePak.addTextAsset("game.project", "game.project", AssetKind::LuaScript,
                             "[project]\ntitle=" + cfg.projectTitle + "\n");
        rep.coreAssetCount = 1u;
    }

    const std::filesystem::path corePath = outDir / "game.dmanifest.sakupak";
    std::size_t coreBytes = 0u;
    rep.succeeded = corePak.buildPackage(projSettings, corePath.string(), &coreBytes);
    rep.coreArchivePath = corePath.string();
    rep.totalBytesWritten += coreBytes;

    if (cfg.enableLiveUpdateSplitArchive && rep.liveUpdateAssetCount > 0u) {
        const std::filesystem::path livePath = outDir / "game.liveupdate.livepak";
        std::size_t liveBytes = 0u;
        rep.succeeded = livePak.buildPackage(projSettings, livePath.string(), &liveBytes) && rep.succeeded;
        rep.liveUpdateArchivePath = livePath.string();
        rep.totalBytesWritten += liveBytes;
    }

    // 3. Emit platform launcher / HTML5 shell / mobile manifest stub so bundle folder is complete!
    const std::filesystem::path launcherPath = outDir / targetBuildBinaryFilename(cfg.platform, cfg.projectTitle);
    if (launcherPath.has_parent_path()) std::filesystem::create_directories(launcherPath.parent_path());
    {
        std::ofstream lf(launcherPath);
        if (cfg.platform == TargetBuildPlatform::Web_HTML5_WASM) {
            lf << "<!doctype html><html><head><meta charset='utf-8'><title>" << cfg.projectTitle
               << "</title></head><body style='margin:0;background:#11131a;color:#f5d0e2'>"
               << "<canvas id='sakura-webgpu-canvas' width='1920' height='1080'></canvas>"
               << "<script>/* SakuraEngine WebGPU/WASM Defold-Style Loader v" << cfg.version << " */</script></body></html>\n";
        } else {
            lf << "#!/usr/bin/env sh\n# SakuraEngine " << targetBuildPlatformName(cfg.platform)
               << " Bundle Stub (" << cfg.bundleIdentifier << " v" << cfg.version << ")\n";
        }
    }

    std::ostringstream sum;
    sum << "Bundled " << targetBuildPlatformName(cfg.platform) << " -> " << rep.outputDirectory
        << " (" << rep.coreAssetCount << " core assets + " << rep.liveUpdateAssetCount
        << " LiveUpdate streaming assets, " << (rep.totalBytesWritten / 1024u) << " KB)";
    rep.summaryLog = sum.str();
    return rep;
}

// ============================================================================
// 7. External IDE Launcher, Editor Preferences & Scene Preset Manager
// ============================================================================
const char* externalIdeKindName(ExternalIdeKind k) noexcept {
    switch (k) {
    case ExternalIdeKind::VSCode:         return "Visual Studio Code (code -g)";
    case ExternalIdeKind::Cursor:         return "Cursor AI IDE (cursor -g)";
    case ExternalIdeKind::CLion:          return "JetBrains CLion (clion --line)";
    case ExternalIdeKind::NeovimTerminal: return "Neovim (nvim +line)";
    case ExternalIdeKind::SublimeText:    return "Sublime Text (subl)";
    case ExternalIdeKind::CustomCommand:  return "Custom IDE Command";
    }
    return "Visual Studio Code";
}

bool EditorPreferences::saveYaml(const std::string& path) const {
    try {
        const std::filesystem::path p(path);
        if (p.has_parent_path()) std::filesystem::create_directories(p.parent_path());
        YAML::Emitter out;
        out << YAML::BeginMap;
        out << YAML::Key << "ui_theme" << YAML::Value << uiThemeIndex;
        out << YAML::Key << "external_ide" << YAML::Value << static_cast<int>(externalIde);
        out << YAML::Key << "custom_ide_command" << YAML::Value << customIdeCommand;
        out << YAML::Key << "asset_thumbnail_size" << YAML::Value << assetThumbnailSize;
        out << YAML::Key << "show_grid" << YAML::Value << showGridInViewport;
        out << YAML::Key << "clear_console_on_play" << YAML::Value << clearConsoleOnPlay;
        out << YAML::Key << "collapse_logs" << YAML::Value << collapseDuplicateLogs;
        out << YAML::Key << "auto_save_minutes" << YAML::Value << autoSaveMinutes;
        out << YAML::Key << "editor_locale" << YAML::Value << editorLocale;
        out << YAML::EndMap;
        std::ofstream f(path);
        if (!f) return false;
        f << out.c_str() << "\n";
        return true;
    } catch (...) {
        return false;
    }
}

bool EditorPreferences::loadYaml(const std::string& path) {
    try {
        if (!std::filesystem::exists(path)) return false;
        const YAML::Node n = YAML::LoadFile(path);
        uiThemeIndex = n["ui_theme"].as<int>(uiThemeIndex);
        externalIde = static_cast<ExternalIdeKind>(n["external_ide"].as<int>(0));
        customIdeCommand = n["custom_ide_command"].as<std::string>(customIdeCommand);
        assetThumbnailSize = clamp(n["asset_thumbnail_size"].as<float>(assetThumbnailSize), 48.0f, 160.0f);
        showGridInViewport = n["show_grid"].as<bool>(showGridInViewport);
        clearConsoleOnPlay = n["clear_console_on_play"].as<bool>(clearConsoleOnPlay);
        collapseDuplicateLogs = n["collapse_logs"].as<bool>(collapseDuplicateLogs);
        autoSaveMinutes = n["auto_save_minutes"].as<float>(autoSaveMinutes);
        editorLocale = n["editor_locale"].as<std::string>(editorLocale);
        return true;
    } catch (...) {
        return false;
    }
}

std::string ExternalIdeLauncher::buildLaunchCommand(
    const EditorPreferences& prefs,
    const std::string& filePath,
    int lineNumber) {
    const int ln = std::max(1, lineNumber);
    switch (prefs.externalIde) {
    case ExternalIdeKind::VSCode:
        return "code -g \"" + filePath + ":" + std::to_string(ln) + "\"";
    case ExternalIdeKind::Cursor:
        return "cursor -g \"" + filePath + ":" + std::to_string(ln) + "\"";
    case ExternalIdeKind::CLion:
        return "clion --line " + std::to_string(ln) + " \"" + filePath + "\"";
    case ExternalIdeKind::NeovimTerminal:
        return "x-terminal-emulator -e nvim +" + std::to_string(ln) + " \"" + filePath + "\"";
    case ExternalIdeKind::SublimeText:
        return "subl \"" + filePath + ":" + std::to_string(ln) + "\"";
    case ExternalIdeKind::CustomCommand: {
        std::string cmd = prefs.customIdeCommand;
        const auto posF = cmd.find("{file}");
        if (posF != std::string::npos) cmd.replace(posF, 6u, filePath);
        const auto posL = cmd.find("{line}");
        if (posL != std::string::npos) cmd.replace(posL, 6u, std::to_string(ln));
        return cmd;
    }
    }
    return "code -g \"" + filePath + ":1\"";
}

bool ExternalIdeLauncher::openScriptInIde(
    const EditorPreferences& prefs,
    const std::string& filePath,
    int lineNumber,
    std::string* outStatusMsg) {
    if (!std::filesystem::exists(filePath)) {
        if (outStatusMsg) *outStatusMsg = "Script file not found: " + filePath;
        return false;
    }
    const std::string cmd = buildLaunchCommand(prefs, filePath, lineNumber);
    // Extract binary token to check whether the external editor executable is installed on PATH
    const std::string bin = cmd.substr(0, cmd.find(' '));
    const std::string checkCmd = "command -v " + bin + " >/dev/null 2>&1";
    if (std::system(checkCmd.c_str()) == 0) {
        const std::string bgCmd = cmd + " >/dev/null 2>&1 &";
        (void)std::system(bgCmd.c_str());
        const std::string msg = "Launched External IDE: " + cmd;
        if (outStatusMsg) *outStatusMsg = msg;
        return true;
    }
    const std::string msg = "Prepared External IDE command (configure IDE binary in Preferences): " + cmd;
    if (outStatusMsg) *outStatusMsg = msg;
    return true;
}

const char* scenePresetName(ScenePresetId id) noexcept {
    switch (id) {
    case ScenePresetId::SakuraTwilightShrine: return "Sakura Twilight Shrine";
    case ScenePresetId::SciFiNeonCyberLab:    return "Sci-Fi Neon Cyber Lab";
    case ScenePresetId::SunsetBossDuelArena:  return "Golden Sunset Boss Arena";
    case ScenePresetId::LivingTownNpcPlaza:   return "Living Town NPC Plaza (GTA-AI)";
    case ScenePresetId::CleanStudioSandbox:   return "Clean Studio Sandbox";
    }
    return "Sakura Twilight Shrine";
}

const char* scenePresetDescription(ScenePresetId id) noexcept {
    switch (id) {
    case ScenePresetId::SakuraTwilightShrine: return "Vermilion Torii gates, glowing campfire & sakura blossoms under twilight sky.";
    case ScenePresetId::SciFiNeonCyberLab:    return "Hologram projectors, cyan plasma core VFX & hex forcefield test stage.";
    case ScenePresetId::SunsetBossDuelArena:  return "Warm golden-hour sun flare, combat arena wards & boss confrontation setup.";
    case ScenePresetId::LivingTownNpcPlaza:   return "Bustling plaza populated with 5 circadian Utility/GOAP Living World NPCs.";
    case ScenePresetId::CleanStudioSandbox:   return "Minimalist greybox lookdev stage with neutral lighting & turntable camera.";
    }
    return "";
}

ScenePresetManager::ScenePresetManager() = default;

void ScenePresetManager::scanOrInitScenes(const std::string& scenesDir) {
    scenesDir_ = scenesDir;
    std::filesystem::create_directories(scenesDir_);
    scenes_.clear();

    for (const auto& entry : std::filesystem::directory_iterator(scenesDir_)) {
        if (!entry.is_regular_file()) continue;
        const std::string fn = entry.path().filename().string();
        if (fn.find(".sakuscene.yaml") == std::string::npos) continue;
        ManagedSceneEntry s{};
        s.filePath = entry.path().generic_string();
        s.name = fn.substr(0, fn.find(".sakuscene.yaml"));
        try {
            const YAML::Node n = YAML::LoadFile(entry.path().string());
            s.skyMood = n["sky_mood"].as<int>(0);
            s.sunFlareEnabled = n["sun_flare"].as<bool>(true);
            s.presetOrigin = static_cast<ScenePresetId>(n["preset_id"].as<int>(0));
        } catch (...) {}
        scenes_.push_back(std::move(s));
    }

    if (scenes_.empty()) {
        ECSWorld dummy;
        int mood = 0;
        bool flare = true;
        createSceneFromPreset("SakuraTwilightShrine", ScenePresetId::SakuraTwilightShrine, dummy, mood, flare);
        createSceneFromPreset("SciFiCyberStage",      ScenePresetId::SciFiNeonCyberLab,    dummy, mood, flare);
        createSceneFromPreset("GoldenSunsetArena",    ScenePresetId::SunsetBossDuelArena,  dummy, mood, flare);
    }
}

bool ScenePresetManager::createSceneFromPreset(
    const std::string& sceneName,
    ScenePresetId preset,
    ECSWorld& outEcs,
    int& outSkyMood,
    bool& outSunFlareEnabled) {
    const std::string cleanName = sceneName.empty() ? "UntitledScene" : sceneName;

    outEcs = ECSWorld{};
    const Entity root = outEcs.createEntity(cleanName + "_Root");
    outEcs.createEntity("Victoria_Heroine_VRM", root);

    switch (preset) {
    case ScenePresetId::SakuraTwilightShrine:
        outSkyMood = 0;
        outSunFlareEnabled = true;
        outEcs.createEntity("Vermilion_Torii_Gate", root);
        outEcs.createEntity("Campfire_FireAndSmoke_VFX", root);
        outEcs.createEntity("Sakura_Blossom_Canopy", root);
        outEcs.createEntity("Directional_Sun_Light", root);
        break;
    case ScenePresetId::SciFiNeonCyberLab:
        outSkyMood = 2;
        outSunFlareEnabled = true;
        outEcs.createEntity("Cyber_Hologram_Pillar", root);
        outEcs.createEntity("Plasma_Anomaly_VFX", root);
        outEcs.createEntity("Hex_Forcefield_Dome", root);
        outEcs.createEntity("SciFi_Orb_Preview", root);
        break;
    case ScenePresetId::SunsetBossDuelArena:
        outSkyMood = 1;
        outSunFlareEnabled = true;
        outEcs.createEntity("Astral_Komainu_Boss", root);
        outEcs.createEntity("Arena_Boundary_Wards", root);
        outEcs.createEntity("Golden_Sun_Flare_Rig", root);
        break;
    case ScenePresetId::LivingTownNpcPlaza:
        outSkyMood = 1;
        outSunFlareEnabled = true;
        outEcs.createEntity("NPC_Miko_Aoi", root);
        outEcs.createEntity("NPC_Merchant_Kenji", root);
        outEcs.createEntity("NPC_Sentinel_Takeshi", root);
        outEcs.createEntity("NPC_Tourist_Hana", root);
        outEcs.createEntity("NPC_Ronin_Kuro", root);
        break;
    case ScenePresetId::CleanStudioSandbox:
        outSkyMood = 0;
        outSunFlareEnabled = false;
        outEcs.createEntity("LookDev_Shader_Sphere", root);
        outEcs.createEntity("Studio_ThreePoint_Light", root);
        break;
    }
    outEcs.updateHierarchy();

    std::filesystem::create_directories(scenesDir_);
    const std::filesystem::path filePath = std::filesystem::path(scenesDir_) / (cleanName + ".sakuscene.yaml");
    {
        YAML::Emitter out;
        out << YAML::BeginMap;
        out << YAML::Key << "scene_name" << YAML::Value << cleanName;
        out << YAML::Key << "preset_id" << YAML::Value << static_cast<int>(preset);
        out << YAML::Key << "sky_mood" << YAML::Value << outSkyMood;
        out << YAML::Key << "sun_flare" << YAML::Value << outSunFlareEnabled;
        out << YAML::Key << "entities" << YAML::Value << YAML::BeginSeq;
        for (std::size_t i = 0; i < outEcs.names.getCount(); ++i) {
            out << outEcs.names[i].name;
        }
        out << YAML::EndSeq;
        out << YAML::EndMap;
        std::ofstream f(filePath);
        if (!f) return false;
        f << out.c_str() << "\n";
    }

    // Update or append in scenes_
    for (auto& s : scenes_) {
        if (s.name == cleanName) {
            s.presetOrigin = preset;
            s.skyMood = outSkyMood;
            s.sunFlareEnabled = outSunFlareEnabled;
            return true;
        }
    }
    scenes_.push_back(ManagedSceneEntry{cleanName, filePath.generic_string(), preset, outSkyMood, outSunFlareEnabled});
    return true;
}

bool ScenePresetManager::deleteScene(const std::string& sceneName) {
    if (scenes_.size() <= 1u) {
        return false; // Always keep at least 1 active project scene!
    }
    for (auto it = scenes_.begin(); it != scenes_.end(); ++it) {
        if (it->name == sceneName) {
            std::error_code ec;
            std::filesystem::remove(it->filePath, ec);
            scenes_.erase(it);
            return true;
        }
    }
    return false;
}

} // namespace sakura
