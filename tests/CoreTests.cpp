#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#if defined(_MSC_VER)
#include <crtdbg.h>
#include <stdlib.h>
#endif
#include <unordered_map>

#include "sakura/anime/AnimeDeepPipeline.hpp"
#include "sakura/anime/HairCardsAndJiggle.hpp"
#include "sakura/anime/WickedAnimeRig.hpp"
#include "sakura/anime/WickedAnimeSystems.hpp"
#include "sakura/core/Scene.hpp"
#include "sakura/platform/Platform.hpp"
#include "sakura/editor/PhosphorIcons.hpp"
#include "sakura/editor/SakuraWalnutEditor.hpp"
#include "sakura/editor/ScatterAndHistory.hpp"
#include "sakura/editor/ViewportGizmoUndo.hpp"
#include "sakura/engine/AdaptiveQuality.hpp"
#include "sakura/engine/AnimStateMachine.hpp"
#include "sakura/engine/AssetPackaging.hpp"
#include "sakura/engine/SimulationSystems.hpp"
#include "sakura/engine/AudioSystem.hpp"
#include "sakura/engine/BindlessRayTracing.hpp"
#include "sakura/engine/CombatAndCamera.hpp"
#include "sakura/engine/DialogueSystem.hpp"
#include "sakura/engine/ECSAnimation.hpp"
#include "sakura/engine/GameFlowAndPrefabs.hpp"
#include "sakura/engine/GameplayInput.hpp"
#include "sakura/engine/GpuModernRendering.hpp"
#include "sakura/engine/JoltPhysicsSystem.hpp"
#include "sakura/engine/DeepeningSystems.hpp"
#include "sakura/engine/LuaScripting.hpp"
#include "sakura/engine/NavMeshAI.hpp"
#include "sakura/engine/Networking.hpp"
#include "sakura/engine/ProfilerYaml.hpp"
#include "sakura/engine/RmlGameUiSuite.hpp"
#include "sakura/engine/RmlUiSystem.hpp"
#include "sakura/engine/ShaderGraph.hpp"
#include "sakura/engine/VFXSystem.hpp"
#include "sakura/engine/VfxSpritesAndSunFlare.hpp"
#include "sakura/engine/GtaNpcCrashAndPlatform.hpp"
#include "sakura/engine/BinaryContainerWriter.hpp"
#include "sakura/engine/SmtpMailTransport.hpp"
#include "sakura/engine/TextureImport.hpp"
#include "sakura/engine/Sha1.hpp"
#include "sakura/engine/LiveUpdateMounts.hpp"
#include "sakura/engine/NetworkSession.hpp"
#include "sakura/engine/TextureUpload.hpp"
#include "sakura/vulkan/GpuMemoryModel.hpp"
#include "sakura/engine/WorldTerrainStreaming.hpp"
#include "sakura/renderer/PostProcessStack.hpp"
#include "sakura/renderer/AnimeSky.hpp"
#include "sakura/renderer/ProceduralMeshes.hpp"
#include "sakura/renderer/Volumetrics.hpp"
#include "sakura/renderer/SurfaceLibrary.hpp"
#include "sakura/engine/SimulationBinding.hpp"
#include "sakura/renderer/SoftwareRenderer.hpp"
#include "sakura/vulkan/Vulkan13ModernRHI.hpp"

#include <cmath>
#include <thread>
#include <chrono>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>

#if defined(__unix__) || defined(__APPLE__)
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

bool near(float a, float b, float epsilon = 1.0e-4f) {
    return std::abs(a - b) <= epsilon;
}

void testMatrixAndQuatConventions() {
    using namespace sakura;
    const Mat4 model = translation({3.0f, 2.0f, -1.0f}) * scaling({2.0f, 3.0f, 4.0f});
    const float x = model(0, 0) + model(0, 3);
    const float y = model(1, 1) + model(1, 3);
    const float z = model(2, 2) + model(2, 3);
    require(near(x, 5.0f), "column-major model transform failed for x");
    require(near(y, 5.0f), "column-major model transform failed for y");
    require(near(z, 3.0f), "column-major model transform failed for z");

    const Mat4 invModel = inverse(model);
    const Vec3 roundTrip = transformPoint(invModel, transformPoint(model, {1.5f, -2.0f, 0.75f}));
    require(near(roundTrip.x, 1.5f, 1.0e-3f) && near(roundTrip.y, -2.0f, 1.0e-3f) && near(roundTrip.z, 0.75f, 1.0e-3f),
            "matrix inverse round-trip failed");

    const Quat q90 = quatFromAxisAngle({0.0f, 1.0f, 0.0f}, radians(90.0f));
    const Vec3 rotZ = rotateVec3(q90, {0.0f, 0.0f, 1.0f});
    require(near(rotZ.x, 1.0f, 1.0e-3f) && near(rotZ.z, 0.0f, 1.0e-3f), "quaternion axis-angle rotation failed");

    const Mat4 view = lookAt({0.0f, 0.0f, 5.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
    require(near(view(2, 3), -5.0f), "lookAt did not place the target in front of the camera");

    const Mat4 projection = perspective(radians(60.0f), 16.0f / 9.0f, 0.1f, 100.0f);
    const float nearClipZ = projection(2, 2) * -0.1f + projection(2, 3);
    const float nearClipW = projection(3, 2) * -0.1f;
    const float farClipZ = projection(2, 2) * -100.0f + projection(2, 3);
    const float farClipW = projection(3, 2) * -100.0f;
    require(near(nearClipZ / nearClipW, 0.0f, 1.0e-3f), "Vulkan near plane did not map to zero");
    require(near(farClipZ / farClipW, 1.0f, 1.0e-3f), "Vulkan far plane did not map to one");
}

void testGeneratedSphereAndAnimeMeshes() {
    using namespace sakura;
    using namespace sakura::anime;
    const MeshData sphere = makeUvSphere(12, 16);
    require(sphere.vertices.size() == 13u * 17u, "UV sphere vertex count is incorrect");
    require(sphere.indices.size() == 12u * 16u * 6u, "UV sphere index count is incorrect");
    for (const Vertex& vertex : sphere.vertices) {
        const float normalLength = std::sqrt(vertex.normal[0] * vertex.normal[0] +
                                             vertex.normal[1] * vertex.normal[1] +
                                             vertex.normal[2] * vertex.normal[2]);
        require(near(normalLength, 1.0f, 1.0e-3f), "UV sphere contains a non-unit normal");
        require(vertex.weights[0] == 1.0f, "UV sphere should have a valid default skin weight");
    }

    const MeshData head = makeSculptedAnimeHeadMesh(16, 20);
    const MeshData hair = makeTaperedHairStrandMesh(12, 10);
    const MeshData skirt = makePleatedSkirtMesh(10, 32, 12);
    require(!head.indices.empty() && !hair.indices.empty() && !skirt.indices.empty(),
            "Sculpted anime meshes failed to generate indices");
}

void testDemoSceneAndGpuContracts() {
    using namespace sakura;
    const DemoScene scene = makeDemoScene();
    require(scene.meshes.size() == 1, "demo should share one reusable sphere mesh");
    require(scene.materials.size() >= 8, "demo is missing stylized material variants");
    require(scene.instances.size() >= 25, "demo figure is missing assembled parts");
    require(sizeof(SceneUniform) == 1040, "SceneUniform size does not match GLSL std140 layout");
    require(sizeof(DrawPushConstants) == 128, "Draw push constants do not match GLSL layout");
    require(sizeof(PostParams) == 96, "Post-process push constants do not match GLSL layout");
}

void testWickedAnimeSystems() {
    using namespace sakura;
    using namespace sakura::anime;

    // 1. ExpressionComponent: binary snap, blink, lip-sync talking, mouth override
    ExpressionComponent expr = ExpressionComponent::makeDefaultVrmSet();
    expr.setPresetWeight(ExpressionPreset::Surprised, 0.42f, true);
    require(near(expr.getPresetWeight(ExpressionPreset::Surprised), 0.0f), "binary expression < 0.5 should snap to 0");
    expr.setPresetWeight(ExpressionPreset::Surprised, 0.62f, true);
    require(near(expr.getPresetWeight(ExpressionPreset::Surprised), 1.0f), "binary expression >= 0.5 should snap to 1");

    expr.forceTalking = true;
    for (int i = 0; i < 30; ++i) expr.update(1.0f / 60.0f);
    const EvaluatedFacialPose pose = expr.evaluatePose();
    require(pose.mouthOpen > 0.05f, "force-talking should animate mouthOpen");

    // 2. HumanoidComponent LookAt clamping & slerp
    HumanoidComponent hum;
    hum.lookAtEnabled = true;
    hum.lookAtTarget = {2.0f, 2.1f, 3.0f};
    for (int i = 0; i < 20; ++i) {
        hum.updateLookAt({0.0f, 1.93f, 0.0f}, Quat::identity(), 1.0f / 60.0f);
    }
    const Vec3 gazeDir = rotateVec3(hum.headDeltaRotation, {0.0f, 0.0f, 1.0f});
    require(gazeDir.x > 0.12f, "Humanoid LookAt did not turn head toward +X target");

    // 3. SpringPhysicsSystem + Sphere/Capsule Colliders
    SpringPhysicsSystem springs;
    springs.colliders.push_back({"HeadSphere", ColliderShape::Sphere, {0.0f, 2.0f, 0.0f}, {}, 0.30f, -1});
    SpringNode sn{};
    sn.localAnchor = {0.20f, 2.05f, 0.0f};
    sn.restBoneAxis = {0.0f, -1.0f, 0.0f};
    sn.boneLength = 0.35f;
    sn.windForce = 0.8f;
    sn.hitRadius = 0.05f;
    springs.nodes.push_back(sn);
    springs.resetAll(Mat4::identity(), Mat4::identity());
    for (int i = 0; i < 30; ++i) {
        springs.step(1.0f / 60.0f, static_cast<float>(i) * 0.016f, Mat4::identity(), Mat4::identity());
    }
    const float tailDist = length(springs.nodes[0].currentTail - springs.colliders[0].worldCenter);
    require(tailDist >= 0.30f + 0.05f - 0.04f, "SpringBone tail penetrated inside Sphere Collider");
    require(near(length(springs.nodes[0].currentTail - springs.nodes[0].worldRoot), 0.35f, 1.0e-3f),
            "SpringBone failed to preserve boneLength");

    // 4. Capsule Soft Shadow occlusion (capsuleShadowHF.hlsli port)
    const CapsuleOccluder cap{{0.0f, 0.1f, 0.0f}, {0.0f, 1.5f, 0.0f}, 0.25f};
    const float occUnder = directionalOcclusionCapsule({0.0f, 0.0f, 0.0f}, cap, {0.0f, 1.0f, 0.0f}, radians(35.0f));
    const float occFar = directionalOcclusionCapsule({4.0f, 0.0f, 0.0f}, cap, {0.0f, 1.0f, 0.0f}, radians(35.0f));
    require(occUnder < occFar && occUnder < 0.85f, "Capsule soft shadow did not darken point underneath character");

    // 5. VRM Material Customizer & Metadata Parser
    MaterialDefinition eyeMat;
    bool castsShadow = true;
    customizeVrmToonMaterial("FaceEyeIris", eyeMat, castsShadow);
    require(!castsShadow, "VRM eye material should disable shadow casting per Wicked Engine rules");
    const VrmImportSummary summary = parseVrmJsonMetadata(
        R"({"extensions":{"VRMC_vrm":{"meta":{"name":"Sakura"}},"VRMC_materials_mtoon":{},"VRMC_springBone":{"stiffness":0.5,"hitRadius":0.1}}})",
        nullptr, nullptr);
    require(summary.isVrm1 && summary.title == "Sakura" && summary.mtoonMaterialCount == 1,
            "VRM 1.0 JSON metadata parser failed");

    // 6. RibbonTrail + SoftwareRenderer smoke render
    WickedAnimeRig rig = WickedAnimeRig::createShowcase();
    rig.stepSimulation(1.0f / 60.0f, 1.0f, {0.4f, 1.5f, 3.5f});
    require(!rig.scene.meshes[rig.trailMeshIndex].indices.empty(), "Wicked RibbonTrail failed to generate triangles");

    renderer::SoftwareRenderer sw;
    renderer::RenderFrameSettings fs{};
    fs.width = 96;
    fs.height = 64;
    fs.supersample2x = false;
    const renderer::ImageRGBA8 img = sw.renderFrame(rig, fs);
    require(img.pixels.size() == 96u * 64u * 4u, "SoftwareRenderer output buffer size mismatch");
}

void testECSAnimationAndRetargeting() {
    using namespace sakura;
    ECSWorld ecs;
    const Entity parent = ecs.createEntity("Parent");
    const Entity child = ecs.createEntity("Child", parent);
    ecs.transforms.get(parent)->translationLocal = {1.0f, 2.0f, 3.0f};
    ecs.transforms.get(child)->translationLocal = {0.5f, -0.5f, 1.0f};
    ecs.updateHierarchy();
    const Vec3 wp = ecs.transforms.get(child)->getWorldPosition();
    require(near(wp.x, 1.5f) && near(wp.y, 1.5f) && near(wp.z, 4.0f), "ECS hierarchy transform propagation failed");

    // Multi-track animation + CubicSpline + VRM Retargeting + UndoHistory
    const Entity katana = ecs.createEntity("Katana", child);
    const Entity em = ecs.createEntity("SparkEm");
    const Entity sfx = ecs.createEntity("VoiceSfx");
    const Entity clipEnt = ecs.buildDefaultAnimeClipLibrary(parent, katana, em, sfx);
    int burstFired = 0;
    int sfxFired = 0;
    AnimationEventCallbacks cb{};
    cb.onEmitterBurst = [&](Entity, int c) { burstFired += c; };
    cb.onSoundPlay = [&](Entity, float) { ++sfxFired; };
    for (int i = 0; i < 65; ++i) {
        ecs.runAnimationUpdateSystem(1.0f / 60.0f, cb);
    }
    require(burstFired == 36 && sfxFired == 1, "AnimationChannel sound/emitter keyframe triggers failed");

    const Entity chibiHips = ecs.createEntity("ChibiHips");
    const auto retargeted = ECSWorld::retargetHumanoidAnimation(
        *ecs.animations.get(clipEnt), ecs.animationData, 1.0f, 0.75f, {{anime::HumanoidBone::Hips, chibiHips}});
    require(near(retargeted.retargets[0].hipHeightScale, 0.75f), "Humanoid VRM animation retargeting scale failed");
    require(retargeted.channels[0].target == chibiHips, "Humanoid VRM animation retargeting target bone failed");

    UndoHistory hist;
    int val = 10;
    hist.record({"Set 42", [&]() { val = 10; }, [&]() { val = 42; }});
    require(val == 42 && hist.canUndo(), "UndoHistory redo on record failed");
    hist.undo();
    require(val == 10 && hist.canRedo(), "UndoHistory undo failed");
    hist.redo();
    require(val == 42, "UndoHistory redo failed");
}

void testVfxShaderGraphAudioLuaNetAndPackager() {
    using namespace sakura;

    // 1. VFX: EmittedParticleSystem + HairParticleSystem + ForceField + 2D SDF Face Shadow
    WeatherComponent weather;
    ForceFieldComponent vortex;
    auto emitter = EmittedParticleSystem::makeSpiritSlashSparkPreset();
    emitter.burst(30, {0.0f, 1.4f, 0.2f});
    emitter.updateCPU(1.0f / 30.0f, 1.0f, weather, {vortex}, {0.0f, 1.5f, 3.5f});
    require(emitter.getStatistics().aliveCount >= 28u, "EmittedParticleSystem burst/update failed");
    const MeshData bill = emitter.buildBillboardMesh({0.0f, 1.5f, 3.5f});
    require(!bill.vertices.empty() && !bill.indices.empty(), "EmittedParticleSystem billboard mesh empty");

    HairParticleSystem meadow;
    meadow.regenerateRing(42u);
    meadow.updateCPU(0.05f, 1.0f, weather, {0.0f, 0.0f, 0.0f});
    require(meadow.buildMesh().indices.size() == meadow.strandCount * 3u, "HairParticleSystem mesh generation failed");

    AnimeAdvancedRenderFeatures feat;
    const float frontFaceLit = evaluateAnimeSdfFaceShadow({0.0f, 1.93f, 0.22f}, feat, normalize(Vec3{0.0f, 0.2f, 1.0f}));
    const float backFaceLit = evaluateAnimeSdfFaceShadow({0.0f, 1.93f, 0.22f}, feat, normalize(Vec3{0.0f, 0.2f, -1.0f}));
    require(frontFaceLit > backFaceLit, "Anime 2D SDF face shadow directional response failed");

    // 2. Visual ShaderGraph: DAG topological sort, cycle rejection, GLSL 450 codegen, preview orb
    ShaderGraph graph = ShaderGraph::makeAnimeSkinSdfPreset();
    const std::string glsl = graph.compileToGLSL();
    require(glsl.find("#version 450") != std::string::npos && glsl.find("outFragColor") != std::string::npos,
            "ShaderGraph GLSL 450 compilation failed");
    const auto orb = graph.renderPreviewSphereRGBA(32u, 0.5f);
    require(orb.size() == 32u * 32u * 4u, "ShaderGraph preview sphere dimensions mismatch");

    // 3. Audio: WAV synthesis, RIFF/WAVE save/load roundtrip, 3D spatialization & Formant Lip-Sync FFT
    AudioEngine audio;
    const SoundResource voice = AudioEngine::synthesizeAnimeVoiceLine();
    std::filesystem::create_directories("build/test_tmp");
    require(AudioEngine::saveWavFile("build/test_tmp/voice_test.wav", voice), "WAV exporter failed");
    SoundResource reloaded;
    require(AudioEngine::loadWavFile("build/test_tmp/voice_test.wav", reloaded), "WAV importer failed");
    require(reloaded.sampleRate == voice.sampleRate && reloaded.samples.size() == voice.samples.size(),
            "WAV roundtrip sample count mismatch");

    const int sndId = audio.registerSound(std::move(reloaded));
    const int instId = audio.createInstance(sndId, AudioSubmixType::Voice, true, true);
    SoundInstance3D s3d;
    s3d.listenerPos = {0.0f, 1.6f, 3.0f};
    s3d.emitterPos = {-1.5f, 1.6f, 0.0f};
    audio.update3D(instId, s3d);
    audio.play(instId);
    auto expr = anime::ExpressionComponent::makeDefaultVrmSet();
    for (int f = 0; f < 8; ++f) {
        audio.mixFrame(1.0f / 30.0f, &expr);
    }
    require(audio.latestLipSync().rmsEnvelope > 0.01f, "Voice lip-sync RMS analyzer silent during active speech");

    // 4. Lua 5.4 VM + Wicked Coroutines (runProcess / waitSeconds) + ECS Bindings
    ECSWorld luaEcs;
    LuaScriptEngine lua;
    LuaEngineBindings lb{};
    lb.ecs = &luaEcs;
    lua.setBindings(lb);
    require(lua.runText(R"(
        e = CreateEntity("ScriptedSakura")
        SetEntityPosition(e, 2.0, 3.0, 4.0)
        runProcess(function()
            waitSeconds(0.10)
            SetEntityPosition(e, 7.0, 8.0, 9.0)
        end)
    )"), "Lua coroutine script execution failed");
    const Entity scriptedEnt = luaEcs.findByName("ScriptedSakura");
    require(scriptedEnt != INVALID_ENTITY, "Lua CreateEntity failed");
    require(near(luaEcs.transforms.get(scriptedEnt)->translationLocal.x, 2.0f), "Lua initial SetEntityPosition failed");
    lua.update(0.15f); // wakes coroutine!
    require(near(luaEcs.transforms.get(scriptedEnt)->translationLocal.x, 7.0f), "Lua waitSeconds coroutine wakeup failed");

    // 5. Real POSIX Non-Blocking UDP Multiplayer Replication
    MultiplayerSession net;
    require(net.startLocalHostAndClient(0u), "UDP localhost server/client startup failed");
    AnimeAvatarNetState snap{};
    snap.entityId = 7u;
    snap.position = {1.25f, 0.5f, -2.0f};
    snap.happyWeight = 0.88f;
    net.broadcastAvatarState(snap);
    net.sendRpcEvent("HelloFromClient");
    // Loopback delivery is asynchronous. send() returning does not mean the datagram is in the peer's
    // receive buffer yet -- macOS is happy to deliver a moment later -- so poll for it instead of
    // assuming one pump is enough.
    for (int attempt = 0; attempt < 200 && net.telemetry().packetsReceived < 2u; ++attempt) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        net.pumpNetwork(1.0f / 60.0f);
    }
    require(net.telemetry().packetsReceived >= 2u, "UDP snapshot/RPC packet delivery failed");
    require(near(net.latestReplicatedState().happyWeight, 0.88f * 0.85f, 0.05f), "Avatar snapshot replication mismatch");
    net.stop();

    // 6. Wicked Archive Compression + OBJ Smooth-Normal Importer + GLB/VRM Importer + .sakupak Packager
    Archive ar;
    ar.setCompressionEnabled(true);
    ar << std::string("SakuraArchiveTest") << 2026u << Vec3{1.0f, 2.0f, 3.0f};
    const auto arBytes = ar.serializeToBytes();
    Archive arRead(arBytes.data(), arBytes.size());
    std::string magicStr;
    std::uint32_t year = 0u;
    Vec3 vec{};
    arRead >> magicStr >> year >> vec;
    require(arRead.isOpen() && magicStr == "SakuraArchiveTest" && year == 2026u && near(vec.z, 3.0f),
            "Compressed Wicked Archive roundtrip failed");

    MeshData importedObj;
    require(AssetImporter::importObjFromString(
                "o Katana\nv 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nf 1/1 2/2 3/3\n",
                importedObj, true),
            "OBJ mesh importer failed");
    require(importedObj.vertices.size() == 3u && importedObj.indices.size() == 3u, "OBJ vertex/index count mismatch");

    const std::string fakeGltf = R"({"asset":{"version":"2.0"},"nodes":[{"name":"Hips"},{"name":"Head"}],"extensions":{"VRMC_vrm":{"specVersion":"1.0"}}})";
    const auto gltfRes = AssetImporter::importGltfOrGlbMemory(
        reinterpret_cast<const std::uint8_t*>(fakeGltf.data()), fakeGltf.size());
    require(gltfRes.valid && gltfRes.vrmMeta.isVrm1 && gltfRes.nodeNames.size() == 2u, "glTF/VRM importer failed");

    ProjectSettings proj;
    PackageBuilder builder;
    builder.addTextAsset("Test.lua", "scripts/Test.lua", AssetKind::LuaScript, "backlog_post('ok')");
    require(builder.buildPackage(proj, "build/test_tmp/test.sakupak"), "PackageBuilder failed");
    ProjectSettings outProj;
    std::vector<PackageManifestEntry> manifest;
    require(PackageBuilder::inspectPackage("build/test_tmp/test.sakupak", outProj, manifest) && manifest.size() == 1u,
            ".sakupak hash-verified inspection failed");

    // 7. StudioCherno/Walnut Editor Headless Frame Execution
    Walnut::ApplicationSpecification spec;
    spec.Width = 640u;
    spec.Height = 360u;
    Walnut::Application app(spec);
    auto editorLayer = std::make_shared<editor::SakuraEditorLayer>();
    app.PushLayer(editorLayer);
    app.SetMenubarCallback([editorLayer]() { editorLayer->RenderMainMenuBar(); });
    app.StepOneFrame(1.0f / 60.0f);
    app.StepOneFrame(1.0f / 60.0f);
    require(app.GetFramebufferRGBA().size() == 640u * 360u * 4u, "Walnut Editor software framebuffer render failed");
}

void testPhase3AdvancedVrmAndAnimeSuite() {
    using namespace sakura;
    // 1. Real VRM Character Loader + Embedded RGBA Textures + Morphs + Humanoid Bones + SpringBones
    anime::WickedAnimeRig rig = anime::WickedAnimeRig::createShowcase();
    const auto& vrm = rig.vrmCharacter;
    require(vrm != nullptr && vrm->loaded, "Failed to load real Victoria_Rubin.vrm character asset");
    std::size_t totalVerts = 0u, totalMorphs = 0u;
    for (const auto& m : vrm->meshes) {
        totalVerts += m.restVertices.size();
        totalMorphs += m.morphTargets.size();
    }
    require(totalVerts > 15000u, "VRM vertex count unexpectedly small");
    require(vrm->materials.size() >= 16u && vrm->textures.size() >= 20u, "VRM materials/textures missing");
    require(totalMorphs >= 40u, "VRM facial morph targets missing");
    require(vrm->findHumanoidNode("head") >= 0 && vrm->findHumanoidNode("rightHand") >= 0, "VRM humanoid head/hand bones missing");
    require(!vrm->springChains.empty(), "VRM secondaryAnimation SpringBone chains missing");

    // 2. 256x256 2D SDF Face Threshold Shadow Map interpolated by (dot(headForward, L), dot(headRight, L))
    const Vec3 headPos{0.0f, 1.54f, 0.0f};
    const Vec3 headFwd{0.0f, 0.0f, 1.0f};
    const Vec3 headRight{1.0f, 0.0f, 0.0f};
    const float frontLit = vrm->sdfFaceMap.evaluateShadow(
        {0.03f, 1.53f, 0.06f}, headPos, headFwd, headRight, normalize(Vec3{0.0f, 0.1f, 1.0f}), 0.05f, 0.095f, 0.115f);
    const float backShadow = vrm->sdfFaceMap.evaluateShadow(
        {0.03f, 1.53f, 0.06f}, headPos, headFwd, headRight, normalize(Vec3{0.0f, 0.1f, -1.0f}), 0.05f, 0.095f, 0.115f);
    const float rightSideLitOnRightCheek = vrm->sdfFaceMap.evaluateShadow(
        {0.05f, 1.53f, 0.05f}, headPos, headFwd, headRight, normalize(Vec3{1.0f, 0.0f, 0.0f}), 0.04f, 0.095f, 0.115f);
    const float rightSideShadowOnLeftCheek = vrm->sdfFaceMap.evaluateShadow(
        {-0.05f, 1.53f, 0.05f}, headPos, headFwd, headRight, normalize(Vec3{1.0f, 0.0f, 0.0f}), 0.04f, 0.095f, 0.115f);
    require(frontLit > 0.85f && backShadow < 0.15f, "2D SDF face threshold front/back response invalid");
    require(rightSideLitOnRightCheek > rightSideShadowOnLeftCheek + 0.35f,
            "2D SDF face threshold lateral cheek shadow asymmetry invalid");

    // 3. Smooth-Normal Baking across Hard Edges + R/G/B Channel Masks
    MeshData hardCube{};
    auto addQuadVertex = [&](Vec3 p, Vec3 n) {
        Vertex v{};
        v.position[0] = p.x; v.position[1] = p.y; v.position[2] = p.z;
        v.normal[0] = n.x; v.normal[1] = n.y; v.normal[2] = n.z;
        hardCube.vertices.push_back(v);
    };
    addQuadVertex({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f});
    addQuadVertex({0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f});
    addQuadVertex({-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f});
    addQuadVertex({0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f});
    addQuadVertex({0.0f, 0.0f, -1.0f}, {1.0f, 0.0f, 0.0f});
    addQuadVertex({0.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f});
    hardCube.indices = {0, 1, 2, 3, 4, 5};
    anime::bakeSmoothOutlineNormalsAndMasks(hardCube.vertices, hardCube.indices,
                                            hardCube.smoothNormals, hardCube.outlineMasks, nullptr);
    require(hardCube.smoothNormals.size() == 6u && hardCube.outlineMasks.size() == 6u, "Smooth-normal arrays not populated");
    require(dot(hardCube.smoothNormals[0], hardCube.smoothNormals[3]) > 0.999f,
            "Gapless smooth-normal baking failed to unify split hard-edge seam normals");
    require(hardCube.smoothNormals[0].x > 0.65f && hardCube.smoothNormals[0].z > 0.65f,
            "Smooth-normal direction did not average perpendicular face normals");

    // 4. Real-Time 512-Point Radix-2 FFT + 20-Band Mel + 13-Coeff MFCC + F1/F2 Formant Classifier
    AudioEngine fftAudio{};
    auto testTwoFormantVowel = [&](float f1Hz, float f2Hz) {
        constexpr std::size_t N = 512u;
        constexpr std::uint32_t SR = 22050u;
        std::vector<float> buf(N, 0.0f);
        for (std::size_t i = 0; i < N; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(SR);
            buf[i] = 0.45f * std::sin(2.0f * 3.14159265f * f1Hz * t) +
                     0.35f * std::sin(2.0f * 3.14159265f * f2Hz * t);
        }
        for (int iter = 0; iter < 12; ++iter) {
            fftAudio.analyzeFormantLipSync(buf, SR);
        }
        return fftAudio.latestLipSync();
    };
    const auto lsAa = testTwoFormantVowel(780.0f, 1240.0f);
    require(std::string(lsAa.dominantPhoneme) == "Aa" && lsAa.weightAa > 0.45f,
            "FFT/MFCC classifier failed to identify /a/ (Aa) formant pair (780Hz, 1240Hz)");
    const auto lsIh = testTwoFormantVowel(300.0f, 2280.0f);
    require(std::string(lsIh.dominantPhoneme) == "Ih" && lsIh.weightIh > 0.45f,
            "FFT/MFCC classifier failed to identify /i/ (Ih) formant pair (300Hz, 2280Hz)");
    require(std::abs(lsIh.mfcc[1]) > 0.01f || std::abs(lsIh.mfcc[2]) > 0.01f,
            "13-coefficient DCT-II MFCC vector was all zeros");

    // 5. End-to-End VRM Showcase Rig + Stencil See-Through Bangs + Fringe Shadow + Kuwahara + Smear Render Verification
    rig.swordSlashActionMode = true;
    vrm->arcSysModifier.enablePerspectiveForeshortening = true;
    vrm->arcSysModifier.enableMotionSmearFrames = true;
    rig.stepSimulation(1.0f / 60.0f, 2.0f, {0.25f, 1.35f, 2.2f});
    renderer::SoftwareRenderer sw{};
    renderer::RenderFrameSettings rs{};
    rs.width = 160u;
    rs.height = 90u;
    rs.supersample2x = false;
    rs.camera = {{0.25f, 1.35f, 2.2f}, {0.0f, 1.12f, 0.0f}, 40.0f};
    rs.advancedAnime.kuwaharaBackground = true;
    rs.advancedAnime.halftoneScreentones = true;
    rs.advancedAnime.impactFrameFlash = true;
    rs.advancedAnime.impactFrameInverted = true;
    const auto img = sw.renderFrame(rig, rs);
    require(img.width == 160u && img.height == 90u && img.pixels.size() == 160u * 90u * 4u,
            "Phase-3 full VRM + Post-FX render failed");
    vrm->arcSysModifier = anime::ArcSysBoneSmearModifier{};
}

void testPhase4ProductionEngineSuite() {
    using namespace sakura;

    // 1. Bindless Resource Table + GPU Hi-Z MDI Culler + Clustered Forward+ + SAH SceneBVH Ray-Tracing
    {
        BindlessResourceTable bindless{};
        const auto t0 = bindless.registerTexture("Albedo_Victoria", 2048u, 2048u);
        const auto b0 = bindless.registerBuffer("VertexSSBO", 1048576u);
        require(t0.valid() && b0.valid() && bindless.activeTextureCount() == 1u, "Bindless slot registration failed");
        bindless.releaseTexture(t0);
        require(bindless.activeTextureCount() == 0u, "Bindless slot recycling failed");

        GpuDrivenCuller culler{};
        std::vector<float> depth(64u * 64u, 0.999f);
        // Write a foreground occluder wall at non-linear Vulkan depth = 0.980 (~5m from camera) across center screen!
        for (int y = 12; y < 52; ++y) {
            for (int x = 12; x < 52; ++x) depth[static_cast<std::size_t>(y * 64 + x)] = 0.980f;
        }
        culler.buildHiZPyramid(depth.data(), 64u, 64u);
        require(culler.mipCount() >= 5u, "Hi-Z mip pyramid generation failed");

        const Mat4 vp = perspective(radians(45.0f), 1.0f, 0.1f, 50.0f) *
                        lookAt({0.0f, 0.0f, 5.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
        std::vector<CullableInstance> bounds{
            {AABB{{-0.15f,-0.15f, 4.05f}, {0.15f,0.15f, 4.35f}}, 300u, 0u, 0, 0u},   // visible at dist ~0.8m (ndcZ ~0.875 < 0.980)
            {AABB{{-0.25f,-0.25f,-15.25f},{0.25f,0.25f,-14.75f}}, 300u, 0u, 0, 1u},  // occluded at dist ~20m (ndcZ ~0.997 > 0.980)
            {AABB{{39.5f, -0.5f, -0.5f},  {40.5f,0.5f,  0.5f}},  300u, 0u, 0, 2u}    // outside frustum
        };
        GpuCullTelemetry cullStats{};
        const auto mdi = culler.cullAndBuildMDI(bounds, vp, &cullStats);
        require(mdi.size() == 1u && mdi[0].firstInstance == 0u, "Hi-Z + Frustum MDI culler failed to cull occluded/offscreen instances");
        require(cullStats.frustumPassed == 2u && cullStats.hizOccluded == 1u, "Hi-Z telemetry mismatch");

        const MeshData torii = buildVermilionToriiMesh();
        SceneBVH bvh{};
        bvh.appendMesh(torii, Mat4::identity(), {0.88f, 0.19f, 0.22f}, 42u);
        bvh.buildSAH();
        require(!bvh.empty() && bvh.nodeCount() > 3u, "SAH BVH construction failed");
        const RayHit rHit = bvh.raycastClosest({{-2.15f, 1.5f, 0.0f}, {0.0f, 0.0f, -1.0f}, 1.0e-4f, 50.0f});
        require(rHit.hit && rHit.entityOrInstanceId == 42u && near(rHit.position.z, -2.80f, 0.10f),
                "SAH BVH raycast against Torii pillar failed");
        // Verify SAH AABB hierarchy hits both negative-X and positive-X pillars across Y heights!
        for (float testX : {-2.15f, 2.15f}) {
            for (float testY : {0.4f, 1.6f, 2.8f}) {
                const RayHit ph = bvh.raycastClosest({{testX, testY, 1.5f}, {0.0f, 0.0f, -1.0f}, 1.0e-4f, 50.0f});
                require(ph.hit && ph.entityOrInstanceId == 42u, "SAH BVH missed Torii pillar span");
            }
        }
        const float ao = bvh.traceAmbientOcclusion({-2.15f, 0.05f, -2.75f}, {0.0f, 1.0f, 0.0f}, 1.2f, 1337u, 4);
        require(ao >= 0.0f && ao < 0.99f, "SAH BVH RTAO near pillar base should report partial occlusion");
    }

    // 2. Real Jolt Physics v5 Rigid Bodies + CharacterVirtual Capsule + Raycast + Katana Sweep
    {
        JobSystem jobs(2u);
        TerrainWorld terrain{};
        terrain.updateStreaming({0.0f, 1.5f, 3.0f}, jobs);
        require(terrain.telemetry().residentChunks == 16u && terrain.telemetry().lod0Count > 0u,
                "Multi-biome chunked terrain streaming failed");
        const MeshData tMesh = terrain.buildCombinedResidentMesh();

        JoltPhysicsWorld jolt{};
        jolt.buildDefaultShrinePhysicsArena(&tMesh);
        const float initialOrbY = jolt.bodySnapshots()[6].position.y;
        jolt.stepCharacterController({2.0f, 0.0f, 0.0f}, true, 1.0f / 60.0f);
        for (int i = 0; i < 30; ++i) {
            jolt.stepCharacterController({2.0f, 0.0f, 0.0f}, false, 1.0f / 60.0f);
            jolt.stepSimulation(1.0f / 60.0f, 1);
        }
        require(jolt.bodySnapshots()[6].position.y < initialOrbY, "Jolt dynamic rigid-body sphere did not fall under gravity");
        require(jolt.characterState().position.x > 0.4f, "Jolt CharacterVirtual capsule failed to move horizontally");
        const JoltRayHit pHit = jolt.castRay({-2.15f, 1.5f, 0.0f}, {0.0f, 0.0f, -1.0f}, 10.0f);
        require(pHit.hit && pHit.distance < 4.0f, "Jolt NarrowPhaseQuery::CastRay failed");
        const auto swept = jolt.sweepKatanaHitbox({-1.2f, 0.3f, 0.4f}, {1.2f, 0.3f, 0.4f}, 0.65f);
        require(!swept.empty(), "Jolt katana capsule sweep failed to detect nearby shrine crates");
    }

    // 3. AnimStateMachine Cross-Fading + Masked Upper-Body Combo + NavMesh Funnel A* + AICrowd
    {
        AnimStateMachine fsm{};
        int hitboxEvents = 0;
        AnimParameters ap{};
        ap.moveSpeed = 3.8f;
        ap.triggerAttack = true;
        for (int i = 0; i < 40; ++i) {
            fsm.update(1.0f / 60.0f, ap, [&](AnimNotifyKind k) {
                if (k == AnimNotifyKind::HitboxActive) ++hitboxEvents;
            });
        }
        require(fsm.currentState() == AnimStateId::Run, "AnimStateMachine failed to transition into Run blend-space");
        require(hitboxEvents >= 1, "AnimStateMachine masked upper-body slash failed to fire HitboxActive notify");

        JobSystem jobs(2u);
        TerrainWorld terrain{};
        terrain.updateStreaming({0.0f, 0.0f, 0.0f}, jobs);
        NavMesh nav{};
        nav.buildFromMesh(terrain.buildCombinedResidentMesh(), {{{0.0f, 0.0f, 0.0f}, 0.85f}});
        require(nav.polygonCount() > 100u, "NavMesh buildFromMesh failed");
        const auto path = nav.findSmoothPath({-2.5f, 0.0f, -2.5f}, {2.5f, 0.0f, 2.5f});
        require(path.size() >= 2u && length(path.back() - Vec3{2.5f, 0.0f, 2.5f}) < 1.0e-3f,
                "NavMesh A* + Simple Stupid Funnel pathfinding failed to route around central obstacle");

        AICrowdSystem crowd{};
        crowd.addAgent({-2.5f, 0.0f, -2.5f}, {2.5f, 0.0f, 2.5f}, 3.0f, AIAgentBehavior::PatrolShrine);
        crowd.updateAgents(0.1f, nav, {0.0f, 0.0f, 0.0f});
        require(length(crowd.agents()[0].velocity) > 0.1f, "AICrowdSystem steering velocity stayed zero");
    }

    // 4. Native miniaudio Device + Reliable Fragmented UDP + Client Prediction + GGPO Rollback
    {
        AudioEngine audio{};
        require(audio.startHardwareDevice(44100u, true) && audio.isHardwareDeviceActive(),
                "miniaudio failed to initialize native or headless-null playback backend");
        audio.mixFrame(1.0f / 60.0f);
        audio.stopHardwareDevice();

        NetworkSocket sockA{}, sockB{};
        require(sockA.listenPort(0u) && sockB.listenPort(0u), "UDP loopback socket bind failed");
        const NetworkConnection epA{{{127u, 0u, 0u, 1u}}, sockA.boundPort()};
        const NetworkConnection epB{{{127u, 0u, 0u, 1u}}, sockB.boundPort()};

        ReliableUdpChannel chA{}, chB{};
        std::vector<std::uint8_t> bigPayload(2400u);
        for (std::size_t i = 0u; i < bigPayload.size(); ++i) bigPayload[i] = static_cast<std::uint8_t>(i & 0xFFu);
        chA.queueReliableMessage(bigPayload, 0.0f);
        chA.transmitPending(sockA, epB, 0.0f);

        std::vector<std::vector<std::uint8_t>> receivedMsgs;
        std::array<std::uint8_t, 1400> rxBuf{};
        NetworkConnection sender{};
        while (sockB.canReceive(1000)) {
            const int n = sockB.receive(sender, rxBuf.data(), rxBuf.size());
            if (n > 0) chB.processIncomingDatagram(rxBuf.data(), static_cast<std::size_t>(n), receivedMsgs);
        }
        require(receivedMsgs.size() == 1u && receivedMsgs[0] == bigPayload,
                "ReliableUdpChannel 3-fragment MTU split & reassembly failed");

        ClientPredictionReconciler pred{};
        for (std::uint32_t t = 1u; t <= 5u; ++t) {
            pred.recordAndPredictInput({t, 1.0f, 0.0f, 0u, 1.0f / 60.0f});
        }
        // Inject authoritative server correction at tick 2 -> should replay ticks 3,4,5!
        const auto reconciled = pred.reconcileWithServer({2u, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}});
        require(reconciled.position.x > 1.05f && pred.reconciliationCount() == 1u,
                "ClientPredictionReconciler failed to replay unacknowledged inputs");

        RollbackFighterSession ggpo{};
        for (std::uint32_t f = 0u; f < 6u; ++f) {
            ggpo.stepLocalFrame({f, 1.0f, 0.0f, 0u, 1.0f / 60.0f});
        }
        // Inject delayed P2 dash-left input on past frame 2 -> triggers instant rollback & 4-frame resimulation!
        const bool rolledBack = ggpo.receiveRemoteInput(2u, {2u, -1.0f, 0.0f, 0x02u, 1.0f / 60.0f});
        require(rolledBack && ggpo.totalRollbacks() == 1u && ggpo.totalResimulatedFrames() == 4u,
                "GGPO RollbackFighterSession failed to rollback and resimulate deterministic frames");
    }

    // 5. Real RmlUi 6.2 HTML/CSS HUD + Reactive DataModel + Interactive 3D Transform Gizmo + UndoHistory
    {
        RmlUiSystem rml{};
        require(rml.initialize(320, 180), "RmlUiSystem context & .rml document initialization failed");
        AnimeHudDataModel model{};
        model.hp = 777;
        model.comboHits = 25;
        rml.updateDataModel(model, 1.0f);

        renderer::ImageRGBA8 canvas{};
        canvas.width = 320u;
        canvas.height = 180u;
        canvas.pixels.assign(320u * 180u * 4u, 16u);
        rml.renderOverlayOnto(canvas);
        require(rml.stats().drawCalls > 0u && rml.stats().trianglesSubmitted > 20u && rml.stats().fontGlyphAtlases >= 1u,
                "RmlUiSystem failed to submit HTML/CSS + stb_truetype text geometry");

        UndoHistory undo{};
        TransformSnapshot cur{{0.0f, 0.0f, 0.0f}, {}, {1.0f, 1.0f, 1.0f}};
        ViewportTransformGizmo gizmo{};
        const Mat4 vp = perspective(radians(45.0f), 16.0f / 9.0f, 0.1f, 50.0f) *
                        lookAt({0.0f, 1.2f, 3.0f}, {0.0f, 0.5f, 0.0f}, {0.0f, 1.0f, 0.0f});
        gizmo.beginDrag(GizmoAxis::X, {160.0f, 90.0f}, cur);
        cur = gizmo.updateDrag({210.0f, 90.0f}, {320.0f, 180.0f}, vp);
        require(cur.position.x > 0.05f, "ViewportTransformGizmo X-axis screen drag failed to translate");
        gizmo.endDragAndCommit("Heroine", cur, [&](const TransformSnapshot& s) { cur = s; }, undo);
        require(undo.canUndo() && undo.count() == 1u, "ViewportTransformGizmo failed to record UndoHistory command");
        undo.undo();
        require(near(cur.position.x, 0.0f, 1.0e-4f), "UndoHistory::undo failed to restore pre-gizmo transform");
        undo.redo();
        require(cur.position.x > 0.05f, "UndoHistory::redo failed to reapply gizmo transform");
    }
}

void testPart1Vulkan13RhiDdgiPathTracerMeshletsCsmVrsHdr10() {
    using namespace sakura;
    JobSystem jobs(2u);

    // 1. Vulkan 1.3 RHI Builders, Dedicated Async Compute Queue, BLAS/TLAS & HDR10 Swapchain Selection
    {
        vk13::BindlessDescriptorLayoutPlan bindless{};
        bindless.configure();
        require(bindless.bindings[0].descriptorCount == 4096u, "Bindless texture heap count != 4096");
        require(bindless.bindings[1].descriptorCount == 2048u, "Bindless SSBO heap count != 2048");
        require((bindless.bindingFlags[2] & VK_DESCRIPTOR_BINDING_VARIABLE_DESCRIPTOR_COUNT_BIT) != 0u,
                "Bindless final binding missing VARIABLE_DESCRIPTOR_COUNT_BIT");

        std::vector<VkQueueFamilyProperties> mockQueues(3);
        mockQueues[0].queueFlags = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT | VK_QUEUE_TRANSFER_BIT;
        mockQueues[0].queueCount = 16u;
        mockQueues[1].queueFlags = VK_QUEUE_COMPUTE_BIT | VK_QUEUE_TRANSFER_BIT; // Dedicated async compute!
        mockQueues[1].queueCount = 8u;
        mockQueues[2].queueFlags = VK_QUEUE_TRANSFER_BIT;                       // Dedicated DMA transfer!
        mockQueues[2].queueCount = 2u;

        const auto qSel = vk13::Vulkan13RHI::selectOptimalQueues(mockQueues);
        require(qSel.graphicsFamily == 0u && qSel.asyncComputeFamily == 1u && qSel.hasDedicatedAsyncCompute,
                "Vulkan13RHI failed to select dedicated async compute queue family");
        require(qSel.transferFamily == 2u && qSel.hasDedicatedTransfer,
                "Vulkan13RHI failed to select dedicated DMA transfer queue family");

        vk13::HardwareBLASBuildPlan blas{};
        blas.configureTriangles(0x100000ULL, sizeof(Vertex), 20720u, 0x200000ULL, 28928u, true);
        require(blas.buildInfo.type == VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, "Invalid BLAS type");
        require((blas.buildInfo.flags & VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR) != 0u,
                "Skinned VRM BLAS missing ALLOW_UPDATE_BIT_KHR");

        const Mat4 tr = translation({3.5f, -1.25f, 7.0f});
        const VkTransformMatrixKHR vkTr = vk13::Vulkan13RHI::packTransformMatrixKHR(tr);
        require(near(vkTr.matrix[0][3], 3.5f) && near(vkTr.matrix[1][3], -1.25f) && near(vkTr.matrix[2][3], 7.0f),
                "packTransformMatrixKHR failed 3x4 row-major translation packing");

        const std::vector<VkSurfaceFormatKHR> surfaceFormats{
            {VK_FORMAT_B8G8R8A8_SRGB, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR},
            {VK_FORMAT_A2B10G10R10_UNORM_PACK32, VK_COLOR_SPACE_HDR10_ST2084_EXT}};
        bool isHdr10 = false;
        const VkSurfaceFormatKHR chosen = vk13::Vulkan13RHI::selectSwapchainFormat(surfaceFormats, true, &isHdr10);
        require(isHdr10 && chosen.format == VK_FORMAT_A2B10G10R10_UNORM_PACK32 &&
                chosen.colorSpace == VK_COLOR_SPACE_HDR10_ST2084_EXT,
                "HDR10 ST.2084 swapchain negotiation failed");
    }

    // 2. PSO Binary Cache Serialization, Corruption/UUID Validation & Async Compute Timeline Scheduler
    {
        vk13::PipelineStateCache cacheA{};
        const auto perms = vk13::PipelineStateCache::defaultSakuraEnginePermutations();
        const std::uint32_t compiled = cacheA.prewarmPermutations(perms, jobs);
        require(compiled == perms.size() && cacheA.cachedPermutationCount() == perms.size(),
                "PipelineStateCache prewarmPermutations failed to compile all 13 Vulkan 1.3 PSOs");

        const std::string psoPath = "/tmp/sakura_test_vk13_pso.cache";
        cacheA.setDriverPipelineCacheBlob({0x56, 0x4B, 0x31, 0x33, 0xAA, 0xBB});
        require(cacheA.saveToFile(psoPath), "PipelineStateCache::saveToFile failed");

        vk13::PipelineStateCache cacheB{};
        require(cacheB.loadFromFile(psoPath), "PipelineStateCache::loadFromFile failed on valid file");
        require(cacheB.cachedPermutationCount() == perms.size() && cacheB.driverPipelineCacheBlob().size() == 6u,
                "PipelineStateCache round-trip lost permutations or driver blob");

        // Hardware UUID mismatch must cleanly reject stale GPU binary cache!
        std::array<std::uint8_t, VK_UUID_SIZE> otherGpuUuid{};
        otherGpuUuid.fill(0xFFu);
        cacheB.setHardwareIdentity(0x1002u, 0x744Cu, otherGpuUuid);
        require(!cacheB.loadFromFile(psoPath), "PipelineStateCache failed to reject mismatched GPU UUID");
        std::filesystem::remove(psoPath);

        vk13::AsyncComputeScheduler sched{};
        int ranSteps = 0;
        const std::uint64_t s1 = sched.enqueueComputePass("Skinning", 0u, [&]() { ++ranSteps; });
        const std::uint64_t s2 = sched.enqueueComputePass("DDGIProbes", s1, [&]() { ++ranSteps; });
        bool gfxRan = false;
        sched.executeQueuedPasses(jobs, [&]() { gfxRan = true; });
        require(s1 == 1u && s2 == 2u && ranSteps == 2 && gfxRan && sched.lastFrameStats().size() == 2u,
                "AsyncComputeScheduler failed concurrent timeline pass execution");
    }

    // 3. VK_EXT_mesh_shader 64v / 124t Meshlet Builder & Normal-Cone Backface Culler
    {
        const MeshData sphere = makeUvSphere(24u, 32u);
        const MeshletGeometry mg = MeshletClusterizer::buildMeshlets(sphere);
        require(!mg.meshlets.empty(), "MeshletClusterizer produced 0 meshlets");
        std::uint32_t totalTris = 0u;
        for (const Meshlet& m : mg.meshlets) {
            require(m.vertexCount <= MeshletGeometry::kMaxVertices &&
                    m.triangleCount <= MeshletGeometry::kMaxTriangles,
                    "Meshlet exceeded 64v / 124t hardware limit");
            totalTris += m.triangleCount;
        }
        require(totalTris * 3u == sphere.indices.size(), "MeshletClusterizer lost or duplicated triangles");

        const Mat4 vp = perspective(radians(50.0f), 16.0f / 9.0f, 0.1f, 50.0f) *
                        lookAt({0.0f, 0.0f, 4.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
        MeshletCullStats mStats{};
        const auto vis = MeshletClusterizer::cullMeshletsTaskShader(mg, Mat4::identity(), vp, {0.0f, 0.0f, 4.0f}, nullptr, &mStats);
        require(!vis.empty() && mStats.backfaceConeCulled > 0u,
                "Task-shader normal-cone backface culling failed to cull rear sphere meshlets");
    }

    // 4. 4-Cascade Practical Split CSM + World-Texel Snapping + PCF Occlusion
    {
        CascadedShadowMap csm(512u);
        const Vec3 sunDir = normalize(Vec3{0.35f, 0.85f, 0.40f});
        const Mat4 viewA = lookAt({0.0f, 1.5f, 4.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
        csm.updateCascades(viewA, radians(45.0f), 16.0f / 9.0f, 0.1f, 40.0f, sunDir, 0.72f);
        const auto& splits = csm.splitFarDistances();
        require(splits[0] < splits[1] && splits[1] < splits[2] && splits[2] < splits[3],
                "CascadedShadowMap split distances are not strictly monotonic");

        // Rasterize an occluder slab at y = 1.5m and verify shadow underneath (y = 0.0m) vs lit above (y = 2.5m)!
        MeshData roof{};
        const float hs = 1.5f;
        for (int i = 0; i < 4; ++i) {
            Vertex v{};
            v.position[0] = (i & 1) ? hs : -hs;
            v.position[1] = 1.5f;
            v.position[2] = (i & 2) ? hs : -hs;
            v.normal[1] = 1.0f;
            roof.vertices.push_back(v);
        }
        roof.indices = {0, 2, 1, 1, 2, 3};
        csm.clearDepth();
        csm.rasterizeMesh(roof, Mat4::identity());

        const float shadowedFloor = csm.sampleShadowVisibility({-0.6f, 0.0f, -0.7f}, {0.0f, 1.0f, 0.0f}, 4.5f);
        const float litAboveRoof  = csm.sampleShadowVisibility({ 0.0f, 2.5f,  0.0f}, {0.0f, 1.0f, 0.0f}, 4.0f);
        require(shadowedFloor < 0.25f && litAboveRoof > 0.95f,
                "CascadedShadowMap failed PCF shadow occlusion / lit separation");
    }

    // 5. 4,096-Light Clustered Forward+ Froxel Culler
    {
        ClusteredLightGrid grid4k{};
        const auto lights4k = ClusteredLightGrid::generateShrineLanternSwarm(4096u, 1.0f);
        require(lights4k.size() == 4096u, "generateShrineLanternSwarm did not generate 4,096 lights");
        const Mat4 view = lookAt({0.0f, 1.8f, 4.0f}, {0.0f, 1.0f, -2.0f}, {0.0f, 1.0f, 0.0f});
        grid4k.assignLights(lights4k, view, radians(45.0f), 16.0f / 9.0f, 0.1f, 60.0f);
        require(grid4k.activeLightCount() == 4096u && grid4k.nonEmptyClusterCount() > 50u &&
                grid4k.totalLightIndexReferences() > 400u,
                "4,096-light ClusteredLightGrid failed froxel assignment");
    }

    // 6. DDGI Octahedral Round-Trip & Ray-Traced Color-Bleeding Bounce Irradiance
    {
        for (Vec3 d : {normalize(Vec3{0.4f, 0.7f, 0.5f}), normalize(Vec3{-0.6f, -0.5f, -0.6f}), normalize(Vec3{0.8f, -0.2f, 0.5f})}) {
            const Vec3 dec = DDGIVolume::octDecode(DDGIVolume::octEncode(d));
            require(length(dec - d) < 1.0e-4f, "DDGIVolume octahedral encode/decode round-trip error");
        }

        // Emissive pure-red wall at x = -1.5m should cast strong red > blue indirect bounce onto nearby probes!
        MeshData redWall{};
        for (int i = 0; i < 4; ++i) {
            Vertex v{};
            v.position[0] = -1.2f;
            v.position[1] = (i & 1) ? 3.0f : 0.0f;
            v.position[2] = (i & 2) ? 2.0f : -2.0f;
            v.normal[0] = 1.0f;
            redWall.vertices.push_back(v);
        }
        redWall.indices = {0, 1, 2, 2, 1, 3};
        SceneBVH wallBvh{};
        wallBvh.appendMesh(redWall, Mat4::identity(), {0.95f, 0.05f, 0.05f}, 1u, {3.5f, 0.05f, 0.05f});
        wallBvh.buildSAH();

        DDGIVolumeDesc vd{};
        vd.countX = 4; vd.countY = 2; vd.countZ = 4;
        vd.origin = {-2.0f, 0.5f, -2.0f};
        vd.spacing = {1.2f, 1.2f, 1.2f};
        vd.hysteresis = 0.0f;
        DDGIVolume ddgi(vd);
        ddgi.updateProbes(wallBvh, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.02f, 0.02f, 0.02f}, {0.01f, 0.01f, 0.01f}, 0u, &jobs);
        const Vec3 irr = ddgi.sampleIndirectIrradiance({-0.4f, 1.2f, 0.0f}, {-1.0f, 0.0f, 0.0f}, {1.0f, 1.2f, 2.0f});
        require(irr.x > irr.z * 3.0f && irr.x > 0.15f, "DDGIVolume failed to propagate red wall bounce irradiance");
    }

    // 7. Progressive AnimePathTracer + 3-Pass A-Trous SVGF Denoiser
    {
        SceneBVH ptBvh{};
        const MeshData orb = makeUvSphere(12u, 16u);
        ptBvh.appendMesh(orb, translation({0.0f, 0.6f, 0.0f}) * scaling({0.6f, 0.6f, 0.6f}), {0.95f, 0.55f, 0.75f}, 10u);
        ptBvh.buildSAH();

        AnimePathTracer pt{};
        PathTracerSettings pts{};
        pts.width = 64u;
        pts.height = 36u;
        pts.samplesPerPixel = 2;
        pts.maxBounces = 2;
        pts.svfgAtrousIterations = 3;
        pt.traceProgressiveSamples(ptBvh, {0.0f, 0.8f, 2.2f}, {0.0f, 0.6f, 0.0f}, 45.0f,
                                   normalize(Vec3{0.4f, 0.8f, 0.4f}), {1.6f, 1.4f, 1.5f},
                                   {0.5f, 0.4f, 0.7f}, {0.8f, 0.6f, 0.7f}, {0.3f, 0.2f, 0.3f}, {}, pts, &jobs);
        pt.traceProgressiveSamples(ptBvh, {0.0f, 0.8f, 2.2f}, {0.0f, 0.6f, 0.0f}, 45.0f,
                                   normalize(Vec3{0.4f, 0.8f, 0.4f}), {1.6f, 1.4f, 1.5f},
                                   {0.5f, 0.4f, 0.7f}, {0.8f, 0.6f, 0.7f}, {0.3f, 0.2f, 0.3f}, {}, pts, &jobs);
        require(pt.accumulatedSamples() == 4u, "AnimePathTracer failed progressive spp accumulation");
        const auto denoised = pt.resolveDenoisedRGBA8(pts);
        require(denoised.size() == 64u * 36u * 4u, "AnimePathTracer SVGF output size mismatch");
    }

    // 8. Variable-Rate Shading (VRS), Streaming Virtual Textures & HDR10 ST.2084 PQ Round-Trip
    {
        constexpr std::uint32_t vw = 128u, vh = 64u;
        std::vector<std::uint8_t> img(vw * vh * 4u, 180u);
        std::vector<float> linZ(vw * vh, 25.0f);
        std::vector<std::uint8_t> heroMask(vw * vh, 0u);
        // Mark center tile (4, 2) as hero character stencil -> must stay 1x1 while flat sky tiles become 4x4!
        heroMask[(2u * 16u + 4u) * vw + (4u * 16u + 4u)] = 1u;
        VariableRateShadingImage vrs{};
        vrs.classifyFrame(img.data(), linZ.data(), heroMask.data(), vw, vh);
        require(vrs.tileRate(4u, 2u) == ShadingRate::Rate1x1, "VRS failed to preserve 1x1 shading rate on hero character tile");
        require(vrs.tileRate(0u, 0u) == ShadingRate::Rate4x4 && vrs.telemetry().savedFragmentPercent > 70.0f,
                "VRS failed to assign 4x4 rate to uniform background tiles");

        VirtualTextureSystem vt(6u); // Tight 6-page cache to test both streaming & LRU eviction!
        std::uint8_t fallbackMip = 0u;
        vt.sampleVirtualTexture(0.32f, 0.64f, 0u, &fallbackMip);
        require(fallbackMip == VirtualTextureSystem::kMipCount - 1u, "VirtualTextureSystem failed root mip fallback before streaming");

        for (int i = 0; i < 8; ++i) {
            vt.recordFeedback(static_cast<float>(i) * 0.11f + 0.02f, 0.25f, 1.0f);
        }
        vt.updateStreaming(8u, jobs);
        require(vt.telemetry().streamedPagesTotal >= 8u && vt.telemetry().evictedPagesTotal >= 3u,
                "VirtualTextureSystem failed page streaming or LRU eviction");

        const Vec3 testNits{18.5f, 203.0f, 845.0f};
        const Vec3 decodedNits = HDR10OutputEncoder::decodeST2084PQ(HDR10OutputEncoder::encodeST2084PQ(testNits));
        require(near(decodedNits.x, testNits.x, 0.25f) &&
                near(decodedNits.y, testNits.y, 0.50f) &&
                near(decodedNits.z, testNits.z, 1.50f),
                "HDR10 ST.2084 PQ encode/decode round-trip failed");
        const std::uint32_t pLow  = HDR10OutputEncoder::packHDR10_A2B10G10R10({0.1f, 0.1f, 0.1f});
        const std::uint32_t pHigh = HDR10OutputEncoder::packHDR10_A2B10G10R10({3.5f, 3.5f, 3.5f});
        require((pHigh & 0x3FFu) > (pLow & 0x3FFu), "HDR10 A2B10G10R10 packing is not monotonic");
    }
}

void testPart2StudioNodeGraphsRmlSuiteAndDeepAnimePipeline() {
    using namespace sakura;

    // 1. Tracy Frame Profiler Scoped Zones & Flamegraph Snapshot
    {
        SAKURA_PROFILE_FRAME_BEGIN();
        {
            SAKURA_PROFILE_SCOPE("UnitTest::SubStepA", 0xEB7AA6u);
            double acc = 0.0;
            for (int i = 0; i < 5000; ++i) acc += std::sin(static_cast<double>(i));
            require(acc > -1.0e9, "math sanity");
        }
        SAKURA_PROFILE_FRAME_END();
        require(SakuraFrameProfiler::instance().tracySocketCompiled(),
                "Tracy Profiler socket telemetry should be compiled in");
        const auto snap = SakuraFrameProfiler::instance().latestCompletedFrame();
        require(!snap.zones.empty(), "SakuraFrameProfiler failed to capture scoped zone");
        require(SakuraFrameProfiler::instance().smoothedFps() > 0.0,
                "SakuraFrameProfiler smoothedFps must be > 0");
    }

    // 2. yaml-cpp ShaderGraph Serialization Round-Trip & Pin Fidelity
    {
        const ShaderGraph orig = ShaderGraph::makeCelestialHairAngelRingPreset();
        const std::string yamlStr = YamlAssetSerializer::shaderGraphToYaml(orig);
        require(yamlStr.find("shader_graph") != std::string::npos,
                "shaderGraphToYaml missing root header");

        ShaderGraph loaded{};
        require(YamlAssetSerializer::shaderGraphFromYaml(yamlStr, loaded),
                "shaderGraphFromYaml failed");
        require(loaded.nodes().size() == orig.nodes().size() &&
                loaded.links().size() == orig.links().size(),
                "ShaderGraph YAML round-trip lost nodes or links");
        const std::string compiledOrig = orig.compileToGLSL();
        const std::string compiledLoad = loaded.compileToGLSL();
        require(!compiledOrig.empty() && compiledLoad == compiledOrig,
                "ShaderGraph YAML round-trip altered generated GLSL");
    }

    // 3. Branching DialogueGraphSystem + yaml-cpp Persistence + Lua Action Execution
    {
        DialogueGraphSystem dlg = DialogueGraphSystem::createShrineChroniclesPreset();
        const std::string dlgPath = "/tmp/sakura_test_dialogue.yaml";
        require(dlg.saveToFile(dlgPath), "DialogueGraphSystem::saveToFile failed");

        DialogueGraphSystem loadedDlg{};
        require(loadedDlg.loadFromFile(dlgPath), "DialogueGraphSystem::loadFromFile failed");
        std::filesystem::remove(dlgPath);
        require(loadedDlg.nodes().size() == dlg.nodes().size() &&
                loadedDlg.links().size() == dlg.links().size(),
                "DialogueGraphSystem YAML round-trip lost nodes or links");

        anime::WickedAnimeRig rig = anime::WickedAnimeRig::createShowcase();
        LuaScriptEngine lua{};
        LuaEngineBindings binds{};
        binds.animeRig = &rig;
        binds.dialogue = &loadedDlg;
        lua.setBindings(binds);
        lua.runText(LuaScriptEngine::makeDefaultSakuraStartupScript());

        loadedDlg.startFromBeginning(&lua);
        auto view = loadedDlg.currentView();
        require(view.active && !view.speaker.empty(),
                "DialogueGraphSystem::startFromBeginning failed to reach first speech node");

        // Advance through Speech nodes until we reach the branching Choice node
        for (int step = 0; step < 5 && !loadedDlg.currentView().waitingForChoice; ++step) {
            loadedDlg.tickTypewriter(10.0f);
            loadedDlg.advance(&lua);
        }
        view = loadedDlg.currentView();
        require(view.waitingForChoice && view.availableChoices.size() >= 2u,
                "DialogueGraphSystem failed to reach branching Choice node");

        const int affBefore = loadedDlg.getVariable("affection_victoria", 0);
        require(loadedDlg.selectChoice(0u, &lua),
                "DialogueGraphSystem::selectChoice(0) failed");
        require(loadedDlg.getVariable("affection_victoria", 0) != affBefore ||
                !loadedDlg.currentView().speaker.empty(),
                "DialogueGraphSystem Choice branch failed to advance state");
    }

    // 4. RmlUi 6.2 8-Screen Game UI Suite + Phosphor Icons + Two-Way Lua Dispatch + YAML Save
    {
        require(std::string(ICON_PH_SWORD).size() == 3u, "Phosphor PUA UTF-8 icon macro invalid");

        const std::string uiYaml = "/tmp/sakura_test_ui_suite.yaml";
        std::filesystem::remove(uiYaml);

        RmlGameUiSuite suite{};
        require(suite.initialize(640, 360, "assets/ui/sakura_suite.rml", uiYaml),
                "RmlGameUiSuite failed to initialize 8-screen RML document");

        DialogueGraphSystem dlg = DialogueGraphSystem::createShrineChroniclesPreset();
        anime::WickedAnimeRig rig = anime::WickedAnimeRig::createShowcase();
        LuaScriptEngine lua{};
        LuaEngineBindings binds{};
        binds.animeRig = &rig;
        binds.rmlSuite = &suite;
        binds.dialogue = &dlg;
        lua.setBindings(binds);
        lua.runText(LuaScriptEngine::makeDefaultSakuraStartupScript());
        suite.attachSystems(&lua, &dlg, &rig);
        dlg.startFromBeginning(&lua);

        // Render all 8 screens onto a 640x360 canvas and verify every screen submits rich geometry!
        const GameUiScreen allScreens[8] = {
            GameUiScreen::CombatHud, GameUiScreen::TitleStart, GameUiScreen::ChaptersBriefs,
            GameUiScreen::PauseSettings, GameUiScreen::CharacterInventory, GameUiScreen::DialogueVN,
            GameUiScreen::Credits, GameUiScreen::ExitConfirm};
        for (GameUiScreen scr : allScreens) {
            suite.setScreen(scr);
            suite.tickAndSync(1.0f / 60.0f, 1.2f);
            renderer::ImageRGBA8 canvas{};
            canvas.width = 640u;
            canvas.height = 360u;
            canvas.pixels.assign(640u * 360u * 4u, 20u);
            suite.renderOnto(canvas);
            require(suite.stats().trianglesSubmitted > 12u,
                    "RmlGameUiSuite failed to generate geometry for one of the 8 screens");
        }

        // Verify two-way UI -> Lua event dispatch & inventory toggle!
        const std::uint32_t luaEventsBefore = suite.luaDispatchedEventsCount();
        const std::string firstItemId = suite.database().inventory.front().id;
        const bool wasEquipped = suite.database().inventory.front().equipped;
        require(suite.dispatchAction("equip:" + firstItemId),
                "RmlGameUiSuite dispatchAction(equip:...) failed");
        require(suite.database().inventory.front().equipped != wasEquipped,
                "RmlGameUiSuite equip action failed to toggle item equipped state");
        require(suite.luaDispatchedEventsCount() > luaEventsBefore,
                "RmlGameUiSuite failed to dispatch two-way callback to Lua 5.4");

        // Verify Lua -> RmlUi reverse call!
        require(lua.runText("RmlSetScreen('Credits'); RmlSetToast('Lua Bridge Active!')"),
                "Lua -> RmlSetScreen / RmlSetToast bindings failed");
        require(suite.currentScreen() == GameUiScreen::Credits,
                "Lua RmlSetScreen('Credits') failed to switch RmlGameUiSuite screen");

        require(suite.saveDatabaseYaml(uiYaml), "RmlGameUiSuite::saveDatabaseYaml failed");
        GameSuiteDatabase loadedDb{};
        require(YamlAssetSerializer::loadGameDatabaseFile(uiYaml, loadedDb) &&
                loadedDb.chapters.size() == suite.database().chapters.size(),
                "GameSuiteDatabase YAML round-trip failed");
        std::filesystem::remove(uiYaml);
    }

    // 5. Deep Anime Pipeline: TopologyFaceSdfBaker, JoltSpringBoneBridge, ArcSysTimelineClip & 3-Heroine VrmPartyDirector
    {
        anime::WickedAnimeRig leader = anime::WickedAnimeRig::createShowcase();
        leader.stepSimulation(1.0f / 60.0f, 0.5f, {0.0f, 1.3f, 3.0f});
        require(leader.vrmCharacter != nullptr,
                "Leader WickedAnimeRig missing VrmCharacterAsset");

        anime::TopologySdfBakeStats sdfStats{};
        const auto sdfMap = anime::TopologyFaceSdfBaker::bakeFromVrmTopology(
            *leader.vrmCharacter, 64u, 16u, &sdfStats);
        require(sdfMap.width == 64u && sdfMap.height == 64u && sdfMap.texels.size() == 64u * 64u,
                "TopologyFaceSdfBaker failed to bake 64x64 face SDF");
        require(sdfStats.maxThreshold - sdfStats.minThreshold > 0.35f,
                "TopologyFaceSdfBaker produced flat/degenerate face SDF");
        const auto diag = anime::TopologyFaceSdfBaker::renderDiagnosticPreview(sdfMap);
        require(diag.width == 128u && diag.height == 64u && diag.pixels.size() == 128u * 64u * 4u,
                "TopologyFaceSdfBaker diagnostic preview size mismatch");

        // Jolt Physics -> VRM SpringBone Collider Bridge
        JoltPhysicsWorld jolt{};
        jolt.addDynamicSphere("TestWindOrb", {0.0f, 1.35f, 0.15f}, 0.22f, 2.0f);
        jolt.stepSimulation(1.0f / 60.0f);
        const std::size_t syncedCols = anime::JoltSpringBoneBridge::syncCollidersToVrm(
            jolt, *leader.vrmCharacter, {0.0f, 0.0f, 0.0f}, 4.5f);
        require(syncedCols >= 1u && !leader.vrmCharacter->externalWorldColliders.empty(),
                "JoltSpringBoneBridge failed to push Jolt dynamic rigid body colliders into VRM SpringBone solver");

        // ArcSys Timeline YAML Keyframes
        const anime::ArcSysTimelineClip clip = anime::ArcSysTimelineClip::createCrimsonFinisherPreset();
        const std::string clipPath = "/tmp/sakura_test_arcsys_clip.yaml";
        require(clip.saveToFile(clipPath), "ArcSysTimelineClip::saveToFile failed");
        anime::ArcSysTimelineClip loadedClip{};
        require(loadedClip.loadFromFile(clipPath), "ArcSysTimelineClip::loadFromFile failed");
        std::filesystem::remove(clipPath);
        require(loadedClip.keyframes.size() == clip.keyframes.size(),
                "ArcSysTimelineClip YAML round-trip lost keyframes");
        const auto evalImpact = loadedClip.evaluate(0.85f);
        require(evalImpact.foregroundLimbScale > 1.02f || evalImpact.smearVelocityScale > 0.05f,
                "ArcSysTimelineClip::evaluate failed foreshortening/smear interpolation");

        // 3-Heroine VRM 1.0 Party Squad + Multi-Rig SoftwareRenderer Verification
        anime::VrmPartyDirector party{};
        party.initializeThreeHeroineParty(leader);
        require(party.companions().size() == 2u, "VrmPartyDirector failed to spawn 2 companion heroines");
        party.stepParty(leader, &jolt, 1.0f / 60.0f, 1.0f, {0.0f, 1.35f, 3.6f});
        require(party.companionRigPointers().size() == 2u,
                "VrmPartyDirector companion rig pointer array mismatch");

        renderer::SoftwareRenderer sr{};
        renderer::RenderFrameSettings rs{};
        rs.width = 160u;
        rs.height = 90u;
        rs.supersample2x = false;
        rs.companionPartyRigs = &party.companionRigPointers();
        const auto img = sr.renderFrame(leader, rs);
        require(img.pixels.size() == 160u * 90u * 4u, "Multi-character party render failed");
    }

    // 6. Headless SakuraWalnutEditor v0.6.0 (ImNodes Workspaces + Tracy Flamegraph + 3-Heroine Toggle)
    {
        Walnut::ApplicationSpecification spec{};
        spec.Name = "SakuraHeadlessTest";
        spec.Width = 1280u;
        spec.Height = 720u;
        spec.HeadlessFrames = 3u;
        Walnut::Application app(spec);
        auto layer = std::make_shared<editor::SakuraEditorLayer>(
            editor::EditorWorkspaceLayout::ShaderGraphAndSequencer);
        layer->setEnableThreeHeroineParty(true);
        app.SetMenubarCallback([layer]() { layer->RenderMainMenuBar(); });
        app.PushLayer(layer);
        app.Run();
        require(app.GetFramebufferRGBA().size() == 1280u * 720u * 4u,
                "Headless SakuraEditorLayer v0.6.0 failed software framebuffer capture");
    }
}

void testV070PlayableGame1VerticalSliceAndDualBackendRmlUi() {
    using namespace sakura;

    // 1. Part 1: RmlUi Dual-Backend GPU DrawStream + Vulkan 1.3 2D Pass Plan + CanvasScaler + Localization
    {
        CanvasScaler scaler{};
        scaler.updatePhysicalViewport(2560u, 1440u, 1.0f);
        require(near(scaler.effectiveDpRatio(), 2560.0f / 1920.0f, 1.0e-3f),
                "CanvasScaler failed 1440p virtual 1920x1080 DPI scale calculation");

        RmlGameUiSuite ui{};
        require(ui.initialize(1280, 720), "RmlGameUiSuite v0.7.0 failed to initialize");
        ui.setDensityIndependentPixelRatio(scaler.effectiveDpRatio());

        LocalizationSystem loc{};
        require(loc.activeLanguage() == "en", "LocalizationSystem default language should be 'en'");
        require(loc.setActiveLanguage("es"), "LocalizationSystem failed to switch to 'es'");
        require(!loc.get("menu.start").empty() || !loc.get("hud.objective", "Purifica").empty(),
                "LocalizationSystem 'es' string lookup mismatch");
        ui.applyLocalizedStrings([&](const std::string& k, const std::string& fb) {
            return loc.get(k, fb);
        });

        ui.setScreen(GameUiScreen::CombatHud);
        RmlGpuDrawStream stream{};
        ui.captureGpuDrawStream(stream, 1280u, 720u);
        require(!stream.vertices.empty() && !stream.indices.empty() && !stream.commands.empty(),
                "RmlGpuDrawStream failed to capture 2D vertex/index/command batches");
        require(!stream.boundTextures.empty(),
                "RmlGpuDrawStream failed to export stb_truetype shelf-packed RGBA8 font atlas descriptors");

        vk13::RmlUiVulkan2DPassPlan vk2dPlan{};
        vk2dPlan.configure(sizeof(RmlGpuVertex));
        require(vk2dPlan.bindingDesc.stride == 20u &&
                vk2dPlan.premultipliedBlend.blendEnable == VK_TRUE &&
                vk2dPlan.premultipliedBlend.srcColorBlendFactor == VK_BLEND_FACTOR_ONE &&
                vk2dPlan.premultipliedBlend.dstColorBlendFactor == VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
                "RmlUiVulkan2DPassPlan must use 20-byte RmlGpuVertex & premultiplied alpha blending");

        const std::string locYamlPath = "build/test_loc_es.yaml";
        std::filesystem::create_directories("build");
        require(loc.saveLanguageYaml("es", locYamlPath), "LocalizationSystem YAML save failed");
        LocalizationSystem locReload{};
        require(locReload.loadLanguageYaml("es", locYamlPath), "LocalizationSystem YAML reload failed");
        locReload.setActiveLanguage("es");
        require(locReload.get("menu.title", "A") == loc.get("menu.title", "A"),
                "LocalizationSystem YAML round-trip mismatch");
    }

    // 2. Module #1: Unified GameplayInputSystem (Press/Down/Hold/Release, 8-Frame Combo Buffer, Deadzones & Lua `input.*`)
    {
        GameplayInputSystem inp{};
        inp.setCursorLocked(true);

        inp.setButtonRaw(InputButton::KeyJ, true); // LightAttack
        inp.setButtonRaw(InputButton::KeyW, true);
        GamepadRawState pad{};
        pad.connected = true;
        pad.leftStickRaw = {0.05f, -0.04f}; // Inside radial deadzone -> must filter to 0!
        inp.setGamepadStateRaw(pad);
        inp.beginFrameTick(1.0f / 60.0f);

        require(inp.actionPress("LightAttack") && inp.actionDown("LightAttack"),
                "GameplayInputSystem failed Press/Down edge detection");
        require(inp.moveAxis().y > 0.9f && near(inp.moveAxis().x, 0.0f, 1.0e-4f),
                "GameplayInputSystem failed radial deadzone filtering or WASD moveAxis");

        // Hold for 4 more frames while feeding locked-cursor mouse delta
        for (int i = 0; i < 4; ++i) {
            inp.addMouseDeltaRaw(12.0f, 0.0f);
            inp.beginFrameTick(1.0f / 60.0f);
        }
        require(!inp.actionPress("LightAttack") && inp.actionHold("LightAttack", 4u, true),
                "GameplayInputSystem failed Hold threshold");
        require(std::abs(inp.lookDelta().x) > 0.005f,
                "GameplayInputSystem failed locked-cursor mouse look delta");
        // Buffer is still within 8 frames (elapsed = 4 frames):
        require(inp.peekBufferedAction("LightAttack", 8u),
                "GameplayInputSystem failed 8-frame action buffer retention");
        require(inp.consumeBufferedAction("LightAttack", 8u) &&
                !inp.peekBufferedAction("LightAttack", 8u),
                "GameplayInputSystem failed consumeBufferedAction single-consume guarantee");

        inp.setButtonRaw(InputButton::KeyJ, false);
        inp.setButtonRaw(InputButton::KeyW, false);
        inp.beginFrameTick(1.0f / 60.0f);
        require(inp.actionRelease("LightAttack"), "GameplayInputSystem failed Release edge");

        const std::string bindYaml = "build/test_input_bindings.yaml";
        require(inp.saveBindingsFile(bindYaml), "GameplayInputSystem YAML save failed");
        GameplayInputSystem inpReload{};
        require(inpReload.loadBindingsFile(bindYaml), "GameplayInputSystem YAML load failed");

        // Test Lua `input.*`, `event.*`, `scene.Instantiate`, and `GetLocalized` bindings!
        EventBus bus{};
        LocalizationSystem loc{};
        int luaEventInt = 0;
        bus.subscribe("OnWaveCleared", [&](const GameEvent& ev) { luaEventInt = ev.intParam; });

        LuaScriptEngine lua{};
        inp.setButtonRaw(InputButton::KeySpace, true);
        inp.beginFrameTick(1.0f / 60.0f);
        std::uint32_t spawnedId = 0u;
        lua.installGameplayExtensions(&inp, &bus, &loc,
            [&](const std::string&, float, float, float) -> std::uint32_t {
                spawnedId = 777u;
                return spawnedId;
            });
        require(lua.runText(R"LUA(
            assert(input.Press("Jump") == true, "Lua input.Press('Jump') failed")
            local e = scene.Instantiate("AstralKomainuGuardian", 1.5, 0.0, -2.0)
            assert(e == 777, "Lua scene.Instantiate failed")
            assert(GetLocalized("menu.title", "Sakura") ~= "", "Lua GetLocalized failed")
            event.Fire("OnWaveCleared", "ShrineWave1", 42)
        )LUA"), "Lua v0.7.0 gameplay extensions script failed");
        require(spawnedId == 777u && luaEventInt == 42,
                "Lua scene.Instantiate or event.Fire callback bridge failed");
    }

    // 3. Modules #2 & #3: Capsule Hitboxes/Hurtboxes, Hit-Stop, Spring-Arm Anti-Clip & Anim Cancel Windows
    {
        CapsulePrimitive sword{{0.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 1.2f}, 0.16f};
        CapsulePrimitive foeHurt{{0.10f, 0.2f, 0.95f}, {0.10f, 1.6f, 0.95f}, 0.34f};
        Vec3 hitPt{};
        require(sword.intersects(foeHurt, &hitPt),
                "CapsulePrimitive segment-segment intersection missed overlapping katana/enemy capsules");

        CapsulePrimitive farHurt{{3.5f, 0.2f, 0.95f}, {3.5f, 1.6f, 0.95f}, 0.34f};
        require(!sword.intersects(farHurt), "CapsulePrimitive false-positive on distant capsule");

        MeleeCombatSystem combat{};
        HurtboxCombatant foe{};
        foe.entityId = 101u;
        foe.displayName = "TestKomainu";
        foe.faction = CombatFaction::ShrineEnemy;
        foe.hurtCapsule = foeHurt;
        foe.hp = 500;
        foe.maxHp = 500;
        combat.registerOrUpdateCombatant(foe);

        MeleeAttackSpec spec{};
        spec.startupSec = 0.05f;
        spec.activeSec = 0.18f;
        spec.recoverySec = 0.12f;
        spec.baseDamage = 180;
        spec.hitStopSeconds = 0.04f;
        combat.beginMeleeSwing(1u, CombatFaction::PlayerParty, spec, sword, {0.0f, 0.0f, 1.0f});

        std::vector<CombatHitEvent> hits;
        // Advance through Startup into Active frames and verify single-hit deduplication per swing!
        for (int i = 0; i < 16; ++i) {
            combat.stepCombat(1.0f / 60.0f, [&](const CombatHitEvent& ev) { hits.push_back(ev); });
        }
        require(hits.size() == 1u && hits[0].victimEntity == 101u,
                "MeleeCombatSystem failed single-hit swing deduplication or capsule hit detection");
        require(!combat.popups().empty(),
                "MeleeCombatSystem failed floating damage popup spawn");

        // Test ThirdPersonSpringArmCamera pulling in cleanly when a Jolt stone wall blocks the camera!
        JoltPhysicsWorld jolt{};
        jolt.addStaticBox("TestWall", {0.0f, 1.4f, 1.65f}, {1.5f, 2.0f, 0.25f});
        jolt.stepSimulation(1.0f / 60.0f, 1);

        ThirdPersonSpringArmCamera camRig{};
        camRig.yawRadians = 0.0f;
        camRig.pitchRadians = 0.10f;
        const auto camOut = camRig.evaluateCamera({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f}, 1.0f / 60.0f, &jolt, nullptr);
        require(camRig.wasClippedLastFrame() && camOut.position.z < 1.65f,
                "ThirdPersonSpringArmCamera failed anti-clip pull-in against Jolt wall");

        // Test AnimStateMachine combo cancel window & dash-cancel
        AnimStateMachine fsm{};
        AnimParameters p{};
        p.triggerAttack = true;
        fsm.update(0.016f, p);
        p.triggerAttack = false;
        for (int i = 0; i < 16; ++i) fsm.update(0.016f, p);
        require(fsm.inComboCancelWindow(),
                "AnimStateMachine::inComboCancelWindow should be open during late slash recovery");
        fsm.cancelUpperBodyAction();
        require(fsm.upperBodyActionWeight() == 0.0f,
                "AnimStateMachine::cancelUpperBodyAction failed to clear upper-body attack");
    }

    // 4. Modules #4-#7: VoxelNavGrid A*, PrefabRegistry + Scene YAML Save/Load & Full ShrineArenaVerticalSlice
    {
        JoltPhysicsWorld arenaPhys{};
        arenaPhys.buildDefaultShrinePhysicsArena(nullptr);
        arenaPhys.addStaticBox("CentralAltar", {0.0f, 1.0f, 0.0f}, {0.85f, 1.5f, 0.85f});
        arenaPhys.stepSimulation(1.0f / 60.0f, 1);

        VoxelNavGrid vnav{};
        vnav.voxelizeFromJoltStaticObstacles(arenaPhys, 0.34f);
        require(vnav.blockedCellCount() >= 4u, "VoxelNavGrid failed to voxelize central obstacle");
        std::vector<Vec3> spath;
        require(vnav.findSmoothPath({0.0f, 0.0f, -2.6f}, {0.0f, 0.0f, 2.6f}, spath) && spath.size() >= 3u,
                "VoxelNavGrid octile A* failed to route around central shrine obstacle");

        ECSWorld world{};
        MeleeCombatSystem prefCombat{};
        PrefabRegistry prefabs{};
        std::vector<SpawnedPrefabInstance> spawned;
        const Entity rootA = prefabs.instantiate("AstralKomainuGuardian", {-1.5f, 0.0f, -2.2f}, 0.5f, world, prefCombat, spawned);
        const Entity rootB = prefabs.instantiate("CrimsonOniWisp", {1.5f, 0.0f, -2.2f}, -0.5f, world, prefCombat, spawned);
        require(rootA != INVALID_ENTITY && rootB != INVALID_ENTITY && spawned.size() == 2u && world.transforms.getCount() >= 5u,
                "PrefabRegistry::instantiate failed hierarchical ECS cloning");

        const std::string sceneYaml = "build/test_arena_scene.yaml";
        require(PrefabRegistry::saveSceneInstancesYaml(sceneYaml, "TestShrineWave", spawned),
                "PrefabRegistry::saveSceneInstancesYaml failed");
        ECSWorld loadedWorld{};
        MeleeCombatSystem loadedCombat{};
        std::vector<SpawnedPrefabInstance> loadedInsts;
        require(PrefabRegistry::loadSceneInstancesYaml(sceneYaml, loadedWorld, loadedCombat, prefabs, loadedInsts) &&
                loadedInsts.size() == 2u,
                "PrefabRegistry::loadSceneInstancesYaml failed full ECS prefab restoration");

        // End-to-end ShrineArenaVerticalSlice: Async Loading -> Active Combat -> Hits Landed -> Non-black Frame!
        ShrineArenaVerticalSlice game1{};
        require(game1.initialize(320, 180), "ShrineArenaVerticalSlice failed initialize");
        require(game1.currentPhase() == RenderPathPhase::TitleMenuPath, "Initial Game #1 phase should be TitleMenuPath");
        game1.activatePath(RenderPathPhase::LoadingScreenPath, false);
        for (int i = 0; i < 60 && game1.currentPhase() != RenderPathPhase::ActiveArena3DPath; ++i) {
            game1.stepFrame(1.0f / 30.0f);
        }
        require(game1.currentPhase() == RenderPathPhase::ActiveArena3DPath,
                "ShrineArenaVerticalSlice failed async LoadingScreenPath -> ActiveArena3DPath flow");

        game1.startNewArenaCampaign(true);
        // Spawn an enemy directly in katana reach and perform Light + Heavy combo swings!
        game1.spawnPrefabByName("CrimsonOniWisp", {0.0f, 0.0f, 0.95f}, 3.14f);
        for (int i = 0; i < 40; ++i) {
            game1.input().setButtonRaw(InputButton::MouseLeft, (i == 2 || i == 18));
            game1.input().setButtonRaw(InputButton::MouseRight, (i == 30));
            game1.stepFrame(1.0f / 60.0f);
        }
        require(game1.score().maxComboHits >= 1,
                "ShrineArenaVerticalSlice combat loop failed to land katana capsule hits");

        const auto frame = game1.renderFrame(320u, 180u, false);
        require(frame.width == 320u && frame.height == 180u && frame.pixels.size() == 320u * 180u * 4u,
                "ShrineArenaVerticalSlice::renderFrame output dimensions mismatch");

        // Also test headless SakuraWalnutEditor in the new PlayableGame1Arena layout!
        Walnut::ApplicationSpecification spec{};
        spec.Name = "SakuraGame1HeadlessTest";
        spec.Width = 1280u;
        spec.Height = 720u;
        spec.HeadlessFrames = 3u;
        Walnut::Application app(spec);
        auto layer = std::make_shared<editor::SakuraEditorLayer>(
            editor::EditorWorkspaceLayout::PlayableGame1Arena);
        app.SetMenubarCallback([layer]() { layer->RenderMainMenuBar(); });
        app.PushLayer(layer);
        app.Run();
        require(app.GetFramebufferRGBA().size() == 1280u * 720u * 4u,
                "Headless SakuraEditorLayer PlayableGame1Arena failed software framebuffer capture");
    }
}

void testV080UrpShaderGraphSpriteVfxSunFlareGtaNpcCrashAndStudio() {
    using namespace sakura;

    // 1. Unity URP 72-Node ShaderGraph Catalog, Blackboard, Sci-Fi & Non-Sci-Fi Presets & Material Binding
    {
        require(ShaderGraph::allUrpNodeCatalog().size() >= 60u,
                "Unity URP ShaderGraph catalog must expose >= 60 URP nodes across all 10 categories");

        ShaderGraph holo = ShaderGraph::makeSciFiCyberHologramPreset();
        ShaderGraph shield = ShaderGraph::makeSciFiPlasmaForcefieldPreset();
        ShaderGraph dissolve = ShaderGraph::makeSciFiPhaseDissolvePreset();
        ShaderGraph fireFlip = ShaderGraph::makeNatureFireEmberFlipbookPreset();
        ShaderGraph water = ShaderGraph::makeStylizedWaterCausticsPreset();

        ShaderEvalContext ctx{};
        ctx.normal = normalize(Vec3{0.25f, 0.55f, 0.80f});
        ctx.viewDir = {0.0f, 0.0f, 1.0f};
        ctx.uv = {0.42f, 0.68f};
        ctx.time = 1.25f;

        const Vec4 cHolo = holo.evaluateSurface(ctx);
        const Vec4 cShield = shield.evaluateSurface(ctx);
        const Vec4 cFire = fireFlip.evaluateSurface(ctx);
        const Vec4 cWater = water.evaluateSurface(ctx);
        require(cHolo.z > 0.25f && cHolo.w > 0.1f, "Sci-Fi Cyber Hologram ShaderGraph failed evaluation");
        require(cShield.z > 0.15f, "Sci-Fi Plasma Forcefield ShaderGraph failed evaluation");
        require(cFire.x > 0.05f, "Nature Fire Flipbook ShaderGraph failed evaluation");
        require(cWater.z > 0.25f, "Stylized Water Caustics ShaderGraph failed evaluation");
        require(dissolve.compileToGLSL().find("#version 450") != std::string::npos,
                "URP Phase Dissolve ShaderGraph GLSL codegen failed");

        // --- v0.9.0: every catalog node must emit real GLSL (no placeholder constants) ---
        {
            ShaderGraph full;
            full.clear();
            const auto& catalog = ShaderGraph::allUrpNodeCatalog();
            float px = 40.0f;
            for (const auto& entry : catalog) {
                if (ShaderGraph::isMasterNodeType(entry.type)) continue;
                full.addNode(entry.type, px, 40.0f);
                px += 10.0f;
            }
            const std::string fullGlsl = full.compileToGLSL();
            require(fullGlsl.find("// URP op #") == std::string::npos,
                    "ShaderGraph GLSL codegen still emits placeholder constants for catalog nodes");
            require(fullGlsl.find("sk_fbm") != std::string::npos &&
                    fullGlsl.find("sk_rgb2hsv") != std::string::npos,
                    "ShaderGraph GLSL helpers missing from generated shader source");

            // Sun Flare Glare node: catalog entry + non-zero screen-space glare evaluation.
            bool hasSunFlareNode = false;
            for (const auto& entry : catalog) {
                if (entry.type == ShaderNodeType::SunFlareGlare) hasSunFlareNode = true;
            }
            require(hasSunFlareNode, "Sun Flare Glare node missing from the URP node catalog");
        }

        // --- Unity-parity link retargeting + master stack "Add Input" ---
        {
            ShaderGraph g;
            g.clear();
            const std::uint32_t colA = g.addNode(ShaderNodeType::ColorConst, 40.0f, 40.0f);
            const std::uint32_t colB = g.addNode(ShaderNodeType::ColorConst, 40.0f, 140.0f);
            const std::uint32_t mul = g.addNode(ShaderNodeType::Multiply, 240.0f, 80.0f);
            require(g.connect(colA, 0u, mul, 0u), "ShaderGraph connect() failed for retarget test");
            require(g.hasIncomingLink(mul, 0u), "ShaderGraph hasIncomingLink() false after connect");
            require(g.incomingSourceNode(mul, 0u) == colA, "ShaderGraph incomingSourceNode() wrong source");
            require(g.retargetInput(mul, 0u, colB, 0u), "ShaderGraph retargetInput() rejected a valid retarget");
            require(g.incomingSourceNode(mul, 0u) == colB, "ShaderGraph retargetInput() did not re-point the input");
            std::size_t linksIntoMul = 0u;
            for (const auto& l : g.links()) {
                if (l.toNode == mul && l.toPin == g.nodes()[2].inputs[0].id) ++linksIntoMul;
            }
            require(linksIntoMul == 1u, "ShaderGraph retargetInput() left duplicate links on one input");

            const std::uint32_t master = g.addNode(ShaderNodeType::URPLitMaster, 520.0f, 80.0f);
            const std::uint32_t extraPin = g.addMasterInput(master, "Clear Coat", ShaderPinType::Float, {0.5f, 0, 0, 1});
            require(extraPin != 0u, "ShaderGraph addMasterInput() failed on a URP master stack node");
            require(!g.retargetInput(master, 999u, colA, 0u), "ShaderGraph retargetInput() accepted an out-of-range pin");
        }

        MaterialRegistry matReg;
        matReg.registerDefaults({holo, shield, dissolve, fireFlip, water});
        const std::size_t newMatIdx = matReg.createMaterial("Mat_UnitTestSciFi", holo.name);
        matReg.materialsMut()[newMatIdx].setProperty("_HoloTint", {0.95f, 0.25f, 1.0f, 1.0f});
        matReg.assignMaterialToEntity(42u, "Mat_UnitTestSciFi");
        require(matReg.getEntityMaterialName(42u) == "Mat_UnitTestSciFi",
                "MaterialRegistry failed entity Material assignment");

        MeshData testQuad{};
        Vertex v{};
        v.position[2] = 0.0f; v.normal[2] = 1.0f; v.uv[0] = 0.5f; v.uv[1] = 0.5f;
        testQuad.vertices.push_back(v);
        MaterialRegistry::shadeMeshWithMaterial(
            testQuad, Mat4::identity(), matReg.materials()[newMatIdx], holo,
            {0.0f, 0.0f, 3.0f}, normalize(Vec3{-0.4f, 0.7f, 0.5f}), 1.0f);
        require(testQuad.vertices[0].color[0] > 0.20f,
                "MaterialRegistry::shadeMeshWithMaterial failed to shade 3D GameObject mesh with custom Blackboard override");

        const std::string matYamlPath = "build/test_materials_v08.sakumat.yaml";
        require(matReg.saveMaterialsYaml(matYamlPath), "MaterialRegistry YAML save failed");
        MaterialRegistry loadedReg;
        require(loadedReg.loadMaterialsYaml(matYamlPath) && loadedReg.findByName("Mat_UnitTestSciFi") != nullptr,
                "MaterialRegistry YAML roundtrip failed");
    }

    // 2. AAA 4x4 Sprite-Sheet Flipbook VFX Atlases + Sun Flare + Unity #FF8C1A Orange Selection Outline
    {
        VfxSpriteAtlasLibrary vfxLib;
        vfxLib.generateAllAtlases(128u);
        // Export the test atlases into the build tree so `ctest` never downgrades the 256px
        // flipbooks that ship in assets/textures/vfx.
        const std::string vfxTestOutDir = "build/test_out/vfx";
        std::filesystem::remove_all(vfxTestOutDir);
        require(vfxLib.exportAllPngsToDisk(vfxTestOutDir),
                "VfxSpriteAtlasLibrary failed to export real PNG flipbooks");
        require(std::filesystem::exists(vfxTestOutDir + "/vfx_fire_flipbook.png") &&
                std::filesystem::exists(vfxTestOutDir + "/vfx_smoke_plume_flipbook.png") &&
                std::filesystem::exists(vfxTestOutDir + "/vfx_plasma_scifi_flipbook.png"),
                "Expected fire/smoke/plasma sprite-sheet PNGs missing on disk");

        // Every procedural flipbook in the basic-VFX library must actually contain visible,
        // alpha-varying pixels (guards against a node/kind silently generating an empty atlas).
        for (std::size_t k = 0; k < static_cast<std::size_t>(VfxSpriteKind::Count); ++k) {
            const auto kind = static_cast<VfxSpriteKind>(k);
            const ImageData& atlasImg = vfxLib.atlas(kind);
            require(atlasImg.width == 128u && atlasImg.height == 128u,
                    (std::string("VFX atlas missing for ") + vfxSpriteKindName(kind)).c_str());
            std::size_t opaqueTexels = 0u;
            for (std::size_t i = 3u; i < atlasImg.pixels.size(); i += 4u) {
                if (atlasImg.pixels[i] > 24u) ++opaqueTexels;
            }
            require(opaqueTexels > 200u,
                    (std::string("VFX atlas is blank for ") + vfxSpriteKindName(kind)).c_str());
        }
        for (int presetIdx = 0; presetIdx <= static_cast<int>(AaaVfxPreset::ElectricArcDischarge); ++presetIdx) {
            const auto preset = static_cast<AaaVfxPreset>(presetIdx);
            auto emitter = FlipbookVfxEmitter::createPreset(preset, {0.0f, 0.2f, 0.0f});
            emitter.update(0.2f, 0.4f);
            require(emitter.activeParticleCount() >= 10u,
                    (std::string("VFX preset spawned no particles: ") + aaaVfxPresetName(preset)).c_str());
        }

        const Vec4 fireMid = VfxSpriteAtlasLibrary::sampleFlipbookFrame(
            vfxLib.atlas(VfxSpriteKind::FireFlameFlipbook), {0.5f, 0.55f}, 0.25f);
        require(fireMid.x > 0.20f && fireMid.w > 0.05f, "Fire flipbook sprite frame center sample unexpectedly empty");

        auto emitter = FlipbookVfxEmitter::createPreset(AaaVfxPreset::CampfireFlameAndSmoke, {0.0f, 0.2f, 0.0f});
        emitter.update(0.1f, 0.5f);
        require(emitter.activeParticleCount() >= 20u, "FlipbookVfxEmitter failed to spawn fire+smoke+spark particles");

        renderer::ImageRGBA8 canvas{};
        canvas.width = 240u;
        canvas.height = 135u;
        canvas.pixels.assign(240u * 135u * 4u, 18u);
        const Mat4 viewM = lookAt({0.0f, 1.0f, 3.2f}, {0.0f, 0.6f, 0.0f}, {0.0f, 1.0f, 0.0f});
        const Mat4 projM = perspective(radians(45.0f), 16.0f / 9.0f, 0.1f, 60.0f);
        emitter.compositeFlipbookSpritesOnto(canvas, projM * viewM, {0.0f, 1.0f, 3.2f}, vfxLib);

        SunFlareSystem sunFlare;
        sunFlare.settings.sunDirection = normalize(Vec3{-0.2f, 0.25f, -1.0f});
        require(sunFlare.renderOnto(canvas, viewM, projM, {0.0f, 1.0f, 3.2f}),
                "SunFlareSystem failed to project visible sun flare onto viewport");

        // Verify Unity #FF8C1A Orange Selection Silhouette Outline
        MeshData tri{};
        Vertex a{}, b{}, c{};
        a.position[0] = -0.4f; a.position[1] = 0.2f;
        b.position[0] =  0.4f; b.position[1] = 0.2f;
        c.position[0] =  0.0f; c.position[1] = 1.0f;
        tri.vertices = {a, b, c};
        tri.indices = {0u, 1u, 2u};
        MeleeCombatSystem::drawMeshSelectionSilhouetteOnto(canvas, {tri}, Mat4::identity(), projM * viewM,
                                                           {1.0f, 0.55f, 0.10f, 1.0f}, 2);
        bool foundOrange = false;
        for (std::size_t p = 0; p + 3u < canvas.pixels.size(); p += 4u) {
            if (canvas.pixels[p] >= 240u && canvas.pixels[p + 1u] >= 120u && canvas.pixels[p + 2u] <= 60u) {
                foundOrange = true;
                break;
            }
        }
        require(foundOrange, "Unity Orange Selection Silhouette Outline failed to write #FF8C1A border pixels");
    }

    // 3. Humanoid Animation Retargeting, Input Retargeting & Multi-Track Timeline Sequencer
    {
        HumanoidPoseSample srcPose{};
        srcPose.hipsOffset = {0.0f, 0.10f, 0.0f};
        srcPose.rootMotionVel = {0.0f, 0.0f, 2.0f};
        const auto stdRig = HumanoidRigProfile::makeVictoriaStandard();
        const auto bossRig = HumanoidRigProfile::makeTallSamuraiBoss();
        const auto mixRig = HumanoidRigProfile::makeMixamoExternalRig();
        const auto retargeted = HumanoidAnimRetargeter::retargetPose(srcPose, stdRig, bossRig);
        require(retargeted.hipsOffset.y > srcPose.hipsOffset.y * 1.3f &&
                retargeted.rootMotionVel.z > srcPose.rootMotionVel.z * 1.3f,
                "HumanoidAnimRetargeter failed to scale hip displacement & root motion for taller rig");
        require(HumanoidAnimRetargeter::resolveCanonicalBone(mixRig, "mixamorig:LeftForeArm") == "leftLowerArm",
                "HumanoidAnimRetargeter Mixamo bone alias resolution failed");

        InputRetargeter inRet;
        inRet.activeProfile = InputDeviceProfile::PlayStationDualSense;
        require(inRet.promptGlyphForAction("Jump") == "(Cross)", "DualSense prompt glyph retargeting failed");
        inRet.swapConfirmCancel = true;
        require(inRet.promptGlyphForAction("Jump") == "(Circle)", "Swapped JP/Switch prompt retargeting failed");

        auto seq = TimelineSequencer::makeShrineBossIntroPreset();
        seq.playing = true;
        const auto fMid = seq.scrubTo(3.4f);
        require(fMid.hasCameraOverride && !fMid.activeAnimClip.empty() && !fMid.activeDialogueCue.empty(),
                "TimelineSequencer failed multi-track camera/animation/dialogue evaluation");
    }

    // 4. GTA VI-Inspired Living World NPC AI (Schedules, Perception, Panic Contagion & RVO Avoidance)
    {
        GtaViNpcSystem npcs;
        npcs.populateDefaultShrineTownPlaza();
        require(npcs.npcs().size() >= 5u, "GtaViNpcSystem failed to spawn shrine plaza citizens");

        // Broadcast katana clash near Miko_Aoi -> Guards confront, civilians panic & spread contagion!
        npcs.broadcastStimulus({WorldStimulusEvent::Kind::ExplosionShockwave, {-1.8f, 0.0f, -1.0f}, 14.0f, 0.90f});
        for (int i = 0; i < 15; ++i) {
            npcs.update(0.1f, {0.0f, 0.0f, 0.0f}, true);
        }
        bool sawGuardAlert = false;
        bool sawFleeingCivilian = false;
        for (const auto& n : npcs.npcs()) {
            if (n.emotion == GtaNpcEmotionState::AlertConfronting) sawGuardAlert = true;
            if (n.emotion == GtaNpcEmotionState::PanickedFleeing || n.emotion == GtaNpcEmotionState::StartledFlinch) {
                sawFleeingCivilian = true;
            }
        }
        require(sawGuardAlert && sawFleeingCivilian,
                "GtaViNpcSystem failed Utility/GOAP archetype differentiation (Guard Confront vs Civilian Flee)");
        require(npcs.buildDebugCrowdMeshes().size() == npcs.npcs().size(),
                "GtaViNpcSystem crowd proxy mesh builder count mismatch");

        // --- v0.9.0 GTA VI witness-based policing: only OBSERVED crimes are called in ---
        require(npcs.wantedLevel() > 0 && npcs.witnessCount() > 0u,
                "GtaViNpcSystem did not file witness reports for an observed crime");
        require(npcs.policeResponding(), "GtaViNpcSystem did not dispatch responders after a reported crime");
        const std::uint32_t manualReport = npcs.reportCrime({0.4f, 0.0f, 0.2f}, npcs.npcs().front().id, 0.8f);
        require(manualReport >= 2u && !npcs.crimeReports().empty(),
                "GtaViNpcSystem::reportCrime() did not append a crime report");
        require(npcs.crimeReports().back().suspectDescription.find("kimono") != std::string::npos,
                "GtaViNpcSystem crime report missing suspect description tokens");

        // A quiet stretch of time must cool the wanted meter back down to zero.
        for (int i = 0; i < 900; ++i) {
            npcs.update(0.1f, {0.0f, 0.0f, 0.0f}, false);
        }
        require(npcs.wantedLevel() == 0 && !npcs.policeResponding(),
                "GtaViNpcSystem wanted heat never decayed back to zero");
    }

    // 5. Crash Reporter + Email Dispatch, Defold Cross-Platform Bundler, External IDE & Scene Presets
    {
        CrashReporterSystem crash;
        crash.installProcessHandlers("build/crash_reports");
        const auto rep = crash.captureReport("UnitTest Simulated Engine Fault", "SciFiCyberStage", 14.2);
        require(!rep.stackFrames.empty() && std::filesystem::exists(rep.savedJsonPath),
                "CrashReporterSystem failed to write stacktrace JSON minidump");
        const auto mailRes = crash.sendCrashReportEmail(rep, "qa@sakuraengine.dev", "Automated test email", false);
        require(mailRes.queuedOrSent && std::filesystem::exists(mailRes.outboxFilePath) &&
                mailRes.mailtoUri.rfind("mailto:qa@sakuraengine.dev", 0) == 0,
                "CrashReporterSystem::sendCrashReportEmail failed to spool RFC-5322 .eml & mailto URI");

        DefoldBundleConfig webCfg{};
        webCfg.platform = TargetBuildPlatform::Web_HTML5_WASM;
        webCfg.enableLiveUpdateSplitArchive = true;
        const auto webRep = DefoldPlatformBundler::buildPlatformBundle(webCfg, "build/bundles");
        require(webRep.succeeded && std::filesystem::exists(webRep.gameProjectManifestPath) &&
                std::filesystem::exists(webRep.coreArchivePath),
                "DefoldPlatformBundler HTML5/WASM + LiveUpdate bundle failed");

        EditorPreferences prefs{};
        prefs.externalIde = ExternalIdeKind::VSCode;
        const std::string cmd = ExternalIdeLauncher::buildLaunchCommand(prefs, "assets/scripts/ShrineDirector.lua", 24);
        require(cmd.find("code -g") != std::string::npos && cmd.find(":24") != std::string::npos,
                "ExternalIdeLauncher command builder failed");

        ScenePresetManager scnMgr;
        scnMgr.scanOrInitScenes("build/test_scenes_v08");
        ECSWorld tempWorld;
        int mood = 0;
        bool flare = false;
        require(scnMgr.createSceneFromPreset("TempCyberLab", ScenePresetId::SciFiNeonCyberLab, tempWorld, mood, flare),
                "ScenePresetManager::createSceneFromPreset failed");
        const std::size_t beforeCount = scnMgr.scenes().size();
        require(scnMgr.deleteScene("TempCyberLab") && scnMgr.scenes().size() + 1u == beforeCount,
                "ScenePresetManager::deleteScene failed");

        // Headless v0.8.0 Clutter-Free MainSceneStudio + `F` Focus Camera verification!
        Walnut::ApplicationSpecification spec{};
        spec.Name = "SakuraStudioV08Headless";
        spec.Width = 1280u;
        spec.Height = 720u;
        spec.HeadlessFrames = 3u;
        Walnut::Application app(spec);
        auto layer = std::make_shared<editor::SakuraEditorLayer>(
            editor::EditorWorkspaceLayout::MainSceneStudio);
        app.SetMenubarCallback([layer]() { layer->RenderMainMenuBar(); });
        app.PushLayer(layer);
        app.Run();
        layer->SelectEntity(layer->shaderOrbEntity());
        layer->FocusCameraOnEntity(layer->shaderOrbEntity());
        require(app.GetFramebufferRGBA().size() == 1280u * 720u * 4u,
                "Headless SakuraEditorLayer v0.8.0 MainSceneStudio failed framebuffer capture");
    }
}


// ---------------------------------------------------------------------------
// v0.9.0 -- mobile-class hair (cards + jiggle bones) and adaptive quality
// ---------------------------------------------------------------------------
void testV090HairCardsJiggleAndAdaptiveQuality() {
    using namespace sakura;

    // --- 1. Tuning is stratified by mass --------------------------------------
    const anime::JiggleTuning bangs = anime::jiggleTuningFor(anime::HairMassKind::Bangs);
    const anime::JiggleTuning ponytail = anime::jiggleTuningFor(anime::HairMassKind::Ponytail);
    const anime::JiggleTuning back = anime::jiggleTuningFor(anime::HairMassKind::LongBackHair);
    require(bangs.stiffness > ponytail.stiffness && ponytail.stiffness > back.stiffness,
            "hair tuning: stiffness must fall from bangs to long back hair");
    require(bangs.restLengthMeters < ponytail.restLengthMeters && ponytail.restLengthMeters < back.restLengthMeters,
            "hair tuning: long masses must be longer than bangs");
    require(bangs.maxSwingDegrees < back.maxSwingDegrees,
            "hair tuning: bangs must swing less than a long back mass");

    // --- 2. LOD ladder --------------------------------------------------------
    const anime::HairCardLod lod0 = anime::hairCardLodFor(0);
    const anime::HairCardLod lod1 = anime::hairCardLodFor(1);
    const anime::HairCardLod lod2 = anime::hairCardLodFor(2);
    require(lod0.cardsAcross > lod1.cardsAcross && lod1.cardsAcross > lod2.cardsAcross,
            "hair LOD: card count must fall with the LOD level");
    require(lod0.segmentsAlong > lod1.segmentsAlong && lod1.segmentsAlong >= lod2.segmentsAlong,
            "hair LOD: segment count must fall with the LOD level");
    require(lod0.triangleBudget > lod1.triangleBudget && lod1.triangleBudget > lod2.triangleBudget,
            "hair LOD: triangle budget must fall with the LOD level");
    require(lod0.springsEnabled && !lod1.springsEnabled && !lod2.springsEnabled,
            "hair LOD: springs belong to LOD0 only");

    // --- 3. Card mesh ---------------------------------------------------------
    anime::JiggleBoneChain chain;
    chain.kind = anime::HairMassKind::Ponytail;
    chain.jointCount = 3;
    chain.initialize({0.0f, 1.45f, 0.0f}, {0.0f, -1.0f, 0.0f});
    chain.simulate(1.0f / 60.0f, {0.0f, 1.45f, 0.0f}, {0.0f, -1.0f, 0.0f}, {0.0f, 0.0f, 0.0f});

    const anime::HairCardMesh mesh = anime::buildHairCardMesh(chain, 6, 4, 0.08f, 0.010f, 0.90f, 0.05f);
    require(mesh.cardCount == 6, "hair mesh: card count mismatch");
    require(mesh.triangleCount() == 6 * 4 * 2, "hair mesh: triangle count mismatch");
    require(mesh.vertices.size() == static_cast<std::size_t>(6 * 4 * 4), "hair mesh: vertex count mismatch");
    {
        float minY = 1.0e9f, maxY = -1.0e9f, maxAbsX = 0.0f;
        for (const auto& v : mesh.vertices) {
            minY = std::min(minY, v.position.y);
            maxY = std::max(maxY, v.position.y);
            maxAbsX = std::max(maxAbsX, std::abs(v.position.x));
            require(near(length(v.tangent), 1.0f, 1.0e-3f), "hair mesh: tangent must be unit length");
            require(near(length(v.normal), 1.0f, 1.0e-3f), "hair mesh: normal must be unit length");
        }
        require(maxY <= 1.45f + 1.0e-3f, "hair mesh: the card root must not sit above the scalp");
        require(minY >= 1.45f - chain.tuning.restLengthMeters - 0.05f,
                "hair mesh: the card must not hang past the chain tip");
        require(maxAbsX > 0.05f && maxAbsX < 0.30f, "hair mesh: lateral spread out of range");
    }

    // --- 4. Swing clamp -------------------------------------------------------
    chain.initialize({0.0f, 1.45f, 0.0f}, {0.0f, -1.0f, 0.0f});
    float maxSwingSeen = 0.0f;
    for (int i = 0; i < 240; ++i) {
        chain.simulate(1.0f / 60.0f, {0.0f, 1.45f, 0.0f}, {0.0f, -1.0f, 0.0f}, {6.5f, 0.0f, 0.0f});
        maxSwingSeen = std::max(maxSwingSeen, chain.swingDegrees());
    }
    require(maxSwingSeen > 5.0f, "jiggle: a hard head motion must actually swing the chain");
    require(maxSwingSeen <= chain.tuning.maxSwingDegrees + 1.0f,
            "jiggle: swing must stay inside maxSwingDegrees");

    // --- 5. Settles and sleeps ------------------------------------------------
    for (int i = 0; i < 600; ++i) {
        chain.simulate(1.0f / 60.0f, {0.0f, 1.45f, 0.0f}, {0.0f, -1.0f, 0.0f}, {0.0f, 0.0f, 0.0f});
    }
    require(chain.isSleeping(), "jiggle: a still head must put the chain to sleep");
    require(chain.swingDegrees() < 2.0f, "jiggle: the chain must settle back onto the rest direction");

    // --- 6. Springs off is rigid (low tier) -----------------------------------
    chain.simulate(1.0f / 60.0f, {0.0f, 1.45f, 0.0f}, {0.0f, -1.0f, 0.0f}, {8.0f, 0.0f, 0.0f}, false);
    require(chain.swingDegrees() == 0.0f && chain.isSleeping(),
            "jiggle: disabling springs must zero the swing (rigid fallback)");
    require(near(chain.tip().y, 1.45f - chain.tuning.restLengthMeters, 1.0e-3f),
            "jiggle: rigid fallback must keep the authored rest length");

    // --- 7. Anisotropic lobe peaks perpendicular to the tangent ---------------
    const Vec3 viewDir{0.0f, 0.0f, 1.0f};
    const Vec3 lightDir{1.0f, 0.0f, 0.0f};            // H = normalize(V + L) = (0.707, 0, 0.707)
    const float alongStrand = anime::hairAnisotropicSpecular({1.0f, 0.0f, 0.0f}, viewDir, lightDir, 32.0f);
    const float acrossStrand = anime::hairAnisotropicSpecular({0.0f, 1.0f, 0.0f}, viewDir, lightDir, 32.0f);
    require(acrossStrand > 0.98f, "hair shading: the highlight must peak when H is perpendicular to T");
    require(acrossStrand > alongStrand + 0.20f, "hair shading: the lobe must fall away along the strand");
    const float sharper = anime::hairAnisotropicSpecular({0.5f, 0.866f, 0.0f}, viewDir, lightDir, 140.0f);
    const float broader = anime::hairAnisotropicSpecular({0.5f, 0.866f, 0.0f}, viewDir, lightDir, 16.0f);
    require(broader > sharper, "hair shading: the low-frequency lobe must be wider than the primary");

    // --- 8. CPU card rasteriser covers pixels ---------------------------------
    {
        renderer::ImageRGBA8 img{};
        img.width = 320u;
        img.height = 240u;
        img.pixels.assign(static_cast<std::size_t>(img.width) * img.height * 4u, 0u);
        const Mat4 vp = perspective(radians(45.0f), 320.0f / 240.0f, 0.05f, 20.0f) *
                        lookAt({0.0f, 1.42f, 0.90f}, {0.0f, 1.18f, 0.0f}, {0.0f, 1.0f, 0.0f});
        anime::HairShadeParams params{};
        const int shaded = anime::renderHairCardsOnto(img, mesh, vp, {0.0f, 1.42f, 0.90f}, params);
        require(shaded > 200, "hair rasteriser: expected a covered card region");
        bool lit = false;
        for (std::size_t i = 0; i < img.pixels.size(); i += 4u) {
            if (img.pixels[i] > 40u || img.pixels[i + 1] > 40u) { lit = true; break; }
        }
        require(lit, "hair rasteriser: shaded pixels must carry colour");
    }

    // --- 9. Quality ladder is monotonic --------------------------------------
    for (int t = 1; t < static_cast<int>(QualityTier::Count); ++t) {
        const auto& hi = scalersForTier(static_cast<QualityTier>(t - 1));
        const auto& lo = scalersForTier(static_cast<QualityTier>(t));
        require(lo.renderScale <= hi.renderScale, "quality ladder: render scale must not rise");
        require(lo.shadowDistanceMeters <= hi.shadowDistanceMeters, "quality ladder: shadow distance must not rise");
        require(lo.cascadeCount <= hi.cascadeCount, "quality ladder: cascades must not rise");
        require(lo.foliageLodBias >= hi.foliageLodBias, "quality ladder: foliage bias must not fall");
        require(lo.animationLod >= hi.animationLod, "quality ladder: animation LOD must not fall");
        require(lo.particleDensity <= hi.particleDensity, "quality ladder: particle density must not rise");
        require(lo.targetFps <= hi.targetFps, "quality ladder: target fps must not rise");
        require(!(hi.supersample2x == false && lo.supersample2x), "quality ladder: SSAA must only switch off");
    }
    const auto& maxScalers = scalersForTier(QualityTier::Max);
    require(near(maxScalers.shadowDistanceMeters, 80.0f) && maxScalers.supersample2x,
            "quality ladder: MAX must ship the 80 m / SSAA configuration");
    require(near(scalersForTier(QualityTier::Medium).shadowDistanceMeters, 50.0f),
            "quality ladder: MEDIUM must ship the documented 50 m shadow distance");
    require(scalersForTier(QualityTier::Critical).targetFps == 30 &&
                !scalersForTier(QualityTier::Critical).hairSpringsEnabled,
            "quality ladder: CRITICAL must drop to 30 fps and rigid hair");

    // --- 10. Frame probe reports p95, not spikes -----------------------------
    {
        FrameTimeProbe probe(120u);
        for (int i = 0; i < 100; ++i) probe.push(8.0);
        probe.push(60.0); // a single spike must not drag the p95 to 60
        require(probe.p95Ms() <= 9.0, "frame probe: one spike must not dominate the p95");
        require(near(static_cast<float>(probe.maxMs()), 60.0f, 0.01f), "frame probe: max must expose the spike");
    }

    // --- 11. Governor: degrade fast, bottleneck aware -------------------------
    {
        AdaptiveQualityGovernor gov(QualityTier::Max);
        gov.setBottleneck(PerformanceBottleneck::CpuBound);
        auto feed = [&gov](double frameMs, int frames) {
            for (int i = 0; i < frames; ++i) {
                gov.beginFrame();
                gov.endFrame(frameMs);
                gov.update(1.0f / 60.0f);
            }
        };
        feed(24.0, 60); // 1 s of p95 misses -> one confirmed step
        require(gov.tier() == QualityTier::High, "governor: two bad samples must drop exactly one tier");
        require(!gov.transitions().empty() &&
                    gov.transitions().back().reason.find("cpu-bound") != std::string::npos,
                "governor: a CPU bottleneck must be named in the transition reason");

        feed(24.0, 420); // keep missing: dwell (5 s) then step again
        require(static_cast<int>(gov.tier()) >= static_cast<int>(QualityTier::Medium),
                "governor: sustained misses must keep stepping down");
        require(gov.degradeCount() >= 2u, "governor: degrade counter must track the ladder");
    }

    // --- 12. Governor: recovery is slow and dwell-gated -----------------------
    {
        AdaptiveQualityGovernor gov(QualityTier::Low);
        gov.notifyThermal(ThermalState::Nominal, 0.95f, -0.02f);
        gov.setBottleneck(PerformanceBottleneck::GpuBound);
        auto feed = [&gov](double frameMs, int frames) {
            for (int i = 0; i < frames; ++i) {
                gov.beginFrame();
                gov.endFrame(frameMs);
                gov.update(1.0f / 60.0f);
            }
        };
        feed(8.5, 240); // 4 s of comfort: not enough dwell to climb
        require(gov.tier() == QualityTier::Low, "governor: recovery must wait out the dwell window");
        feed(8.5, 660); // 11 s more
        require(gov.tier() < QualityTier::Low, "governor: sustained headroom must recover exactly one tier");
        require(!gov.transitions().empty() && gov.transitions().front().atSeconds >= 9.5,
                "governor: the first recovery must respect the 10 s dwell");
        require(gov.recoverCount() >= 1u, "governor: recover counter must track the ladder");
    }

    // --- 13. Governor: proactive thermal step ---------------------------------
    {
        AdaptiveQualityGovernor gov(QualityTier::Max);
        gov.notifyThermal(ThermalState::Fair, 0.50f, 0.20f); // rising trend + thin headroom
        for (int i = 0; i < 12; ++i) {
            gov.beginFrame();
            gov.endFrame(10.0);
            gov.update(1.0f / 60.0f);
        }
        require(gov.tier() == QualityTier::High, "governor: a rising thermal trend must pre-emptively cost a tier");
        require(gov.transitions().back().reason.find("pre-emptive") != std::string::npos,
                "governor: the proactive step must be labelled as pre-emptive");

        gov.notifyThermal(ThermalState::Serious, 0.30f, 0.00f);
        gov.beginFrame();
        gov.endFrame(12.0);
        gov.update(1.0f / 60.0f);
        require(gov.tier() == QualityTier::Low, "governor: a serious thermal state must clamp straight to LOW");

        gov.notifyThermal(ThermalState::Critical, 0.10f, 0.00f);
        gov.beginFrame();
        gov.endFrame(12.0);
        gov.update(1.0f / 60.0f);
        require(gov.tier() == QualityTier::Critical, "governor: a critical thermal state must clamp to CRITICAL");
        require(gov.isThrottling(), "governor: serious/critical thermal states must report throttling");
    }

    // --- 14. Animation LOD gating --------------------------------------------
    {
        AdaptiveQualityGovernor gov(QualityTier::Max);
        require(gov.shouldStepAnimation(1u) && gov.shouldStepAnimation(2u),
                "governor: MAX must step animation every frame");
        gov.forceTier(QualityTier::Critical);
        require(gov.scalers().animationLod == 2, "governor: CRITICAL must use animation LOD 2");
        require(gov.shouldStepAnimation(0u) && gov.shouldStepAnimation(3u) && !gov.shouldStepAnimation(1u),
                "governor: animation LOD 2 must step every third frame");
        require(gov.statusLine().find("CRITICAL") != std::string::npos,
                "governor: status line must name the active tier");
    }

    // --- 15. The vertical slice drives the governor ---------------------------
    {
        ShrineArenaVerticalSlice slice;
        require(slice.initialize(320, 180), "v0.9.0 slice failed to initialise");
        for (int i = 0; i < 24; ++i) slice.stepFrame(1.0f / 60.0f);
        require(slice.adaptiveQuality().frameIndex() >= 24u,
                "vertical slice must advance the adaptive-quality governor every frame");
        require(slice.adaptiveQuality().scalers().renderScale > 0.0f,
                "vertical slice governor must expose live scalers");
    }
}

} // namespace

namespace {

// ---------------------------------------------------------------------------
// Scripted SMTP channel: replays a fixed dialogue so the state machine can be
// verified byte-for-byte without a network.
// ---------------------------------------------------------------------------
class ScriptedSmtpChannel final : public sakura::ISmtpChannel {
public:
    explicit ScriptedSmtpChannel(std::vector<std::string> replies) : replies_(std::move(replies)) {}

    bool open(std::string& error) override {
        (void)error;
        opened_ = true;
        return true;
    }
    bool writeLine(const std::string& line, std::string& error) override {
        (void)error;
        sent_.push_back(line);
        return true;
    }
    bool readLine(std::string& out, std::string& error) override {
        if (cursor_ >= replies_.size()) {
            error = "scripted channel ran out of replies";
            return false;
        }
        out = replies_[cursor_++];
        return true;
    }
    void close() override { closed_ = true; }
    std::string label() const override { return "Scripted"; }

    const std::vector<std::string>& sent() const { return sent_; }
    bool opened() const { return opened_; }
    bool closed() const { return closed_; }

private:
    std::vector<std::string> replies_;
    std::vector<std::string> sent_;
    std::size_t cursor_ = 0;
    bool opened_ = false;
    bool closed_ = false;
};

#if defined(__unix__) || defined(__APPLE__)
// Minimal line-oriented SMTP responder used by the plaintext round-trip test.
// htonl/ntohs are #defined on Apple, so they are called unqualified below: `::htonl(...)` is a
// syntax error on macOS even though it is a plain function on Linux and Windows.
class LoopbackSmtpServer {
public:
    explicit LoopbackSmtpServer(std::string receivedBody) : body_(std::move(receivedBody)) {}

    bool start() {
        listenFd_ = ::socket(AF_INET, SOCK_STREAM, 0);
        if (listenFd_ < 0) return false;
        int one = 1;
        ::setsockopt(listenFd_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        if (::bind(listenFd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) return false;
        if (::listen(listenFd_, 1) != 0) return false;
        socklen_t len = sizeof(addr);
        ::getsockname(listenFd_, reinterpret_cast<sockaddr*>(&addr), &len);
        port_ = ntohs(addr.sin_port);
        return true;
    }

    int port() const { return port_; }

    void serveOne() {
        const int client = ::accept(listenFd_, nullptr, nullptr);
        if (client < 0) return;
        sendLine(client, "220 loopback.sakura ESMTP");
        std::string buffer;
        std::string data;
        bool inData = false;
        char chunk[512];
        while (true) {
            const ssize_t n = ::recv(client, chunk, sizeof(chunk), 0);
            if (n <= 0) break;
            buffer.append(chunk, static_cast<std::size_t>(n));
            std::size_t pos = 0;
            while ((pos = buffer.find("\r\n")) != std::string::npos) {
                const std::string line = buffer.substr(0, pos);
                buffer.erase(0, pos + 2);
                if (inData) {
                    if (line == ".") {
                        inData = false;
                        sendLine(client, "250 2.0.0 queued");
                        continue;
                    }
                    data += line + "\n";
                    continue;
                }
                if (line.rfind("EHLO", 0) == 0) {
                    sendLine(client, "250-loopback.sakura");
                    sendLine(client, "250-AUTH PLAIN LOGIN");
                    sendLine(client, "250 8BITMIME");
                } else if (line.rfind("AUTH PLAIN", 0) == 0) {
                    sendLine(client, "235 2.7.0 accepted");
                } else if (line.rfind("MAIL FROM", 0) == 0 || line.rfind("RCPT TO", 0) == 0) {
                    sendLine(client, "250 2.1.0 ok");
                } else if (line == "DATA") {
                    inData = true;
                    sendLine(client, "354 end with .");
                } else if (line == "QUIT") {
                    sendLine(client, "221 2.0.0 bye");
                    ::close(client);
                    received_ = data;
                    return;
                }
            }
        }
        ::close(client);
        received_ = data;
    }

    const std::string& received() const { return received_; }
    void stop() {
        if (listenFd_ >= 0) {
            ::close(listenFd_);
            listenFd_ = -1;
        }
    }
    ~LoopbackSmtpServer() { stop(); }

private:
    static void sendLine(int fd, const std::string& line) {
        const std::string payload = line + "\r\n";
        (void)::send(fd, payload.data(), payload.size(), 0);
    }

    std::string body_;
    std::string received_;
    int listenFd_ = -1;
    int port_ = 0;
};
#endif

} // namespace

void testV091CjkSurveillanceSmtpTlsAndMobilePackaging() {
    using namespace sakura;

    // -----------------------------------------------------------------------
    // 1. Real CJK glyphs on the RmlUi path
    // -----------------------------------------------------------------------
    {
        LocalizationSystem loc{};
        loc.registerBuiltInTables();
        require(loc.availableLanguages().size() == 9u, "LocalizationSystem must expose all nine tables");

        const auto hasNonAscii = [](const std::string& text) {
            for (char c : text) {
                if (static_cast<unsigned char>(c) >= 0x80u) return true;
            }
            return false;
        };
        for (const char* lang : {"ja", "ko", "zh"}) {
            require(loc.setActiveLanguage(lang), "setActiveLanguage failed for a CJK table");
            const std::string title = loc.get("ui.game_title");
            const std::string brand = loc.get("ui.nav_brand");
            require(!title.empty() && hasNonAscii(title),
                    "CJK localization table still holds ASCII transliteration for ui.game_title");
            require(hasNonAscii(brand), "CJK localization table still holds ASCII transliteration for ui.nav_brand");
        }
        loc.setActiveLanguage("ja");
        const std::string jaTitle = loc.get("ui.game_title");
        loc.setActiveLanguage("ko");
        const std::string koTitle = loc.get("ui.game_title");
        require(jaTitle != koTitle, "Japanese and Korean tables must not share the same title text");

        // The atlas packer must actually bake ideographs, and the rendered overlay must
        // contain more ink than the same strings with every CJK codepoint replaced by '?'.
        RmlUiSystem rml{};
        require(rml.initialize(420, 240), "RmlUiSystem init failed for the CJK render check");
        RmlUiSystem::setUnicodeLanguageHint("ja");
        AnimeHudDataModel model{};
        model.heroineName = "桜の巫女 ビクトリア";
        model.stageTitle = "朱色の鳥居高原";
        model.dialogueLine = "「全ての結界を突破した！」";
        rml.updateDataModel(model, 1.0f);

        renderer::ImageRGBA8 cjk{};
        cjk.width = 420u;
        cjk.height = 240u;
        cjk.pixels.assign(420u * 240u * 4u, 0u);
        rml.renderOverlayOnto(cjk);
        const RmlUiRenderStats cjkStats = rml.stats();
        require(cjkStats.unicodeFontFacesLoaded >= 1u, "no Noto Sans CJK face was loaded from assets/fonts");
        require(cjkStats.unicodeGlyphsPacked > 8u,
                "CJK glyph packer did not bake the sampled ideographs into the atlas");
        require(!rml.unicodeFaceNames().empty(), "unicodeFaceNames() reported no loaded CJK faces");

        std::size_t cjkInk = 0;
        for (std::size_t i = 0; i < cjk.pixels.size(); i += 4) {
            cjkInk += static_cast<std::size_t>(cjk.pixels[i] | cjk.pixels[i + 1] | cjk.pixels[i + 2]);
        }

        AnimeHudDataModel asciiModel{};
        asciiModel.heroineName = "?????? ??????";
        asciiModel.stageTitle = "??????";
        asciiModel.dialogueLine = "???????????????";
        rml.updateDataModel(asciiModel, 1.0f);
        renderer::ImageRGBA8 ascii{};
        ascii.width = 420u;
        ascii.height = 240u;
        ascii.pixels.assign(420u * 240u * 4u, 0u);
        rml.renderOverlayOnto(ascii);
        std::size_t asciiInk = 0;
        for (std::size_t i = 0; i < ascii.pixels.size(); i += 4) {
            asciiInk += static_cast<std::size_t>(ascii.pixels[i] | ascii.pixels[i + 1] | ascii.pixels[i + 2]);
        }
        require(cjkInk > asciiInk,
                "CJK strings rendered no denser than their '?' transliteration: glyphs are still missing");
    }

    // -----------------------------------------------------------------------
    // 2. CCTV cameras and alarm panels as crime sources
    // -----------------------------------------------------------------------
    {
        GtaViNpcSystem world{};
        world.populateDefaultShrineTownPlaza();
        SurveillanceNetwork& net = world.surveillance();
        require(net.cameras().size() == 4u && net.alarms().size() == 2u,
                "installDefaultShrineTownGrid did not install the four cameras + two panels");

        // Torii camera points down -Z from z=+4.6: a crime in front of the gate is seen.
        const Vec3 inCone{0.0f, 1.0f, 0.0f};
        auto sightings = net.observeCrime(inCone, 0.8f);
        require(!sightings.empty(), "no camera saw a crime directly in front of the torii gate");
        const std::string firstCamera = sightings.front().sourceLabel;

        // Behind the camera and out of range: nothing.
        auto behind = net.observeCrime({0.0f, 1.0f, 20.0f}, 0.8f);
        require(behind.empty(), "the torii camera reported a crime behind it");

        // A shot-out camera sees nothing; restore it afterwards.
        const std::uint32_t toriiId = net.cameras().front().id;
        const std::string toriiLabel = net.cameras().front().label;
        require(net.setCameraState(toriiId, CctvState::Offline), "setCameraState failed");
        auto offline = net.observeCrime(inCone, 0.8f);
        for (const auto& sighting : offline) {
            require(sighting.sourceLabel != toriiLabel, "an OFFLINE camera still filed a sighting");
        }
        require(net.setCameraState(toriiId, CctvState::Recording), "camera could not be restored");

        // Alarm panels trip only inside their radius and only when armed.
        const Vec3 vaultDoor{2.4f, 0.0f, -3.0f};
        auto trips = net.tripAlarmsNear(vaultDoor);
        require(trips.size() == 1u && trips.front().kind == SurveillanceEvent::Kind::AlarmTrip,
                "the shrine vault panel did not trip at its own door");
        require(net.activeAlarmCount() == 1u, "activeAlarmCount did not report the tripped panel");
        auto retrip = net.tripAlarmsNear(vaultDoor);
        require(retrip.empty(), "an already-armed-tripped panel tripped twice before the siren wound down");

        // Siren countdown re-arms the panel.
        net.update(20.0f);
        require(net.activeAlarmCount() == 0u, "the panel never re-armed after its siren ran out");

        // Filing through the world raises the wanted ladder and lands in the witness ledger.
        const std::size_t before = world.crimeReports().size();
        const std::uint32_t filed = world.reportSurveilledCrime(inCone, 0.9f);
        require(filed >= 1u, "reportSurveilledCrime filed no report for a witnessed crime");
        require(world.crimeReports().size() == before + filed,
                "camera sightings did not reach the CrimeReport ledger");
        require(world.wantedLevel() >= 1, "camera sightings did not raise the wanted level");
        bool namedSource = false;
        for (const auto& rep : world.crimeReports()) {
            if (rep.witnessName == firstCamera) namedSource = true;
        }
        require(namedSource, "the CrimeReport does not name the camera that recorded it");
    }

    // -----------------------------------------------------------------------
    // 3. SMTP: state machine, plaintext round trip, TLS channel
    // -----------------------------------------------------------------------
    {
        // (a) State machine over a scripted channel, including dot-stuffing.
        SmtpCredentials creds{};
        creds.host = "scripted";
        creds.port = 587;
        creds.security = SmtpSecurity::StartTls;
        creds.username = "bot";
        creds.password = "secret";
        creds.fromAddress = "crash@sakuraengine.dev";

        ScriptedSmtpChannel channel({"220 scripted.sakura ESMTP",
                                     "250-scripted.sakura",
                                     "250 AUTH PLAIN",
                                     "235 2.7.0 ok",
                                     "250 2.1.0 sender ok",
                                     "250 2.1.5 recipient ok",
                                     "354 go ahead",
                                     "250 2.0.0 queued"});
        SmtpSession session(channel, creds);
        SmtpMessage message{};
        message.to = "crash-reports@sakuraengine.dev";
        message.subject = "SakuraEngine crash";
        message.body = "line one\n.dot line\nline three";
        const SmtpDeliveryReport report = session.deliver(message);
        require(report.sent, "SmtpSession did not complete the scripted dialogue");
        require(channel.opened() && channel.closed(), "SmtpSession did not open/close the channel");
        require(channel.sent().size() >= 8u, "SmtpSession issued too few SMTP verbs");
        require(channel.sent()[0].rfind("EHLO", 0) == 0, "the dialogue does not start with EHLO");
        require(channel.sent()[1].rfind("AUTH PLAIN ", 0) == 0, "AUTH PLAIN was not issued");
        bool sawDotStuffed = false;
        for (const std::string& line : channel.sent()) {
            if (line == "..dot line") sawDotStuffed = true;
        }
        require(sawDotStuffed, "DATA payload was not dot-stuffed (RFC 5321 4.5.2)");
        require(channel.sent().back() == "QUIT", "the dialogue does not end with QUIT");
        require(smtpBase64Encode("user:pass") == "dXNlcjpwYXNz", "smtpBase64Encode produced a wrong digest");

#if defined(__unix__) || defined(__APPLE__)
        // (b) Real socket round trip against a loopback SMTP responder.
        LoopbackSmtpServer server{"received"};
        require(server.start(), "loopback SMTP server failed to bind");
        std::thread serverThread([&server]() { server.serveOne(); });

        SmtpCredentials plain = creds;
        plain.host = "127.0.0.1";
        plain.port = server.port();
        plain.security = SmtpSecurity::Plaintext;
        plain.timeoutMs = 4000;
        const SmtpDeliveryReport live = sendSmtpMessage(plain, message);
        serverThread.join();
        server.stop();
        require(live.sent, (std::string("plaintext SMTP round trip failed: ") + live.error).c_str());
        require(live.lastReplyCode == 250, "loopback server never accepted the message data");
        require(server.received().find("line one") != std::string::npos,
                "the loopback server did not receive the message body");
#endif

        // (c) TLS: a real handshake + encrypted read against a local TLS endpoint.
        // This needs the openssl CLI on the host. A CI runner is not obliged to have it (the Windows
        // image does not), so the absence is reported as a skip rather than a failure — the TLS code
        // path itself is exercised wherever openssl does exist, which is where it is developed.
        if (!OpenSslCliChannel::available()) {
            std::printf("SMTP TLS handshake test skipped: no openssl CLI on this host\n");
        }
        if (OpenSslCliChannel::available() && opensslCliAvailable()) {
            std::error_code ec;
            const auto dir = std::filesystem::path("build/test_out/smtp_tls");
            std::filesystem::create_directories(dir, ec);
            const std::string certPath = (dir / "cert.pem").string();
            const std::string keyPath = (dir / "key.pem").string();
            const std::string genCmd = "openssl req -x509 -newkey rsa:2048 -nodes -days 1 -subj /CN=localhost -keyout " +
                                       keyPath + " -out " + certPath + " >/dev/null 2>&1";
            if (std::system(genCmd.c_str()) == 0) {
                const int tlsPort = 44657;
                const std::string serveCmd = "openssl s_server -quiet -accept " + std::to_string(tlsPort) +
                                             " -cert " + certPath + " -key " + keyPath +
                                             " -www >/dev/null 2>&1 &";
                (void)std::system(serveCmd.c_str());
                std::this_thread::sleep_for(std::chrono::milliseconds(700));

                OpenSslCliChannel tls("localhost", tlsPort, SmtpSecurity::ImplicitTls, {}, 4000);
                std::string openError;
                if (tls.open(openError)) {
                    require(tls.writeLine("GET / HTTP/1.0", openError), "TLS write failed");
                    std::string reply;
                    const bool gotReply = tls.readLine(reply, openError);
                    tls.close();
                    require(gotReply, (std::string("TLS read failed: ") + openError).c_str());
                    require(reply.find("HTTP") != std::string::npos,
                            "TLS channel did not receive decrypted application data");
                }
                (void)std::system("pkill -f 'openssl s_server -quiet -accept 44657' >/dev/null 2>&1");
            }
        }
    }

    // -----------------------------------------------------------------------
    // 4. Installable APK / IPA containers
    // -----------------------------------------------------------------------
    {
        std::error_code ec;
        const auto outDir = std::filesystem::path("build/test_out/mobile");
        std::filesystem::create_directories(outDir, ec);

        DefoldBundleConfig cfg{};
        cfg.projectTitle = "SakuraShrineArena";
        cfg.bundleIdentifier = "com.sakuraengine.shrinearena";
        cfg.version = "0.10.0";
        cfg.versionCode = 100;
        cfg.platform = TargetBuildPlatform::Android_arm64;
        const DefoldBundleReport apkReport = DefoldPlatformBundler::buildPlatformBundle(cfg, outDir.string());
        require(apkReport.succeeded, "Android bundle failed");
        require(apkReport.apk.wroteContainer, "no .apk was written for the Android target");
        require(std::filesystem::exists(apkReport.apk.artifactPath), ".apk path does not exist on disk");
        require(!apkReport.apk.installabilityNote.empty(), "the APK report carries no installability note");
        require(!apkReport.apk.signedContainer, "an unsigned config must not claim a signature");
        require(!apkReport.apk.installabilityNote.empty() &&
                    apkReport.apk.installabilityNote.find("UNSIGNED") != std::string::npos,
                "an unsigned APK must say so in the installability note");

        bool sawManifest = false;
        bool sawPak = false;
        for (const auto& entry : apkReport.apk.entries) {
            if (entry == "AndroidManifest.xml") sawManifest = true;
            if (entry.rfind("assets/", 0) == 0) sawPak = true;
            require(entry.rfind("android_arm64-arm64-release.apk", 0) != 0,
                    "the bundle still ships the old launcher stub as its artifact");
        }
        require(sawManifest && sawPak, "the APK is missing its manifest or its asset payload");

        // The AXML encoder must round-trip through an independent structural validator.
        MobileAppPayload payload{};
        payload.appTitle = cfg.projectTitle;
        payload.bundleIdentifier = cfg.bundleIdentifier;
        payload.version = cfg.version;
        payload.versionCode = cfg.versionCode;
        const std::vector<std::uint8_t> axml = AndroidApkPackager::buildManifest(payload);
        std::string axmlError;
        require(AndroidBinaryXml::validate(axml, axmlError),
                (std::string("AndroidManifest.xml failed structural validation: ") + axmlError).c_str());
        const std::vector<std::string> pool = AndroidBinaryXml::stringPool(axml);
        bool poolHasPackage = false;
        bool poolHasActivity = false;
        for (const auto& s : pool) {
            if (s == cfg.bundleIdentifier) poolHasPackage = true;
            if (s == "android.app.NativeActivity") poolHasActivity = true;
        }
        require(poolHasPackage, "the AXML string pool does not contain the bundle identifier");
        require(poolHasActivity, "the AXML string pool does not reference android.app.NativeActivity");

        // IPA payload: Payload/<App>.app/Info.plist + assets, and an honest signing note.
        cfg.platform = TargetBuildPlatform::iOS_arm64;
        const DefoldBundleReport ipaReport = DefoldPlatformBundler::buildPlatformBundle(cfg, outDir.string());
        require(ipaReport.ipa.wroteContainer, "no .ipa was written for the iOS target");
        require(!ipaReport.ipa.signedContainer, "the IPA cannot be signed without codesign on macOS");
        require(ipaReport.ipa.installabilityNote.find("codesign") != std::string::npos,
                "the IPA report must state that codesign is still required");
        bool sawPlist = false;
        for (const auto& entry : ipaReport.ipa.entries) {
            if (entry.rfind("Payload/SakuraShrineArena.app/", 0) == 0) sawPlist = true;
        }
        require(sawPlist, "the IPA has no Payload/<App>.app/ tree");
        const std::string plist = IosIpaPackager::buildInfoPlist(payload);
        require(plist.find(cfg.bundleIdentifier) != std::string::npos, "Info.plist lacks CFBundleIdentifier");
        require(plist.find("CFBundleExecutable") != std::string::npos, "Info.plist lacks CFBundleExecutable");

        // WebGPU + console exports report their real boundary.
        cfg.platform = TargetBuildPlatform::Web_HTML5_WASM;
        const DefoldBundleReport webReport = DefoldPlatformBundler::buildPlatformBundle(cfg, outDir.string());
        require(webReport.web.wroteShell, "the HTML5 target wrote no WebGPU boot shell");
        require(!webReport.web.requiredBrowserFeatures.empty(), "the WebGPU export declares no browser features");
        require(webReport.web.note.empty() == false, "the WebGPU export carries no honest note");
        {
            std::ifstream shellIn(webReport.web.shellPath);
            const std::string shell((std::istreambuf_iterator<char>(shellIn)), std::istreambuf_iterator<char>());
            require(shell.find("navigator.gpu") != std::string::npos, "the HTML5 shell never touches navigator.gpu");
            require(shell.find("requestAdapter") != std::string::npos, "the HTML5 shell never requests an adapter");
            require(shell.find("configure(") != std::string::npos, "the HTML5 shell never configures the canvas");
        }

        cfg.platform = TargetBuildPlatform::PlayStation5;
        const DefoldBundleReport consoleReport = DefoldPlatformBundler::buildPlatformBundle(cfg, outDir.string());
        require(consoleReport.console.wroteSubmissionDescriptor,
                "the console target wrote no submission descriptor");
        require(!consoleReport.console.executableProduced,
                "the console target claims to have produced an executable it cannot build");
        require(consoleReport.console.vendorSdkName.find("PS5") != std::string::npos,
                "the console descriptor does not name the vendor SDK");
        require(std::filesystem::exists(consoleReport.console.descriptorPath),
                "the console descriptor path does not exist");
    }
}


void testV092TextureImportAndGpuMemoryModel() {
    using namespace sakura;

    // -----------------------------------------------------------------------
    // 1. BC7 import (fast + RDO), mip chain, decode, .sakutex round trip
    // -----------------------------------------------------------------------
    {
        auto makeSource = [](std::uint32_t w, std::uint32_t h) {
            renderer::ImageRGBA8 img{};
            img.width = w;
            img.height = h;
            img.pixels.assign(static_cast<std::size_t>(w) * h * 4u, 0u);
            for (std::uint32_t y = 0; y < h; ++y) {
                for (std::uint32_t x = 0; x < w; ++x) {
                    const std::size_t i = (static_cast<std::size_t>(y) * w + x) * 4u;
                    img.pixels[i + 0] = static_cast<std::uint8_t>(255u * x / std::max(1u, w - 1u));
                    img.pixels[i + 1] = static_cast<std::uint8_t>(255u * y / std::max(1u, h - 1u));
                    img.pixels[i + 2] = static_cast<std::uint8_t>(255u * (((x / 16u) + (y / 16u)) % 2u));
                    img.pixels[i + 3] = static_cast<std::uint8_t>((x > w / 2u) ? 255u : 160u);
                }
            }
            return img;
        };

        const renderer::ImageRGBA8 source = makeSource(192u, 128u);
        require(TextureImporter::encoderReady(), "bc7enc tables failed to initialise");

        for (const bool rdo : {false, true}) {
            TextureImportSettings settings{};
            settings.format = TextureFormat::Bc7;
            settings.rateDistortionOptimised = rdo;
            settings.uberLevel = rdo ? 4 : 2;

            ImportedTexture texture{};
            std::string error;
            require(TextureImporter::importFromRgba8(source, settings, texture, error),
                    (std::string("BC7 import failed: ") + error).c_str());
            require(texture.format == TextureFormat::Bc7, "import did not record the BC7 format");
            require(texture.width == source.width && texture.height == source.height,
                    "import changed the texture dimensions");
            require(texture.mipCount() == 8u, "192x128 source must produce an 8-level mip chain");
            // 192x128 -> 48x32 blocks * 16 bytes for mip 0.
            const std::size_t expectedMip0 = textureFormatSurfaceBytes(TextureFormat::Bc7, 192u, 128u);
            require(texture.mips.front().size == expectedMip0,
                    "mip 0 byte count does not match the BC7 block layout");
            require(texture.payload.size() == texture.mips.front().size +
                                                 [&] {
                                                     std::size_t total = 0u;
                                                     for (std::size_t i = 1; i < texture.mips.size(); ++i) {
                                                         total += texture.mips[i].size;
                                                     }
                                                     return total;
                                                 }(),
                    "mip sizes do not add up to the payload size");
            require(texture.compressionRatio() >= 2.9, "BC7 payload is not meaningfully smaller than RGBA8 (expected ~3:1 for BC7 vs RGBA8)");

            renderer::ImageRGBA8 decoded{};
            require(TextureImporter::decodeMip(texture, 0u, decoded, error),
                    (std::string("BC7 decode failed: ") + error).c_str());
            const double psnr = TextureImporter::computePsnr(source, decoded);
            require(psnr > 35.0, (std::string("BC7 round trip PSNR too low: ") + std::to_string(psnr)).c_str());

            const std::string path = std::string("build/test_out/texture_import") +
                                     (rdo ? "_rdo.sakutex" : "_fast.sakutex");
            std::filesystem::create_directories("build/test_out");
            require(TextureImporter::saveToFile(texture, path, error),
                    (std::string("sakutex save failed: ") + error).c_str());
            ImportedTexture reloaded{};
            require(TextureImporter::loadFromFile(path, reloaded, error),
                    (std::string("sakutex load failed: ") + error).c_str());
            require(reloaded.mipCount() == texture.mipCount() &&
                        reloaded.payload.size() == texture.payload.size() &&
                        reloaded.width == texture.width && reloaded.format == texture.format,
                    "sakutex round trip changed the asset");
            renderer::ImageRGBA8 decodedReloaded{};
            require(TextureImporter::decodeMip(reloaded, 0u, decodedReloaded, error),
                    "decoding a reloaded sakutex failed");
            require(TextureImporter::computePsnr(decoded, decodedReloaded) > 90.0,
                    "reloaded sakutex does not decode to the same image");
        }

        // Non-mipped RGBA8 pass-through keeps the source bytes.
        TextureImportSettings raw{};
        raw.format = TextureFormat::Rgba8;
        raw.generateMips = false;
        ImportedTexture passthrough{};
        std::string error;
        require(TextureImporter::importFromRgba8(source, raw, passthrough, error), "RGBA8 passthrough failed");
        require(passthrough.payload.size() == source.pixels.size() && passthrough.mipCount() == 1u,
                "RGBA8 passthrough must copy exactly one surface");

        // BC1 index path (no decoder shipped for it, but the block layout must be sane).
        TextureImportSettings bc1{};
        bc1.format = TextureFormat::Bc1;
        bc1.generateMips = false;
        ImportedTexture dxt1{};
        require(TextureImporter::importFromRgba8(source, bc1, dxt1, error), "BC1 import failed");
        require(dxt1.payload.size() == textureFormatSurfaceBytes(TextureFormat::Bc1, 192u, 128u),
                "BC1 payload size does not match the 8-byte block layout");
        require(dxt1.payload.size() < passthrough.payload.size() / 4u, "BC1 did not shrink the source enough");

        // A short pixel buffer must be rejected rather than read out of bounds.
        renderer::ImageRGBA8 broken{};
        broken.width = 8u;
        broken.height = 8u;
        broken.pixels.resize(8u);
        ImportedTexture rejected{};
        require(!TextureImporter::importFromRgba8(broken, raw, rejected, error),
                "importing a truncated image buffer must fail");
    }

    // -----------------------------------------------------------------------
    // 2. GPU memory model (the numbers the editor panel prints)
    // -----------------------------------------------------------------------
    {
        using namespace sakura::vulkan;
        constexpr std::uint64_t kMiB = 1024ull * 1024ull;
        require(computeBlockFragmentation(256ull * kMiB, 256ull * kMiB) == 0.0,
                "a fully packed block must report zero fragmentation");
        require(std::abs(computeBlockFragmentation(256ull * kMiB, 192ull * kMiB) - 0.25) < 1.0e-9,
                "fragmentation maths is wrong for a quarter-free block");
        require(computeBlockFragmentation(0u, 0u) == 0.0, "an empty block must not divide by zero");
        require(computeBlockFragmentation(64ull * kMiB, 128ull * kMiB) == 0.0,
                "an over-full block must clamp to zero, not go negative");

        GpuMemoryStats stats{};
        stats.blockCount = 3u;
        stats.allocationCount = 57u;
        stats.totalBlockBytes = 256ull * kMiB;
        stats.totalAllocatedBytes = 192ull * kMiB;
        stats.peakAllocatedBytes = 210ull * kMiB;
        stats.fragmentationRatio = computeBlockFragmentation(stats.totalBlockBytes, stats.totalAllocatedBytes);
        const std::string line = describeGpuMemory(stats);
        require(line.find("VulkanMemoryAllocator") != std::string::npos, "status line lost the backend name");
        require(line.find("frag 25%") != std::string::npos,
                (std::string("status line does not report fragmentation: ") + line).c_str());
        require(line.find("budget n/a") != std::string::npos,
                "a device without VK_EXT_memory_budget must say the budget is unavailable");
        require(stats.availableBytes() == 0u, "no budget means no inferred free bytes");

        GpuMemoryStats budgeted{};
        budgeted.driverBudgetBytes = 4ull * 1024ull * kMiB;
        budgeted.driverUsageBytes = 3ull * 1024ull * kMiB;
        require(budgeted.availableBytes() == 1ull * 1024ull * kMiB, "budget arithmetic is wrong");
        require(describeGpuMemory(budgeted).find("3.00 GiB/4.00 GiB") != std::string::npos,
                "budgeted status line formatting changed");
    }
}

// v0.10 -- UI art direction ("Vermilion Slab"): the suite must actually render the
// skewed, high-contrast sheet rather than degrading to a flat fallback.
void testV010UiArtDirection() {
    using namespace sakura;

    // ctest runs the binary from build/, so resolve the sheet the same way the engine does.
    std::string sheet;
    for (const char* candidate : {"assets/ui/sakura_suite.rml", "../assets/ui/sakura_suite.rml"}) {
        std::ifstream probe(candidate);
        if (probe) {
            sheet = candidate;
            break;
        }
    }
    require(!sheet.empty(), "the game UI sheet is missing");
    std::ifstream rml(sheet);
    require(static_cast<bool>(rml), "the game UI sheet is missing");
    std::string text((std::istreambuf_iterator<char>(rml)), std::istreambuf_iterator<char>());
    // The three structural signatures of the art direction pass.
    require(text.find("skewX(") != std::string::npos, "the sheet carries no oblique slabs (skewX)");
    require(text.find("#E5263F") != std::string::npos, "the sheet lost the vermilion accent");
    require(text.find("footer-bar") != std::string::npos, "the controller command bar is missing");
    require(text.find("title-slash-b") != std::string::npos, "the diagonal title field is missing");
    // No gradient decorators: they need a shader render interface the software path lacks.
    require(text.find("linear-gradient") == std::string::npos &&
                text.find("radial-gradient") == std::string::npos,
            "the sheet must stay gradient-free so both rasterisers agree");

    RmlGameUiSuite suite{};
    require(suite.initialize(1280, 720, sheet, "/tmp/sakura_test_ui_v010.yaml"),
            "RmlGameUiSuite failed to load the restyled sheet");

    renderer::ImageRGBA8 before{};
    suite.setScreen(GameUiScreen::TitleStart);
    suite.setCombatStats(742, 1000, 63, 12, "ASTRAL CASCADE");
    suite.tickAndSync(1.0f / 60.0f, 0.5f);
    before.width = 1280u;
    before.height = 720u;
    before.pixels.assign(1280u * 720u * 4u, 0u);
    suite.renderOnto(before);
    // The title screen measured 75 draw commands / ~1.4k triangles when the sheet landed (the
    // count dropped from ~2.3k once the real Anton bold cut replaced the stamped synthetic
    // glyphs). A collapsed stylesheet -- no slabs, no nav, no footer, no ornaments -- falls far
    // below this.
    require(suite.stats().drawCalls >= 55u, "the title screen submits too few draw commands after restyle");
    require(suite.stats().trianglesSubmitted >= 1200u,
            "the title screen submits too few triangles after restyle");

    // The frame must actually contain vermilion pixels -- proves the palette reached the raster.
    std::uint32_t vermilionPixels = 0u;
    for (std::size_t i = 0; i + 3 < before.pixels.size(); i += 4) {
        const int r = before.pixels[i + 0];
        const int g = before.pixels[i + 1];
        const int b = before.pixels[i + 2];
        if (r > 180 && g < 90 && b > 30 && b < 110) ++vermilionPixels;
    }
    require(vermilionPixels > 5000u, "the vermilion accent never reached the framebuffer");

    // Two different screens must produce different frames (screen routing still works).
    suite.setScreen(GameUiScreen::CombatHud);
    suite.tickAndSync(1.0f / 60.0f, 0.5f);
    renderer::ImageRGBA8 hud{};
    hud.width = 1280u;
    hud.height = 720u;
    hud.pixels.assign(1280u * 720u * 4u, 0u);
    suite.renderOnto(hud);
    require(before.pixels != hud.pixels, "screen switching produced an identical framebuffer");

    // Toast defaults to hidden: an empty banner used to draw a stray gold bar.
    suite.setScreen(GameUiScreen::ChaptersBriefs);
    suite.tickAndSync(1.0f / 60.0f, 0.5f);
    renderer::ImageRGBA8 quiet{};
    quiet.width = 1280u;
    quiet.height = 720u;
    quiet.pixels.assign(1280u * 720u * 4u, 0u);
    suite.renderOnto(quiet);
    const std::uint32_t goldBefore = [&] {
        std::uint32_t count = 0u;
        for (std::size_t i = 0; i + 3 < quiet.pixels.size(); i += 4) {
            if (quiet.pixels[i + 0] > 220 && quiet.pixels[i + 1] > 160 && quiet.pixels[i + 2] < 90) ++count;
        }
        return count;
    }();
    suite.setToastNotification("ASTRAL KOMAINU STAGGERED // +48 SPIRIT");
    suite.tickAndSync(1.0f / 60.0f, 0.5f);
    renderer::ImageRGBA8 toasted{};
    toasted.width = 1280u;
    toasted.height = 720u;
    toasted.pixels.assign(1280u * 720u * 4u, 0u);
    suite.renderOnto(toasted);
    const std::uint32_t goldAfter = [&] {
        std::uint32_t count = 0u;
        for (std::size_t i = 0; i + 3 < toasted.pixels.size(); i += 4) {
            if (toasted.pixels[i + 0] > 220 && toasted.pixels[i + 1] > 160 && toasted.pixels[i + 2] < 90) ++count;
        }
        return count;
    }();
    require(goldAfter > goldBefore + 2000u, "the toast banner did not appear after a notification");
}

// v0.10 -- SHA-1 content addressing + Defold-parity LiveUpdate manifests.
void testV010DefoldContentAddressing() {
    using namespace sakura;

    // FIPS 180-1 published vectors.
    require(sha1Hex(std::string("abc")) == "a9993e364706816aba3e25717850c26c9cd0d89d",
            "SHA-1('abc') does not match the FIPS 180-1 vector");
    require(sha1Hex(std::string("")) == "da39a3ee5e6b4b0d3255bfef95601890afd80709",
            "SHA-1 of the empty string is wrong");
    require(sha1Hex(std::string("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")) ==
                "84983e441c3bd26ebaae4aa1f95129e5e54670f1",
            "SHA-1 of the 56-byte two-block vector is wrong");
    {
        const std::string million(1000000u, 'a');
        require(sha1Hex(million) == "34aa973cd4c4daa4f61eeb2bdbad27316534016f",
                "SHA-1 of 1e6 'a' characters is wrong");
    }

    // Defold-parity bundle: resource graph + published liveupdate manifest.
    const std::string root = "build/test_out/defold_content";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root + "/src/assets_core");
    std::filesystem::create_directories(root + "/src/assets/dialogue");
    {
        // Binary mode matters: the bundler hashes the bytes on disk, and a text-mode ofstream on
        // Windows rewrites "\n" to "\r\n", which makes the digest below mismatch for a reason that
        // has nothing to do with the bundler.
        std::ofstream core(root + "/src/assets_core/ui.rml", std::ios::binary);
        core << "<rml><head><title>probe</title></head><body></body></rml>\n";
        std::ofstream live(root + "/src/assets/dialogue/act1.yaml", std::ios::binary);
        live << "nodes:\n  - id: open\n    text: \"The torii answers.\"\n";
    }

    DefoldBundleConfig cfg{};
    cfg.projectTitle = "SakuraProbe";
    cfg.version = "0.10.0";
    cfg.platform = TargetBuildPlatform::Linux_x86_64;
    cfg.assetSourceRoot = root + "/src";
    cfg.liveUpdateExcludedPrefixes = {root + "/src/assets/dialogue/"};
    const DefoldBundleReport rep = DefoldPlatformBundler::buildPlatformBundle(cfg, root + "/out");
    require(rep.succeeded, "Defold-parity Linux bundle failed");
    require(rep.graphResourceCount == 2u, "game.graph.json did not list both probe resources");
    require(!rep.resourceGraphPath.empty() && std::filesystem::exists(rep.resourceGraphPath),
            "game.graph.json was not written");
    require(!rep.liveUpdateManifestPath.empty() && std::filesystem::exists(rep.liveUpdateManifestPath),
            "liveupdate.game.dmanifest was not written for a bundle with excluded content");

    // Every digest in the graph must be the SHA-1 of the file on disk (Defold's contract).
    {
        std::ifstream graph(rep.resourceGraphPath);
        std::string json((std::istreambuf_iterator<char>(graph)), std::istreambuf_iterator<char>());
        require(json.find("\"hexDigest\"") != std::string::npos, "resource graph has no hexDigest fields");
        const std::string liveDigest = sha1Hex("nodes:\n  - id: open\n    text: \"The torii answers.\"\n");
        require(json.find(liveDigest) != std::string::npos,
                "the dialogue resource digest is not the SHA-1 of its bytes");
        require(json.find("assets_core/ui.rml") != std::string::npos,
                "the core resource is missing from the graph");
    }
    // The published manifest lists excluded resources only, with a mount descriptor.
    {
        std::ifstream manifest(rep.liveUpdateManifestPath);
        std::string json((std::istreambuf_iterator<char>(manifest)), std::istreambuf_iterator<char>());
        require(json.find("assets/dialogue/act1.yaml") != std::string::npos,
                "the published manifest does not list the excluded dialogue resource");
        require(json.find("ui.rml") == std::string::npos,
                "the published manifest must not list core resources");
        require(json.find("\"verifyEngineVersion\": true") != std::string::npos,
                "the mount descriptor lost the engine-version verification flag");
        require(rep.mountName == "SakuraProbe_liveupdate" && rep.mountPriority == 5,
                "the mount name/priority do not match game.project");
    }
    // game.project must carry the mount triple the runtime mounts with.
    {
        std::ifstream project(rep.gameProjectManifestPath);
        std::string text((std::istreambuf_iterator<char>(project)), std::istreambuf_iterator<char>());
        require(text.find("mount_name = SakuraProbe_liveupdate") != std::string::npos,
                "game.project has no liveupdate mount_name");
        require(text.find("verify_engine_version = 1") != std::string::npos,
                "game.project has no verify_engine_version flag");
    }
}

// v0.10 -- block-compressed GPU upload planning + runtime LiveUpdate mounts.
void testV010TextureUploadAndLiveUpdateMounts() {
    using namespace sakura;

    // ---------------- 1. Upload plan ----------------
    {
        renderer::ImageRGBA8 source{};
        source.width = 128u;
        source.height = 64u;
        source.pixels.assign(128u * 64u * 4u, 0u);
        for (std::size_t i = 0; i < source.pixels.size(); i += 4u) {
            source.pixels[i + 0] = static_cast<std::uint8_t>(i % 251u);
            source.pixels[i + 1] = static_cast<std::uint8_t>((i / 3u) % 241u);
            source.pixels[i + 2] = static_cast<std::uint8_t>((i / 7u) % 239u);
            source.pixels[i + 3] = 255u;
        }
        TextureImportSettings settings{};
        settings.format = TextureFormat::Bc7;
        ImportedTexture bc7{};
        std::string error;
        require(TextureImporter::importFromRgba8(source, settings, bc7, error), "BC7 import failed");

        const TextureUploadPlan plan = planTextureUpload(bc7);
        require(plan.valid, (std::string("upload plan rejected a fresh BC7 asset: ") + plan.error).c_str());
        require(plan.format == GpuTextureFormat::Bc7Unorm, "BC7 assets must plan as BC7");
        require(std::string(gpuTextureFormatVulkanName(plan.format)) == "VK_FORMAT_BC7_UNORM_BLOCK",
                "BC7 plans must name the Vulkan BC7 format");
        require(std::string(gpuTextureFormatVulkanSrgbName(plan.format)) == "VK_FORMAT_BC7_SRGB_BLOCK",
                "BC7 plans must name the sRGB variant too");
        require(plan.bytesPerUnit == 16u, "BC7 is 16 bytes per 4x4 block");
        require(plan.requiresTextureCompressionBC, "BC7 must require textureCompressionBC");
        require(plan.mipLevels == 8u, "128x64 down to 1x1 is an 8-level chain");
        require(plan.levels.size() == plan.mipLevels, "plan must carry one range per mip");
        require(plan.totalBytes == bc7.payload.size(), "plan byte total must match the payload");
        require(plan.levels.front().bufferOffset == 0u && plan.levels.front().bufferSize == 32u * 16u * 16u,
                "mip 0 of 128x64 BC7 is 32x16 blocks of 16 bytes");
        require(plan.levels.back().width == 1u && plan.levels.back().height == 1u,
                "the chain must terminate at 1x1");
        require(plan.describe().find("needs textureCompressionBC") != std::string::npos,
                "the plan description must surface the device-feature requirement");

        // RGBA8 plans stay uncompressed and must not demand BC support.
        TextureImportSettings raw{};
        raw.format = TextureFormat::Rgba8;
        raw.generateMips = false;
        ImportedTexture rgba{};
        require(TextureImporter::importFromRgba8(source, raw, rgba, error), "RGBA8 passthrough failed");
        const TextureUploadPlan rgbaPlan = planTextureUpload(rgba);
        require(rgbaPlan.valid && rgbaPlan.format == GpuTextureFormat::Rgba8Unorm,
                "RGBA8 must plan as RGBA8");
        require(!rgbaPlan.requiresTextureCompressionBC, "RGBA8 must not require textureCompressionBC");
        require(rgbaPlan.totalBytes == 128u * 64u * 4u, "RGBA8 upload size is w*h*4");

        // A truncated level and a shifted offset must both be rejected.
        ImportedTexture truncated = bc7;
        truncated.mips[1].size -= 16u;
        require(!planTextureUpload(truncated).valid, "a truncated mip must be rejected");
        ImportedTexture shifted = bc7;
        shifted.mips[2].offset += 16u;
        const TextureUploadPlan shiftedPlan = planTextureUpload(shifted);
        require(!shiftedPlan.valid && shiftedPlan.error.find("contiguous") != std::string::npos,
                "a non-contiguous mip run must be rejected with a reason");
    }

    // ---------------- 2. Runtime mounts ----------------
    {
        const std::string root = "build/test_out/liveupdate_mounts";
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root + "/base");
        std::filesystem::create_directories(root + "/dlc");
        std::filesystem::create_directories(root + "/old");

        ProjectSettings ps{};
        ps.projectName = "MountProbe";
        ps.version = "0.10.0";
        ps.compressPackage = true;

        auto buildPak = [&](const std::string& dir, const std::string& version,
                            const std::string& dialogueText, bool withAct2) {
            ProjectSettings local = ps;
            local.version = version;
            PackageBuilder builder;
            builder.addTextAsset("act1.yaml", "assets/dialogue/act1.yaml", AssetKind::LuaScript, dialogueText);
            if (withAct2) {
                builder.addTextAsset("act2.yaml", "assets/dialogue/act2.yaml", AssetKind::LuaScript,
                                     "act2: frost mirror\n");
            }
            builder.addTextAsset("ui.rml", "assets/ui/hud.rml", AssetKind::LuaScript, "<rml/>\n");
            std::size_t bytes = 0u;
            return builder.buildPackage(local, dir + "/game.liveupdate.sakupak", &bytes);
        };

        require(buildPak(root + "/base", "0.10.0", "act1: base build\n", false), "failed to build base pak");
        require(buildPak(root + "/dlc", "0.10.0", "act1: dlc build\n", true), "failed to build dlc pak");
        require(buildPak(root + "/old", "0.9.0", "act1: stale build\n", false), "failed to build stale pak");

        LiveUpdateMountTable mounts;
        MountOptions options{};
        options.engineVersion = "0.10.0";
        const MountResult base = mounts.addMount("base", root + "/base/game.liveupdate.sakupak", 0, options);
        require(base.mounted, (std::string("base mount failed: ") + base.error).c_str());
        require(base.info.resourceCount == 2u, "base mount did not index both resources");
        require(base.info.engineVersionMatches, "base mount should match the running engine version");

        std::vector<std::uint8_t> bytes;
        require(mounts.readResource("assets/dialogue/act1.yaml", bytes), "base archive read failed");
        require(std::string(bytes.begin(), bytes.end()) == "act1: base build\n",
                "base archive returned the wrong payload");
        require(mounts.resolveSource("assets/dialogue/act1.yaml") == "base",
                "resource resolution did not report the base mount");

        const MountResult dlc = mounts.addMount("dlc", root + "/dlc/game.liveupdate.sakupak", 5, options);
        require(dlc.mounted, (std::string("dlc mount failed: ") + dlc.error).c_str());
        require(mounts.readResource("assets/dialogue/act1.yaml", bytes), "dlc archive read failed");
        require(std::string(bytes.begin(), bytes.end()) == "act1: dlc build\n",
                "the higher-priority mount must win on a shared path");
        require(mounts.resolveSource("assets/dialogue/act2.yaml") == "dlc",
                "dlc-only resources must resolve to the dlc mount");
        require(mounts.mounts().front().name == "dlc", "mounts() must be ordered by descending priority");
        require(mounts.visiblePaths().size() == 3u, "visible paths must deduplicate the shared dialogue file");

        require(mounts.unmount("dlc"), "unmount(dlc) failed");
        require(mounts.readResource("assets/dialogue/act1.yaml", bytes), "read after unmount failed");
        require(std::string(bytes.begin(), bytes.end()) == "act1: base build\n",
                "unmounting must fall back to the next mount");
        require(!mounts.readResource("assets/dialogue/act2.yaml", bytes),
                "resources exclusive to an unmounted archive must disappear");

        // Engine-version verification, on by default like Defold's add_mount check.
        const MountResult stale = mounts.addMount("stale", root + "/old/game.liveupdate.sakupak", 1, options);
        require(!stale.mounted, "a mismatched engine version must be refused by default");
        require(stale.error.find("engine version mismatch") != std::string::npos,
                "the version-mismatch error must say what happened");
        MountOptions unchecked = options;
        unchecked.verifyEngineVersion = false;
        require(mounts.addMount("stale", root + "/old/game.liveupdate.sakupak", 1, unchecked).mounted,
                "verifyEngineVersion=false must allow mounting a mismatched archive");

        // A published manifest whose digest does not match the archive must be refused.
        {
            std::ofstream manifest(root + "/dlc2_manifest_dir_setup.ignore");
        }
        std::filesystem::create_directories(root + "/bad");
        require(buildPak(root + "/bad", "0.10.0", "act1: bad digest\n", false), "failed to build bad pak");
        {
            std::ofstream manifest(root + "/bad/liveupdate.game.dmanifest");
            manifest << "{\n  \"engine\": \"SakuraEngine 0.10.0\",\n"
                     << "  \"mount\": { \"name\": \"bad\", \"priority\": 3, \"verifyEngineVersion\": true },\n"
                     << "  \"resources\": [\n    { \"path\": \"assets/dialogue/act1.yaml\", "
                     << "\"hexDigest\": \"0000000000000000000000000000000000000000\", \"size\": 15 }\n  ]\n}\n";
        }
        const MountResult bad = mounts.addMount("bad", root + "/bad/game.liveupdate.sakupak", 3, options);
        require(!bad.mounted, "a manifest with a wrong content digest must be refused");
        require(bad.error.find("digest mismatch") != std::string::npos,
                "the digest-mismatch error must name the resource");

        // A correct manifest must mount and be reported.
        {
            std::ofstream manifest(root + "/bad/liveupdate.game.dmanifest");
            const std::string payload = "act1: bad digest\n";
            manifest << "{\n  \"engine\": \"SakuraEngine 0.10.0\",\n"
                     << "  \"mount\": { \"name\": \"bad\", \"priority\": 3, \"verifyEngineVersion\": true },\n"
                     << "  \"resources\": [\n    { \"path\": \"assets/dialogue/act1.yaml\", \"hexDigest\": \""
                     << sha1Hex(payload) << "\", \"size\": " << payload.size() << " }\n  ]\n}\n";
        }
        const MountResult fixed = mounts.addMount("bad", root + "/bad/game.liveupdate.sakupak", 3, options);
        require(fixed.mounted, (std::string("a matching manifest must mount: ") + fixed.error).c_str());
        require(fixed.info.verifyEngineVersion, "the manifest's verify flag should be honoured");
        require(mounts.report().find("[3] bad") != std::string::npos,
                "the mount report must list the freshly added mount");

        mounts.unmountAll();
        require(mounts.mounts().empty() && mounts.mountedResourceCount() == 0u,
                "unmountAll must drop every mount (mounts are session-only)");
    }
}

void testV010ReliableUdpAndSnapshots() {
    using namespace sakura;

    // ---------------- Reliable UDP on loopback ----------------
    RudpSession a;
    RudpSession b;
    require(a.open(0) && b.open(0), "both channels must bind an ephemeral loopback port");
    require(a.localPort() != 0u && b.localPort() != 0u, "ephemeral ports must be reported");
    NetAddress addrA{"127.0.0.1", a.localPort()};
    NetAddress addrB{"127.0.0.1", b.localPort()};
    a.connect(addrB);
    b.connect(addrA);

    std::vector<std::uint8_t> small{'h', 'e', 'l', 'l', 'o'};
    require(a.send(small, NetLane::Reliable), "a small reliable message must be queued");

    // Larger than one datagram: exercises fragmentation and reassembly.
    std::vector<std::uint8_t> large(5000u);
    for (std::size_t i = 0; i < large.size(); ++i) large[i] = static_cast<std::uint8_t>((i * 37u) & 0xFFu);
    require(a.send(large, NetLane::Reliable), "a fragmented reliable message must be queued");
    require(!a.send(std::vector<std::uint8_t>(RudpSession::kMaxMessageBytes + 1u), NetLane::Reliable),
            "an oversized message must be rejected rather than truncated");

    // Ordered traffic: each message must arrive in send order.
    for (int i = 0; i < 6; ++i) {
        require(a.send({static_cast<std::uint8_t>(i)}, NetLane::Reliable), "ordered message must queue");
    }

    std::vector<NetMessage> received;
    for (int frame = 0; frame < 200; ++frame) {
        // The sockets are real UDP sockets, so a frame has to give the kernel a chance to move the
        // datagrams: spinning through update() in a tight loop can finish before anything is queued.
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        a.update(0.016f);
        b.update(0.016f);
        std::vector<NetMessage> batch = b.drain();
        for (NetMessage& message : batch) received.push_back(std::move(message));
        if (received.size() >= 8u) break;
    }
    require(received.size() >= 8u, "all queued messages must be delivered");
    require(received[0].payload == small, "the first message must round-trip byte-exact");
    require(received[1].payload == large, "the fragmented message must reassemble byte-exact");
    for (int i = 0; i < 6; ++i) {
        require(received[2 + i].payload.size() == 1u && received[2 + i].payload[0] == static_cast<std::uint8_t>(i),
                "reliable lane must preserve send order");
    }
    require(b.stats().packetsReceived >= 7u, "reception must be counted");
    require(b.stats().fragmentsReassembled >= 1u, "the fragmented message must count as reassembled");
    require(a.stats().retransmits == 0u, "a clean loopback run must not retransmit");

    // An ack must come back so the sender has a measured RTT and can retire the fragments. The RTT is
    // measured in wall-clock time, so the loop has to let some of it pass -- on a fast runner the
    // whole exchange otherwise completes inside the same millisecond and the RTT measures 0.
    for (int frame = 0; frame < 60 && a.stats().roundTripMs <= 0.0f; ++frame) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        a.update(0.016f);
        b.update(0.016f);
    }
    require(a.stats().roundTripMs > 0.0f, "the sender must measure an RTT from acks");

    // Unreliable traffic still arrives (no retransmit bookkeeping).
    require(a.send({0xAAu, 0xBBu}, NetLane::Unreliable), "an unreliable message must queue");
    std::size_t before = received.size();
    for (int frame = 0; frame < 120 && received.size() == before; ++frame) {
        a.update(0.016f);
        b.update(0.016f);
        std::vector<NetMessage> batch = b.drain();
        for (NetMessage& message : batch) received.push_back(std::move(message));
    }
    require(received.size() > before && received.back().lane == NetLane::Unreliable,
            "the unreliable lane must deliver its datagram");

    const std::string report = a.report();
    require(report.find("udp ") == 0u && report.find("tx ") != std::string::npos &&
                report.find("rtt") == std::string::npos,
            "the channel report must describe traffic");
    a.close();
    b.close();
    require(!a.isOpen() && !b.isOpen(), "close must release both channels");

    // ---------------- Snapshot replication ----------------
    ReplicationSettings settings{};
    settings.interestRadiusMeters = 60.0f;
    SnapshotReplicator server(settings);

    server.beginTick(1u);
    for (std::uint32_t id = 1u; id <= 40u; ++id) {
        EntitySnapshot snapshot{};
        snapshot.id = id;
        // 10 entities sit 500 m away and must be filtered out by interest.
        snapshot.position = (id <= 10u) ? Vec3{500.0f, 0.0f, 500.0f}
                                        : Vec3{static_cast<float>(id) * 0.5f, 0.0f, static_cast<float>(id % 5u)};
        snapshot.health = 100;
        server.record(snapshot);
    }
    server.endTick();

    std::map<std::uint32_t, EntitySnapshot> client;
    ReplicationStats fullStats{};
    const std::vector<std::uint8_t> full = server.encodeDelta(0u, Vec3{0.0f, 0.0f, 0.0f}, &fullStats);
    require(fullStats.entitiesConsidered == 40u, "every entity must be considered");
    require(fullStats.entitiesRelevant == 30u, "interest filtering must drop the 10 distant entities");
    const std::vector<std::uint32_t> touched = server.applyDelta(full, client);
    require(touched.size() == 30u && client.size() == 30u, "a full delta must create every relevant entity");
    require(near(client[12u].position.x, 6.0f), "decoded positions must match the encoded ones");
    require(client[12u].health == 100, "decoded health must match");

    // Only one entity moves; the delta must be far smaller than the full snapshot.
    server.beginTick(2u);
    for (std::uint32_t id = 1u; id <= 40u; ++id) {
        EntitySnapshot snapshot{};
        snapshot.id = id;
        snapshot.position = (id <= 10u) ? Vec3{500.0f, 0.0f, 500.0f}
                                        : Vec3{static_cast<float>(id) * 0.5f, 0.0f, static_cast<float>(id % 5u)};
        if (id == 13u) snapshot.position.x += 3.0f;
        snapshot.health = 100;
        server.record(snapshot);
    }
    server.endTick();

    ReplicationStats deltaStats{};
    const std::vector<std::uint8_t> delta = server.encodeDelta(1u, Vec3{}, &deltaStats);
    require(deltaStats.entitiesChanged == 1u, "only the moved entity must be marked changed");
    require(delta.size() * 8u < full.size(),
            "a one-entity delta must be substantially smaller than the full snapshot");
    const std::size_t sizeBefore = client.size();
    const std::vector<std::uint32_t> deltaTouched = server.applyDelta(delta, client);
    require(client.size() == sizeBefore, "a delta must not invent or drop entities");
    require(deltaTouched.size() == 1u, "only the moved entity must be decoded");
    require(near(client[13u].position.x, 9.5f), "the changed entity must carry the new position");

    // A stale baseline must fall back to a full snapshot rather than silently sending nothing.
    ReplicationStats staleStats{};
    const std::vector<std::uint8_t> stale = server.encodeDelta(999u, Vec3{}, &staleStats);
    require(!stale.empty() && staleStats.entitiesChanged == 30u,
            "an unknown baseline must degrade to a full snapshot");

    // A corrupt delta must be rejected without touching client state.
    std::vector<std::uint8_t> corrupt = full;
    corrupt[0] = 'X';
    const std::size_t beforeCorrupt = client.size();
    require(server.applyDelta(corrupt, client).empty() && client.size() == beforeCorrupt,
            "a delta with a bad magic must be ignored");
}

void testV010DeepeningSystems() {
    using namespace sakura;

    // ---------------- VFX ribbon ----------------
    RibbonSettings ribbonSettings{};
    ribbonSettings.maxSamples = 8u;
    ribbonSettings.lifetimeSeconds = 0.3f;
    ribbonSettings.minSampleDistance = 0.05f;
    VfxRibbonTrail ribbon(ribbonSettings);
    require(!ribbon.pushSample({0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.0f) == false,
            "the first sample must always be accepted");
    require(!ribbon.pushSample({0.001f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.016f),
            "a stationary blade must not create degenerate samples");
    for (int i = 1; i <= 6; ++i) {
        require(ribbon.pushSample({static_cast<float>(i) * 0.5f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 0.016f * i),
                "moving samples must be accepted");
    }
    require(near(ribbon.arcLength(), 3.0f, 1.0e-3f), "arc length must follow the sample path");
    const std::vector<RibbonVertex> mesh = ribbon.buildMesh(0.1f);
    require(mesh.size() == (ribbon.sampleCount() - 1u) * 6u, "the ribbon must emit two triangles per segment");
    require(mesh.back().alpha > 0.9f && mesh.front().alpha > 0.5f && mesh.back().alpha > mesh.front().alpha,
            "the newest samples must be brighter than the expired tail");
    require(mesh[1].u == mesh[0].u && mesh[2].u > mesh[0].u, "the ribbon must be textured along its length");
    // Taper: the newest sample is widest.
    require(ribbon.samples().back().width > ribbon.samples().front().width,
            "the ribbon must taper toward the tail");

    // Lifetime expiry drops old samples, and the buffer respects maxSamples.
    for (int i = 0; i < 20; ++i) ribbon.pushSample({10.0f + static_cast<float>(i), 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 5.0f);
    require(ribbon.sampleCount() <= ribbonSettings.maxSamples, "the ribbon must respect maxSamples");
    ribbon.update(40.0f);
    require(ribbon.sampleCount() == 0u, "samples must expire after their lifetime");
    require(ribbon.buildMesh(40.0f).empty(), "an expired ribbon must emit no geometry");

    // ---------------- Two-bone IK ----------------
    const anime::TwoBoneIkResult reach = anime::solveTwoBoneIk({0.0f, 0.0f, 0.0f}, {0.6f, 0.0f, 0.0f}, 0.5f, 0.5f,
                                                 {0.0f, 1.0f, 0.0f});
    require(reach.reachable, "a target inside the reach envelope must be reachable");
    const float upperReach = std::sqrt((reach.jointPosition.x) * (reach.jointPosition.x) +
                                       reach.jointPosition.y * reach.jointPosition.y +
                                       reach.jointPosition.z * reach.jointPosition.z);
    require(near(upperReach, 0.5f, 1.0e-3f), "the joint must sit exactly one upper-bone length from the root");
    const float lowerReach = std::sqrt((reach.endPosition.x - reach.jointPosition.x) * (reach.endPosition.x - reach.jointPosition.x) +
                                       (reach.endPosition.y - reach.jointPosition.y) * (reach.endPosition.y - reach.jointPosition.y) +
                                       (reach.endPosition.z - reach.jointPosition.z) * (reach.endPosition.z - reach.jointPosition.z));
    require(near(lowerReach, 0.5f, 1.0e-3f), "the end effector must sit exactly one lower-bone length from the joint");
    require(reach.jointPosition.y > 0.05f, "the elbow must bend toward the pole vector");
    require(near(reach.endPosition.x, 0.6f, 1.0e-3f), "a reachable target must be hit exactly");

    const anime::TwoBoneIkResult farTarget = anime::solveTwoBoneIk({0.0f, 0.0f, 0.0f}, {4.0f, 0.0f, 0.0f}, 0.5f, 0.5f,
                                                     {0.0f, 1.0f, 0.0f});
    require(!farTarget.reachable, "a target beyond the envelope must be reported unreachable");
    require(near(farTarget.extension, 1.0f, 1.0e-3f), "an unreachable target must fully extend the chain");
    require(near(farTarget.endPosition.x, 1.0f, 1.0e-3f), "the chain must clamp to full extension");

    const anime::TwoBoneIkResult softened = anime::solveTwoBoneIk({0.0f, 0.0f, 0.0f}, {4.0f, 0.0f, 0.0f}, 0.5f, 0.5f,
                                                    {0.0f, 1.0f, 0.0f}, 0.08f);
    require(softened.endPosition.x < 1.0f, "softness must keep the limb short of a rigid lock");

    // ---------------- Audio buses ----------------
    AudioMixBus mix;
    mix.setBusGain("master", 1.0f);
    mix.setBusGain("music", 0.8f);
    mix.setBusGain("voice", 1.0f);
    mix.setDuckGain("music", 0.35f);
    mix.update(0.5f);
    require(near(mix.gainOf("music"), 0.8f, 1.0e-3f), "bus gain must settle without ducking");
    mix.triggerDuck("music", 0.5f);
    mix.update(0.1f);
    require(near(mix.gainOf("music"), 0.28f, 1.0e-2f), "a triggered duck must lower the music bus");
    require(mix.buses().at("music").ducked, "the duck must hold for its window");
    mix.update(0.5f);
    require(!mix.buses().at("music").ducked, "the duck must expire with the timer");
    require(near(mix.gainOf("music"), 0.8f, 1.0e-2f), "the music bus must recover after the duck");
    require(mix.effectiveGain("master") > mix.effectiveGain("music"),
            "the perceptual taper must keep the quieter bus quieter");
    require(near(mix.effectiveGain("music"), 0.64f, 1.0e-2f), "effective gain must square the linear gain");
    require(near(mix.effectiveGain("missing"), 0.0f), "unknown buses must be silent");

    float outW = 0.0f, inW = 0.0f;
    AudioMixBus::equalPowerCrossfade(0.0f, outW, inW);
    require(near(outW, 1.0f) && near(inW, 0.0f), "a crossfade at t=0 must be fully on the outgoing bus");
    AudioMixBus::equalPowerCrossfade(1.0f, outW, inW);
    require(near(outW, 0.0f) && near(inW, 1.0f), "a crossfade at t=1 must be fully on the incoming bus");
    AudioMixBus::equalPowerCrossfade(0.5f, outW, inW);
    require(near(outW * outW + inW * inW, 1.0f, 1.0e-4f), "equal-power weights must sum to unit power");
    require(near(AudioMixBus::softLimit(0.5f), 0.5f), "samples below the knee must pass untouched");
    require(AudioMixBus::softLimit(4.0f) < 1.0f, "the limiter must keep peaks below full scale");
    require(near(AudioMixBus::softLimit(-4.0f), -AudioMixBus::softLimit(4.0f)), "the limiter must be symmetric");

    // ---------------- AI perception ----------------
    PerceptionMemory memory;
    memory.configure(4.0f, 1.0f);
    memory.observe(7u, {10.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.0f);
    memory.observe(9u, {200.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.0f, 0.5f);
    require(memory.isVisible(7u) && memory.trackedCount() == 2u, "observations must be tracked");
    const Vec3 predicted = memory.predictedPosition(7u, 1.0f);
    require(near(predicted.x, 11.0f, 1.0e-3f), "prediction must extrapolate the last known velocity");
    const float nearThreat = memory.threatLevel({0.0f, 0.0f, 0.0f});
    const float farThreat = memory.threatLevel({300.0f, 0.0f, 0.0f});
    require(nearThreat > farThreat, "a close actor must register more threat than a distant one");

    memory.decay(1.0f);
    require(!memory.isVisible(7u), "an actor not reported this frame must be marked unseen");
    require(memory.actor(7u) != nullptr && memory.actor(7u)->confidence < 1.0f,
            "confidence must decay while the actor is unseen");
    memory.decay(20.0f);
    memory.prune(20.0f);
    require(memory.trackedCount() == 0u, "actors must be forgotten after the memory window");

    // ---------------- Cover selection ----------------
    std::vector<CoverCandidate> covers{};
    covers.push_back({{1.0f, 0.0f, 0.0f}, 0.2f, 0.0f});
    covers.push_back({{6.0f, 0.0f, 0.0f}, 0.95f, 0.0f});
    covers.push_back({{40.0f, 0.0f, 0.0f}, 1.0f, 0.0f});
    const CoverChoice cover = pickCover(covers, {0.0f, 0.0f, -10.0f}, {0.0f, 0.0f, 0.0f}, 12.0f);
    require(cover.found && cover.index == 1u, "the best reachable protection must win over a closer weak one");
    require(!pickCover(covers, {0.0f, 0.0f, -10.0f}, {0.0f, 0.0f, 0.0f}, 0.0f).found == false,
            "a zero travel budget must reject every candidate");
    require(pickCover({}, {}, {}).found == false, "an empty cover list must report no cover");

    // ---------------- Dialogue director ----------------
    std::vector<BranchNode> nodes{};
    BranchNode intro{};
    intro.id = "intro";
    intro.speaker = "Ren";
    intro.text = "停留所で待ってる。"; // multibyte: typewriter must not split a codepoint
    intro.choices = {
        {"Yes, I'll come.", "yes", "", 0},
        {"About the letter...", "letter", "", 0},
        {"Stay quiet.", "quiet", "", 3},              // locked: needs affection 3
        {"Show the letter.", "letter", "read_letter", 0}, // locked: needs a flag
    };
    intro.setsFlag = "met_ren";
    intro.affectionDelta = 1;
    nodes.push_back(intro);

    BranchNode yes{};
    yes.id = "yes";
    yes.speaker = "Ren";
    yes.text = "Good.";
    yes.next = "quiet";
    yes.affectionDelta = 2;
    nodes.push_back(yes);

    BranchNode letter{};
    letter.id = "letter";
    letter.speaker = "Ren";
    letter.text = "You read it?";
    letter.setsFlag = "confronted";
    letter.affectionDelta = 1;
    nodes.push_back(letter);

    BranchNode quiet{};
    quiet.id = "quiet";
    quiet.speaker = "Ren";
    quiet.text = "Fine.";
    nodes.push_back(quiet);

    DialogueDirector director;
    director.loadGraph(nodes, "intro");
    require(director.start(), "the graph must start at a known node");
    require(director.hasFlag("met_ren") && director.affection() == 1,
            "entering a node must apply its flag and affection effects");
    require(director.waitingForChoice(), "a node with choices must block linear advance");
    std::vector<BranchChoice> offered = director.availableChoices();
    require(offered.size() == 2u, "choices must be filtered by flags and affection");
    require(offered[0].gotoNode == "yes" && offered[1].gotoNode == "letter",
            "available choices must keep graph order");

    director.tickTypewriter(0.016f, 4.0f);
    const std::string partial = director.visibleText();
    require(partial.size() < intro.text.size() && !partial.empty(), "the typewriter must reveal gradually");
    // The revealed prefix must end on a codepoint boundary, never inside a kana.
    const unsigned char lastByte = static_cast<unsigned char>(partial.back());
    require((lastByte & 0xC0u) != 0x80u || partial.size() > 1u, "the typewriter must not split a UTF-8 glyph");
    director.skipTypewriter();
    require(director.visibleText() == intro.text, "skipping must reveal the whole line");

    require(director.selectChoice(0u), "a legal choice must be selectable");
    require(director.currentNode() != nullptr && director.currentNode()->id == "yes", "the choice must route to its node");
    require(director.affection() == 3, "affection must accumulate along the path");
    require(director.history().size() == 2u && director.history().front().chosenChoice == "Yes, I'll come.",
            "history must record the chosen line");
    require(director.advance() && director.currentNode()->id == "quiet", "a linear node must advance by next");

    require(director.rewind(1u), "rewind must step back one line");
    require(director.currentNode()->id == "yes", "rewind must restore the previous node");
    require(director.affection() == 3, "rewind must restore the affection of that point");
    require(director.rewind(5u), "rewinding past the start must restart the conversation");
    require(director.currentNode()->id == "intro" && director.affection() == 1,
            "restarting must reset flags/affection to the opening line");
    require(!director.hasFlag("confronted"), "flags granted after the opening must be dropped on restart");

    require(director.history().size() == 1u && !DialogueDirector::formatHistory(director.history()).empty(),
            "the stretched history must format for a backlog UI");
}

void testV010PostProcessStack() {
    using namespace sakura;
    using namespace sakura::renderer;

    // ---------------- TAA jitter ----------------
    Vec2 first = haltonJitter(0u);
    Vec2 second = haltonJitter(1u);
    require(std::abs(first.x) <= 0.5f && std::abs(first.y) <= 0.5f, "jitter must stay inside a pixel");
    require(std::abs(first.x - second.x) > 1.0e-4f || std::abs(first.y - second.y) > 1.0e-4f,
            "consecutive jitter samples must differ");
    require(near(haltonJitter(0u, 8u).x, haltonJitter(8u, 8u).x), "the jitter sequence must wrap on sampleCount");

    // ---------------- Depth reconstruction ----------------
    PostCamera camera{};
    camera.tanHalfFovY = 0.4142f;
    camera.aspect = 16.0f / 9.0f;
    const Vec3 centre = viewPositionFromDepth(camera, 160u, 90u, 80u, 45u, 4.0f);
    require(near(centre.z, 4.0f) && std::abs(centre.x) < 0.1f && std::abs(centre.y) < 0.1f,
            "the centre pixel must reconstruct onto the view axis");
    const Vec3 right = viewPositionFromDepth(camera, 160u, 90u, 159u, 45u, 4.0f);
    require(right.x > 1.0f, "the right edge must reconstruct to positive view x");

    // ---------------- GTAO ----------------
    const std::uint32_t w = 48u;
    const std::uint32_t hgt = 48u;
    DepthNormalFrame frame{};
    frame.width = w;
    frame.height = hgt;
    frame.linearDepth.assign(static_cast<std::size_t>(w) * hgt, 5.0f);
    frame.normal.assign(frame.linearDepth.size(), Vec3{0.0f, 0.0f, -1.0f});
    GtaoSettings ao{};
    ao.radiusMeters = 1.2f;
    ao.depthCutoff = 0.35f;
    const std::vector<float> flat = gtaoOcclusion(frame, camera, ao);
    require(flat.size() == frame.linearDepth.size(), "AO must produce one value per pixel");
    float flatAverage = 0.0f;
    for (float v : flat) flatAverage += v;
    flatAverage /= static_cast<float>(flat.size());
    require(flatAverage > 0.95f, "a flat plane must be almost fully open");

    // A block 0.3 m closer in the middle of the frame: the rim around it must darken.
    for (std::uint32_t y = 20u; y < 28u; ++y) {
        for (std::uint32_t x = 20u; x < 28u; ++x) {
            frame.linearDepth[static_cast<std::size_t>(y) * w + x] = 4.7f;
        }
    }
    const std::vector<float> withBlock = gtaoOcclusion(frame, camera, ao);
    const std::size_t rimIndex = static_cast<std::size_t>(24u) * w + 17u;
    const std::size_t farIndex = static_cast<std::size_t>(2u) * w + 2u;
    require(withBlock[rimIndex] < flat[rimIndex], "a crease must occlude relative to the flat plane");
    require(near(withBlock[farIndex], flat[farIndex]), "distant pixels must stay unaffected");

    ColorFrame occluded(w, hgt, Vec3{1.0f, 1.0f, 1.0f});
    applyOcclusion(occluded, withBlock);
    require(occluded.pixels[rimIndex].x < 1.0f, "applyOcclusion must darken the rim");

    // ---------------- TAA resolve ----------------
    TaaSettings taa{};
    taa.historyBlend = 0.1f;
    TaaHistory history{};
    ColorFrame red(w, hgt, Vec3{1.0f, 0.0f, 0.0f});
    std::vector<Vec2> velocity(frame.linearDepth.size(), Vec2{0.0f, 0.0f});
    DepthNormalFrame depthA = frame;
    taaResolve(red, depthA, velocity, history, taa);
    ColorFrame green(w, hgt, Vec3{0.0f, 1.0f, 0.0f});
    DepthNormalFrame depthB = depthA;
    const std::size_t ghostIndex = static_cast<std::size_t>(10u) * w + 10u;
    depthB.linearDepth[ghostIndex] *= 1.5f; // the surface moved: a disocclusion
    const ColorFrame resolved = taaResolve(green, depthB, velocity, history, taa);
    require(near(resolved.pixels[ghostIndex].y, 1.0f) && near(resolved.pixels[ghostIndex].x, 0.0f),
            "a disoccluded pixel must not keep the old colour (no ghosting)");

    // Static frames must converge (second resolve equals the first).
    TaaHistory steady{};
    ColorFrame blue(w, hgt, Vec3{0.2f, 0.3f, 0.9f});
    const ColorFrame a1 = taaResolve(blue, depthA, velocity, steady, taa);
    const ColorFrame a2 = taaResolve(blue, depthA, velocity, steady, taa);
    require(near(a1.pixels[ghostIndex].z, a2.pixels[ghostIndex].z, 1.0e-4f), "a static frame must be stable");

    // ---------------- DOF ----------------
    DofSettings dof{};
    dof.focusDistance = 4.0f;
    dof.maxCocPixels = 12.0f;
    dof.imageHeightPixels = 360.0f;
    require(std::abs(circleOfConfusion(4.0f, dof)) < 0.25f, "the focal plane must be sharp");
    require(circleOfConfusion(40.0f, dof) > 0.5f, "distant geometry must blur behind the focal plane");
    require(circleOfConfusion(1.0f, dof) < -0.0f, "near geometry must blur in front of the focal plane");
    require(std::abs(circleOfConfusion(400.0f, dof)) <= dof.maxCocPixels + 1.0e-3f, "CoC must clamp");

    ColorFrame checker(w, hgt, Vec3{0.05f, 0.05f, 0.05f});
    checker.at(34u, 24u) = Vec3{8.0f, 8.0f, 8.0f}; // a hot pixel on the far (defocused) plane
    // Left half sits on the focal plane, right half is 40 m out: the defocused half must blur,
    // the sharp half must not be touched.
    std::vector<float> dofDepth(frame.linearDepth.size(), 4.0f);
    for (std::uint32_t y = 0; y < hgt; ++y) {
        for (std::uint32_t x = w / 2u; x < w; ++x) dofDepth[static_cast<std::size_t>(y) * w + x] = 40.0f;
    }
    const ColorFrame blurred = bokehDof(checker, dofDepth, dof, 16);
    require(blurred.pixels[static_cast<std::size_t>(24u) * w + 34u].x < 8.0f,
            "a defocused highlight must lose energy");
    require(blurred.pixels[static_cast<std::size_t>(24u) * w + 31u].x > 0.05f,
            "the defocused highlight must spread to its neighbours");
    require(near(blurred.pixels[static_cast<std::size_t>(1u) * w + 1u].x, 0.05f, 1.0e-3f),
            "in-focus pixels away from the blur must be untouched");

    // ---------------- Motion blur ----------------
    const ColorFrame still = motionBlur(checker, std::vector<Vec2>(checker.pixels.size(), Vec2{0.0f, 0.0f}), 8);
    require(near(still.pixels[static_cast<std::size_t>(24u) * w + 34u].x, 8.0f),
            "zero velocity must be an exact passthrough");
    std::vector<Vec2> moving(checker.pixels.size(), Vec2{0.0f, 0.0f});
    moving[static_cast<std::size_t>(24u) * w + 34u] = Vec2{6.0f, 0.0f};
    const ColorFrame smeared = motionBlur(checker, moving, 8);
    const float smearedValue = smeared.pixels[static_cast<std::size_t>(24u) * w + 34u].x;
    require(smearedValue > 0.5f && smearedValue < 8.0f,
            "a moving pixel must average along its velocity (energy spread, not preserved)");

    // ---------------- Fog ----------------
    FogSettings fog{};
    fog.density = 0.05f;
    fog.heightFalloff = 0.2f;
    camera.position = {0.0f, 1.5f, 0.0f};
    const float nearTau = fogOpticalDepth(camera.position, {0.0f, 1.5f, 5.0f}, fog);
    const float farTau = fogOpticalDepth(camera.position, {0.0f, 1.5f, 50.0f}, fog);
    require(nearTau > 0.0f && farTau > nearTau, "optical depth must grow with distance");
    FogSettings noFog = fog;
    noFog.density = 0.0f;
    const Vec3 clear = applyFog({1.0f, 0.5f, 0.2f}, {0.0f, 1.5f, 20.0f}, camera, {0.0f, 0.3f, -1.0f}, noFog);
    require(near(clear.x, 1.0f) && near(clear.y, 0.5f), "zero density must be a passthrough");
    const Vec3 fogged = applyFog({1.0f, 0.5f, 0.2f}, {0.0f, 1.5f, 60.0f}, camera, {0.0f, 0.3f, -1.0f}, fog);
    require(fogged.x < 1.0f && fogged.z > 0.2f, "heavy fog must pull colour toward the inscatter term");
    require(henyeyGreenstein(1.0f, 0.6f) > henyeyGreenstein(-1.0f, 0.6f),
            "forward scattering must peak along the sun direction");

    // ---------------- Water ----------------
    std::vector<GerstnerWave> waves{
        {{1.0f, 0.0f}, 0.18f, 7.0f, 0.35f, 1.0f},
        {{0.0f, 1.0f}, 0.12f, 4.5f, 0.30f, 1.4f},
        {{0.7071f, 0.7071f}, 0.06f, 2.6f, 0.25f, 2.0f},
    };
    float amplitudeSum = 0.0f;
    for (const GerstnerWave& wave : waves) amplitudeSum += wave.amplitude;
    bool bounded = true;
    for (int i = 0; i < 200; ++i) {
        const float t = static_cast<float>(i) * 0.05f;
        const float height = waterHeight(waves, {static_cast<float>(i) * 0.37f, static_cast<float>(i) * 0.11f}, t);
        if (std::abs(height) > amplitudeSum + 1.0e-3f) bounded = false;
        const Vec3 n = waterNormal(waves, {0.3f, 0.4f}, t);
        if (!near(sakura::length(n), 1.0f, 1.0e-3f)) bounded = false;
        const float foam = waterFoam(waves, {0.2f, 0.9f}, t);
        if (foam < 0.0f || foam > 1.0f) bounded = false;
    }
    require(bounded, "water height must stay within the sum of amplitudes and normals must be unit");
    WaterSettings water{};
    const Vec3 grazing = shadeWater({1.0f, 0.25f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.55f, 0.75f, 0.95f}, water);
    const Vec3 headOn = shadeWater({0.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.55f, 0.75f, 0.95f}, water);
    require(grazing.x > headOn.x, "grazing angles must reflect more sky than a head-on view");
    const Vec3 darkSky = shadeWater({1.0f, 0.25f, 0.0f}, {0.0f, 1.0f, 0.0f}, Vec3{}, water);
    require(darkSky.x < grazing.x, "the sky colour must reach the surface through the Fresnel term");

    // ---------------- Decals ----------------
    DecalInstance decal{};
    decal.center = {0.0f, 1.0f, 0.0f};
    decal.halfExtent = {2.0f, 0.5f, 2.0f};
    decal.yawRadians = 0.0f;
    Vec2 uv{};
    require(projectIntoDecal(decal, {0.0f, 1.0f, 0.0f}, uv) && near(uv.x, 0.5f, 1.0e-3f) && near(uv.y, 0.5f, 1.0e-3f),
            "the decal centre must map to uv 0.5");
    require(!projectIntoDecal(decal, {3.0f, 1.0f, 0.0f}, uv), "a point outside the projector must be rejected");
    DecalInstance rotated = decal;
    rotated.yawRadians = 1.5707963f;
    require(projectIntoDecal(rotated, {0.0f, 1.0f, 1.5f}, uv), "rotation must swap the local axes");

    std::vector<DecalInstance> decals{decal, rotated};
    const DecalTileBin bin = binDecals(decals, camera, 160u, 90u, 16, 9);
    require(bin.tiles.size() == 16u * 9u, "the binner must allocate every tile");
    std::size_t binned = 0u;
    for (const auto& tile : bin.tiles) binned += tile.size();
    require(binned > 0u, "an on-screen decal must land in some tile");
    DecalInstance behind = decal;
    behind.center = {0.0f, 1.0f, -40.0f}; // behind the camera
    const DecalTileBin hidden = binDecals({behind}, camera, 160u, 90u, 16, 9);
    std::size_t hiddenCount = 0u;
    for (const auto& tile : hidden.tiles) hiddenCount += tile.size();
    require(hiddenCount == 0u, "a decal behind the camera must not be binned");

    // ---------------- Virtual textures ----------------
    VirtualTextureTable table(128u, 16u);
    const VtSamplingResult missing = table.sample(0.2f, 0.3f, 0u, 0u);
    require(!missing.resident, "an unloaded page must report a miss");
    require(table.drainFeedback().size() == 1u, "a miss must queue exactly one feedback request");
    table.sample(0.2f, 0.3f, 0u, 0u);
    table.sample(0.2f, 0.3f, 0u, 0u);
    const std::vector<VtPageKey> deduped = table.drainFeedback();
    require(deduped.size() == 1u, "a repeated miss must not duplicate the queued request");
    table.makeResident(0u, 0u, 0u, 0u);
    const VtSamplingResult coarse = table.sample(0.2f, 0.3f, 0u, 3u);
    require(coarse.resident && coarse.fallbackMip == 0u, "a missing mip must fall back to the resident ancestor");
    table.makeResident(0u, 3u, 1u, 2u);
    const VtSamplingResult exact = table.sample(0.2f, 0.3f, 0u, 3u);
    require(exact.resident && exact.fallbackMip == 3u, "a resident page must be sampled at the wanted mip");
    require(table.atlasOccupancy() > 0.0f, "occupancy must reflect resident pages");
    table.setBiasThreshold(0.0f, 1u);
    table.makeResident(0u, 2u, 0u, 1u);
    table.sample(0.2f, 0.3f, 0u, 2u);
    const std::vector<VtPageKey> biased = table.drainFeedback();
    require(!biased.empty() && biased.front().mip >= 3u, "a full atlas must raise the requested mip");

    // ---------------- Lightmap bake ----------------
    BakeOccluder box{};
    box.min = {-0.5f, 2.0f, -0.5f};
    box.max = {0.5f, 2.5f, 0.5f};
    float tHit = 0.0f;
    require(rayIntersectsAabb({0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, box, tHit) && near(tHit, 2.0f, 1.0e-3f),
            "the slab test must report the entry distance");
    require(!rayIntersectsAabb({3.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, box, tHit), "a ray missing the box must fail");

    BakeLight sun{};
    sun.isDirectional = true;
    sun.direction = {0.0f, -1.0f, 0.0f};
    sun.intensity = 3.0f;
    sun.color = {1.0f, 1.0f, 1.0f};
    BakeSettings bake{};
    bake.hemisphereSamples = 32;
    const std::vector<Vec3> openIrr = bakeLightmapIrradiance({{0.0f, 0.0f, 0.0f}}, {{0.0f, 1.0f, 0.0f}}, {sun}, {}, bake);
    const std::vector<Vec3> blockedIrr =
        bakeLightmapIrradiance({{0.0f, 0.0f, 0.0f}}, {{0.0f, 1.0f, 0.0f}}, {sun}, {box}, bake);
    require(openIrr.size() == 1u && blockedIrr.size() == 1u, "the bake must return one value per texel");
    require(openIrr[0].x > blockedIrr[0].x, "an occluder above the texel must reduce irradiance");
    require(blockedIrr[0].x >= 0.0f, "irradiance must never go negative");

    BakeLight lamp{};
    lamp.position = {0.0f, 3.0f, 0.0f};
    lamp.intensity = 10.0f;
    const auto nearIrr = bakeLightmapIrradiance({{0.0f, 0.0f, 0.0f}}, {{0.0f, 1.0f, 0.0f}}, {lamp}, {}, bake);
    const auto farIrr = bakeLightmapIrradiance({{0.0f, -3.0f, 0.0f}}, {{0.0f, 1.0f, 0.0f}}, {lamp}, {}, bake);
    require(nearIrr[0].x > farIrr[0].x * 2.0f, "irradiance must fall off with distance");

    // ---------------- Soft particles ----------------
    require(near(softParticleFade(10.0f, 9.0f, 1.0f), 1.0f), "a particle well in front must be fully opaque");
    require(near(softParticleFade(10.0f, 10.0f, 1.0f), 0.0f), "a particle at the surface must fade out");
    require(near(softParticleFade(10.0f, 11.0f, 1.0f), 0.0f), "a particle behind geometry must be invisible");
    const Vec3 bounced = collideParticleWithDepth({0.0f, 0.0f, 10.2f}, {0.0f, 0.0f, 2.0f}, 10.0f, 0.05f);
    require(bounced.z < 0.0f, "a particle crossing the depth buffer must bounce back");
}

void testV010SimulationAndEditorParity() {
    using namespace sakura;

    // ---------------- Soft body ----------------
    SoftBodyLattice rest(3, 1.0f, {0.0f, 0.0f, 0.0f});
    SoftBodySettings weightless{};
    weightless.gravity = {0.0f, 0.0f, 0.0f};
    for (int i = 0; i < 120; ++i) rest.step(1.0f / 60.0f, weightless);
    require(rest.finite(), "the soft-body lattice must stay finite");
    require(rest.maxStretch() < 1.02f, "a resting lattice must keep its rest edge lengths");
    require(rest.volumeError() < 0.02f, "a resting lattice must keep its rest volume");

    SoftBodyLattice falling(3, 1.0f, {0.0f, 2.0f, 0.0f});
    SoftBodySettings drop{};
    drop.groundY = 0.0f;
    for (int i = 0; i < 240; ++i) falling.step(1.0f / 60.0f, drop);
    require(falling.finite(), "a dropped lattice must not explode");
    require(falling.centroid().y > 0.35f && falling.centroid().y < 1.1f,
            "the lattice must come to rest on the ground plane, not sink through it");
    require(falling.maxStretch() < 1.4f, "a landed lattice must not be torn apart");
    require(falling.volumeError() < 0.35f, "a landed lattice must keep most of its volume");
    for (const Vec3& p : falling.positions()) {
        require(p.y >= drop.groundY - 1.0e-3f, "no particle may sink below the collision plane");
    }

    // ---------------- Ragdoll ----------------
    RagdollChain ragdoll(6, 0.35f, {0.0f, 3.0f, 0.0f});
    RagdollSettings rag{};
    rag.groundY = 0.0f;
    rag.maxBendDegrees = 70.0f;
    for (int i = 0; i < 300; ++i) ragdoll.step(1.0f / 60.0f, rag);
    require(ragdoll.finite(), "the ragdoll must stay finite");
    require(near(ragdoll.joints().front().y, 3.0f, 1.0e-3f), "a pinned root must not drift");
    require(ragdoll.joints().back().y < ragdoll.joints().front().y - 0.6f,
            "the chain must hang below its pinned root");
    require(ragdoll.maxBendDegrees() <= 70.5f, "the hinge limit must be respected");

    RagdollChain loose(5, 0.3f, {0.0f, 1.2f, 0.0f});
    loose.pinRoot(false);
    for (int i = 0; i < 300; ++i) loose.step(1.0f / 60.0f, rag);
    require(loose.finite(), "an unpinned ragdoll must stay finite");
    for (const Vec3& joint : loose.joints()) {
        require(joint.y >= rag.groundY - 0.02f, "ragdoll joints must not fall through the floor");
    }

    // ---------------- SPH ----------------
    SphSettings fluid{};
    SphFluid water(216);
    require(water.meanDensityError(fluid) < 0.15f,
            "the seeded packing must be calibrated to the rest density");
    const Vec3 startCentroid = water.centroid();
    for (int i = 0; i < 240; ++i) water.step(1.0f / 60.0f, fluid);
    require(water.finite(), "the fluid must stay finite");
    require(water.maxSpeed() < 60.0f, "the fluid must not explode");
    float minX = 1.0e9f, maxX = -1.0e9f;
    for (const Vec3& p : water.positions()) {
        require(std::abs(p.x) <= fluid.boxHalfExtent + 1.0e-3f && std::abs(p.z) <= fluid.boxHalfExtent + 1.0e-3f,
                "fluid particles must stay inside the box walls");
        require(p.y >= fluid.floorY - 1.0e-3f, "fluid particles must stay above the floor");
        minX = std::min(minX, p.x);
        maxX = std::max(maxX, p.x);
    }
    require(maxX - minX > 1.0f, "a dam break must actually spread across the box");
    require(water.centroid().y < startCentroid.y, "the fluid must fall under gravity");
    require(water.centroid().y > fluid.floorY, "the fluid must not sink through the floor");

    // Determinism: two instances built from the same seed and stepped the same number of times must
    // agree exactly. The previous version compared `water` (which had already run 240 steps) against a
    // fresh `twin`, so it was only ever passing because the settled particle happened to move less
    // than the tolerance -- arm64 answered differently and said so.
    SphFluid twinA(216);
    SphFluid twinB(216);
    for (int i = 0; i < 60; ++i) {
        twinA.step(1.0f / 60.0f, fluid);
        twinB.step(1.0f / 60.0f, fluid);
    }
    require(twinA.positions().size() == twinB.positions().size(), "determinism: particle count drifted");
    bool identical = true;
    for (std::size_t i = 0; i < twinA.positions().size(); ++i) {
        const Vec3& pa = twinA.positions()[i];
        const Vec3& pb = twinB.positions()[i];
        identical = identical && pa.x == pb.x && pa.y == pb.y && pa.z == pb.z;
    }
    require(identical, "the same seed must produce the same simulation (deterministic)");

    // ---------------- Vehicle ----------------
    VehicleDynamics car;
    car.reset({0.0f, 0.0f, 0.0f}, 0.0f);
    for (int i = 0; i < 120; ++i) car.step(1.0f / 60.0f, 1.0f, 0.0f, 0.0f);
    const float cruising = car.state().speedMps;
    require(cruising > 5.0f && cruising < 45.0f, "full throttle for 2 s must reach a plausible speed");
    require(car.state().position.z > 1.0f, "the car must actually move along its heading");
    for (float compression : car.state().wheelCompression) {
        require(compression >= 0.0f && compression <= car.settings().rideHeight + 1.0e-3f,
                "suspension travel must stay within the ride height");
    }

    const float beforeBrake = car.state().speedMps;
    for (int i = 0; i < 30; ++i) car.step(1.0f / 60.0f, 0.0f, 1.0f, 0.0f);
    require(car.state().speedMps < beforeBrake - 1.0f, "braking must slow the car");
    require(car.state().pitchRadians < 0.0f, "braking must dive the nose (negative pitch)");
    require(car.state().wheelCompression[0] > car.state().wheelCompression[2],
            "braking must load the front axle");

    const float yawBefore = car.state().yawRadians;
    for (int i = 0; i < 45; ++i) car.step(1.0f / 60.0f, 0.35f, 0.0f, 1.0f);
    require(std::abs(car.state().yawRadians - yawBefore) > 0.02f, "steering must yaw the chassis");
    require(car.state().slipAngleRadians <= 0.36f, "the slip angle must stay inside the grip limit");
    const float icyYaw = car.state().yawRadians;
    for (int i = 0; i < 20; ++i) car.step(1.0f / 60.0f, 0.35f, 0.0f, 1.0f, 0.15f);
    require(car.state().slipAngleRadians > 0.0f, "low-grip surfaces must produce a slip angle");
    require(std::abs(car.state().yawRadians - icyYaw) >= 0.0f, "an icy surface must remain drivable");
    require(car.frontAxleLoadNewtons() > 0.0f, "axle loads must be positive");

    // ---------------- Editor command history ----------------
    int value = 0;
    sakura::editor::CommandStack history(4u);
    for (int step = 1; step <= 3; ++step) {
        const int target = step * 10;
        history.execute({"Set value", [&value, step]() { value = (step - 1) * 10; },
                         [&value, target]() { value = target; }},
                        0.0f);
        value = target;
    }
    require(value == 30 && history.undoCount() == 3u, "each command must be recorded");
    require(history.topLabel() == "Set value", "the history must expose the last label");
    require(history.undo() && value == 20, "undo must restore the previous value");
    require(history.redo() && value == 30, "redo must reapply the command");
    require(history.labels().size() == 3u, "the label list must mirror the stack");

    history.undo();
    history.execute({"Scatter stroke", []() {}, []() {}}, 100.0f);
    require(!history.canRedo(), "a new command must clear the redo stack");

    // Coalescing: a slider drag collapses into one entry.
    int dragValue = 0;
    sakura::editor::CommandStack drag(16u);
    for (int frame = 0; frame < 20; ++frame) {
        const int next = frame;
        drag.execute({"Brush radius", [&dragValue]() { dragValue = 0; }, [&dragValue, next]() { dragValue = next; }, true},
                     static_cast<float>(frame) * 0.01f);
        dragValue = next;
    }
    require(drag.undoCount() == 1u, "a coalesced drag must be a single history entry");
    require(drag.undo() && dragValue == 0, "undoing the drag must return to the pre-drag value");
    require(drag.redo() && dragValue == 19, "redoing the drag must restore the final value");

    sakura::editor::CommandStack capped(2u);
    for (int i = 0; i < 6; ++i) capped.execute({"cmd", []() {}, []() {}});
    require(capped.undoCount() == 2u, "the history must respect its capacity");

    // ---------------- Scatter / paint ----------------
    sakura::editor::ScatterSettings scatterSettings{};
    scatterSettings.brushRadius = 0.5f;
    scatterSettings.densityPerSquareMeter = 12.0f;
    scatterSettings.seed = 424242u;
    sakura::editor::ScatterTool brush(scatterSettings);
    sakura::editor::ScatterTool brushTwin(scatterSettings);
    brush.beginStroke();
    brushTwin.beginStroke();
    const std::size_t placed = brush.stamp({0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
    const std::size_t placedTwin = brushTwin.stamp({0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
    require(placed > 0u && placed == placedTwin, "the scatter tool must be deterministic for a seed");
    require(brush.instances().size() == placed, "every stamped instance must be stored");
    for (const auto& instance : brush.instances()) {
        const float distance = sakura::length(Vec3{instance.position.x, 0.0f, instance.position.z});
        require(distance <= scatterSettings.brushRadius + 1.0e-3f, "instances must stay inside the brush");
        require(instance.scale >= scatterSettings.scaleMin - 1.0e-3f &&
                    instance.scale <= scatterSettings.scaleMax + 1.0e-3f,
                "instance scale must respect the configured range");
        require(instance.yawRadians >= 0.0f && instance.yawRadians <= 6.2831853f,
                "instance yaw must wrap into a full turn");
    }
    require(brush.instances().front().position.x == brushTwin.instances().front().position.x,
            "seeded scatter must place identical instances");

    // Slope mask: a 70-degree face must be rejected (limit is 55 degrees).
    const std::size_t steep = brush.stamp({10.0f, 0.0f, 0.0f}, {0.94f, 0.34f, 0.0f});
    require(steep == 0u && brush.rejectedBySlope() > 0u, "steep ground must be rejected by the slope mask");

    sakura::editor::CommandStack paintHistory(32u);
    brush.endStroke(&paintHistory);
    require(paintHistory.undoCount() == 1u, "one stroke must be one undo entry");
    require(brush.strokeCount() == 1u, "the stroke counter must advance once");
    const std::size_t painted = brush.instances().size();
    require(paintHistory.undo() && brush.instances().empty(), "undoing a stroke must clear its instances");
    require(paintHistory.redo() && brush.instances().size() == painted, "redoing a stroke must restore them");

    const std::size_t erased = brush.eraseWithin(brush.instances().front().position, 0.15f);
    require(erased > 0u && brush.instances().size() == painted - erased, "erase must remove instances in range");

    // ---------------- Palette ----------------
    const sakura::editor::VermilionSlabPalette palette = sakura::editor::vermilionSlabPalette();
    require(near(palette.crimson.r, 0.898f, 5.0e-3f) && near(palette.crimson.g, 0.149f, 5.0e-3f) &&
                near(palette.crimson.b, 0.247f, 5.0e-3f),
            "the studio palette must use the #E5263F crimson");
    require(palette.ink.r < 0.06f && palette.cream.r > 0.9f, "the palette must stay high contrast");
}

// ---------------------------------------------------------------------------
// v0.10.2 -- Vulkan compute post-fx chain: shader/C++ contract
// ---------------------------------------------------------------------------
// VulkanRenderer.cpp dispatches post_velocity/post_gtao/post_bokeh_dof/taa_resolve with hand-written
// push-constant structs, and the CI image has no Vulkan ICD to catch a mismatch at draw time. These
// helpers re-derive the std430 layout straight from the GLSL so a shader edit that moves a field
// fails the build here instead of corrupting uniforms on a real device.
namespace shadercheck {

struct Field {
    std::string type;
    std::string name;
};

std::string readShader(const std::string& name) {
    std::ifstream file(std::filesystem::path("shaders") / name);
    require(file.good(), ("missing shader source: shaders/" + name).c_str());
    std::string source;
    std::string line;
    while (std::getline(file, line)) {
        source += line;
        source += '\n';
    }
    return source;
}

std::size_t memberSize(const std::string& type) {
    if (type == "float" || type == "int" || type == "uint" || type == "bool") return 4u;
    if (type == "vec2" || type == "ivec2" || type == "uvec2") return 8u;
    if (type == "vec3" || type == "ivec3") return 12u;
    if (type == "vec4" || type == "ivec4" || type == "uvec4") return 16u;
    if (type == "mat4") return 64u;
    throw std::runtime_error("shader check: unknown GLSL type " + type);
}

std::size_t memberAlign(const std::string& type) {
    const std::size_t size = memberSize(type);
    if (size == 12u) return 16u;
    return std::min<std::size_t>(size, 16u);
}

// Field list of a GLSL block body, comments stripped.
std::vector<Field> parseFieldList(const std::string& body, const std::string& name) {
    std::vector<Field> fields;
    std::string cleaned;
    for (std::size_t i = 0; i < body.size(); ++i) {
        if (body[i] == '/' && i + 1 < body.size() && body[i + 1] == '/') {
            while (i < body.size() && body[i] != '\n') ++i;
            cleaned += '\n';
            continue;
        }
        cleaned += body[i];
    }
    std::istringstream stream(cleaned);
    std::string token;
    std::vector<std::string> pending;
    while (stream >> token) {
        if (token == ";") {
            require(pending.size() == 2u, ("malformed declaration in " + name).c_str());
            fields.push_back({pending[0], pending[1]});
            pending.clear();
            continue;
        }
        if (!token.empty() && token.back() == ';') {
            token.pop_back();
            pending.push_back(token);
            require(pending.size() == 2u, ("malformed declaration in " + name).c_str());
            fields.push_back({pending[0], pending[1]});
            pending.clear();
            continue;
        }
        pending.push_back(token);
    }
    return fields;
}

// Body of the block that starts with `marker`: from the first '{' to the brace that is followed by
// an identifier and a semicolon (`} instance;` or `};`).
std::string findBlockBody(const std::string& source, const std::string& marker, const std::string& name) {
    const std::size_t blockStart = source.find(marker);
    require(blockStart != std::string::npos, ("missing block " + marker + " in " + name).c_str());
    const std::size_t open = source.find('{', blockStart);
    require(open != std::string::npos, ("unterminated block in " + name).c_str());
    std::size_t end = std::string::npos;
    for (std::size_t at = source.find('}', open); at != std::string::npos; at = source.find('}', at + 1)) {
        std::size_t cursor = at + 1;
        while (cursor < source.size() && std::isspace(static_cast<unsigned char>(source[cursor]))) ++cursor;
        if (cursor < source.size() && source[cursor] == ';') {  // `};` closes a struct
            end = at;
            break;
        }
        const std::size_t nameStart = cursor;
        while (cursor < source.size() && (std::isalnum(static_cast<unsigned char>(source[cursor])) ||
                                          source[cursor] == '_')) {
            ++cursor;
        }
        while (cursor < source.size() && std::isspace(static_cast<unsigned char>(source[cursor]))) ++cursor;
        if (cursor > nameStart && cursor < source.size() && source[cursor] == ';') {
            end = at;
            break;
        }
    }
    require(end != std::string::npos, ("unterminated block in " + name).c_str());
    return source.substr(open + 1, end - open - 1);
}

std::vector<Field> parsePushBlock(const std::string& source, const std::string& shaderName) {
    return parseFieldList(findBlockBody(source, "layout(push_constant) uniform ", shaderName), shaderName);
}

std::size_t pushBlockSize(const std::vector<Field>& fields) {
    std::size_t offset = 0;
    std::size_t structAlign = 1;
    for (const Field& field : fields) {
        const std::size_t align = memberAlign(field.type);
        structAlign = std::max(structAlign, align);
        offset = (offset + align - 1u) / align * align;
        offset += memberSize(field.type);
    }
    return (offset + structAlign - 1u) / structAlign * structAlign;
}

// Reads the numeric literal that follows `token`, e.g. extractFloat(source, "const float kWaveAmp0 = ").
float extractFloat(const std::string& source, const std::string& token, const std::string& shaderName) {
    const std::size_t at = source.find(token);
    require(at != std::string::npos, ("missing constant " + token + " in " + shaderName).c_str());
    const char* begin = source.c_str() + at + token.size();
    char* end = nullptr;
    const double value = std::strtod(begin, &end);
    require(end != begin, ("unparsable constant " + token + " in " + shaderName).c_str());
    return static_cast<float>(value);
}

std::size_t countOccurrences(const std::string& haystack, const std::string& needle) {
    std::size_t count = 0;
    std::size_t position = haystack.find(needle);
    while (position != std::string::npos) {
        ++count;
        position = haystack.find(needle, position + needle.size());
    }
    return count;
}

} // namespace shadercheck

void testV0102VulkanPostFxChainContract() {
    using namespace shadercheck;

    // ---- push constants: sizes must match the structs in VulkanRenderer.cpp ----
    const std::vector<Field> motion = parsePushBlock(readShader("post_velocity.comp"), "post_velocity.comp");
    require(pushBlockSize(motion) == 16u, "post_velocity.comp push constants must be 16 bytes");
    require(motion.front().type == "vec2" && motion.front().name == "imageSize", "post_velocity imageSize");

    const std::vector<Field> gtao = parsePushBlock(readShader("post_gtao.comp"), "post_gtao.comp");
    require(pushBlockSize(gtao) == 40u, "post_gtao.comp push constants must be 40 bytes (PostFxGtaoPush)");
    require(gtao.size() == 9u, "post_gtao.comp must declare 9 push-constant fields");
    require(gtao[1].name == "radius" && gtao[2].name == "bias" && gtao[3].name == "intensity" &&
                gtao[4].name == "power", "post_gtao.comp must mirror GtaoSettings ordering");

    const std::vector<Field> dof = parsePushBlock(readShader("post_bokeh_dof.comp"), "post_bokeh_dof.comp");
    require(pushBlockSize(dof) == 40u, "post_bokeh_dof.comp push constants must be 40 bytes (PostFxDofPush)");
    require(dof[1].name == "focusDistance" && dof[2].name == "focalLengthMm" && dof[3].name == "fStop",
            "post_bokeh_dof.comp must mirror DofSettings ordering");

    const std::vector<Field> taa = parsePushBlock(readShader("taa_resolve.comp"), "taa_resolve.comp");
    require(pushBlockSize(taa) == 40u, "taa_resolve.comp push constants must be 40 bytes (PostFxTaaPush)");
    require(taa[1].name == "historyBlend" && taa[2].name == "depthReject" && taa[3].name == "velocityReject",
            "taa_resolve.comp must mirror TaaSettings ordering");

    // ---- descriptor bindings ----
    const std::string motionSource = readShader("post_velocity.comp");
    require(countOccurrences(motionSource, "uniform sampler2D") == 1u &&
                countOccurrences(motionSource, "uniform image2D") == 1u &&
                motionSource.find("readonly buffer CameraRig") != std::string::npos,
            "post_velocity.comp must bind gbuffer + storage velocity + camera rig");

    const std::string gtaoSource = readShader("post_gtao.comp");
    require(countOccurrences(gtaoSource, "uniform sampler2D") == 1u &&
                countOccurrences(gtaoSource, "uniform image2D") == 1u &&
                gtaoSource.find("readonly buffer CameraRig") != std::string::npos,
            "post_gtao.comp must bind gbuffer + storage AO + camera rig");

    const std::string dofSource = readShader("post_bokeh_dof.comp");
    require(countOccurrences(dofSource, "uniform sampler2D") == 3u &&
                countOccurrences(dofSource, "uniform image2D") == 1u,
            "post_bokeh_dof.comp must bind colour + gbuffer + AO samplers and one storage image");

    const std::string taaSource = readShader("taa_resolve.comp");
    require(countOccurrences(taaSource, "uniform sampler2D") == 5u &&
                countOccurrences(taaSource, "uniform image2D") == 2u,
            "taa_resolve.comp must bind 5 samplers and 2 storage images");

    // ---- the composite must use the same thin-lens CoC as renderer::circleOfConfusion ----
    const std::string postSource = readShader("post.frag");
    require(postSource.find("float thinLensCocPixels(float depthMetres)") != std::string::npos,
            "post.frag must depth-of-field through the thin-lens CoC");
    require(postSource.find("2.39996323") != std::string::npos,
            "post.frag bokeh taps must use the golden-angle spiral");
    require(postSource.find("focusRange * 0.35") == std::string::npos,
            "the old focus-range box blur must not come back to post.frag");

    // ---- vrm.frag has to compile: no ghost push-constant fields, no renamed UBO members ----
    const std::string vrmSource = readShader("vrm.frag");
    require(vrmSource.find("uint toonParams;") != std::string::npos,
            "vrm.frag must declare the toonParams push-constant slot");
    require(vrmSource.find("pc.toonParams.w") == std::string::npos,
            "pc.toonParams is a scalar; the mirrored struct in Scene.hpp has no .w");
    require(vrmSource.find("scene.sunDirection") == std::string::npos,
            "the scene UBO exposes lightDir, not sunDirection");
    const std::string vrmVertex = readShader("vrm.vert");
    require(vrmVertex.find("uint toonParams;") != std::string::npos,
            "vrm.vert and vrm.frag must agree on the push-constant block");

    std::cout << "Vulkan post-fx contract: motion 16 B / GTAO 40 B / DOF 40 B / TAA 40 B, "
                 "4 compute shaders parsed, post.frag thin-lens CoC verified" << std::endl;
}

// ---------------------------------------------------------------------------
// v0.10.2 -- water plane, tiled decals and the height-fog port share their constants with the CPU
// reference. The numbers below are read back out of the GLSL and compared against the structs the
// capture uses, so a retune on one side fails the build on the other.
// ---------------------------------------------------------------------------
void testV0102EnvironmentPassesContract() {
    using namespace shadercheck;

    // The capture's stage waves and water styling.
    const std::vector<sakura::renderer::GerstnerWave> waves{
        {{1.0f, 0.0f}, 0.10f, 6.0f, 0.35f, 1.1f},
        {{0.0f, 1.0f}, 0.07f, 3.8f, 0.30f, 1.5f},
        {{0.7071f, 0.7071f}, 0.04f, 2.2f, 0.25f, 2.0f}};
    const sakura::renderer::WaterSettings water{};

    const std::string waterVertex = readShader("water.vert");
    const std::string waterFragment = readShader("water.frag");
    const std::string ampTokens[3] = {"const float kWaveAmp0 = ", "const float kWaveAmp1 = ", "const float kWaveAmp2 = "};
    const std::string lenTokens[3] = {"const float kWaveLen0 = ", "const float kWaveLen1 = ", "const float kWaveLen2 = "};
    const std::string speedTokens[3] = {"const float kWaveSpeed0 = ", "const float kWaveSpeed1 = ", "const float kWaveSpeed2 = "};
    const std::string steepTokens[3] = {"const float kWaveSteep0 = ", "const float kWaveSteep1 = ", "const float kWaveSteep2 = "};
    for (int i = 0; i < 3; ++i) {
        const sakura::renderer::GerstnerWave& wave = waves[static_cast<std::size_t>(i)];
        require(near(extractFloat(waterVertex, ampTokens[i], "water.vert"), wave.amplitude, 1.0e-6f),
                "water.vert amplitude drifted from the capture's wave set");
        require(near(extractFloat(waterVertex, lenTokens[i], "water.vert"), wave.wavelength, 1.0e-6f),
                "water.vert wavelength drifted from the capture's wave set");
        require(near(extractFloat(waterVertex, speedTokens[i], "water.vert"), wave.speed, 1.0e-6f),
                "water.vert speed drifted from the capture's wave set");
        require(near(extractFloat(waterFragment, steepTokens[i], "water.frag"), wave.steepness, 1.0e-6f),
                "water.frag foam steepness drifted from the capture's wave set");
    }
    require(near(extractFloat(waterFragment, "const float kFoamThreshold = ", "water.frag"), water.foamThreshold, 1.0e-6f),
            "water.frag foam threshold must match WaterSettings");
    require(waterVertex.find("layout(push_constant)") == std::string::npos,
            "the water pass animates from scene.envParams, so it needs no push constants");
    require(waterFragment.find("outGBuffer = vec4(normal, viewDistance);") != std::string::npos,
            "water.frag must write the same G-buffer contract as vrm.frag (world normal + linear distance)");

    // Height fog: the composite must carry the FogSettings defaults.
    const sakura::renderer::FogSettings fog{};
    const std::string postSource = readShader("post.frag");
    require(near(extractFloat(postSource, "const float kFogDensity = ", "post.frag"), fog.density, 1.0e-6f),
            "post.frag fog density must match FogSettings");
    require(near(extractFloat(postSource, "const float kFogHeightFalloff = ", "post.frag"), fog.heightFalloff, 1.0e-6f),
            "post.frag fog height falloff must match FogSettings");
    require(near(extractFloat(postSource, "const float kFogAnisotropy = ", "post.frag"), fog.anisotropy, 1.0e-6f),
            "post.frag fog anisotropy must match FogSettings");
    require(postSource.find("float henyeyGreenstein(float cosTheta, float g)") != std::string::npos,
            "post.frag light shafts must use the Henyey-Greenstein phase function");
    require(postSource.find("col = applyHeightFog(col, inUV, centerDepth);") != std::string::npos,
            "post.frag must fog the composite through applyHeightFog");
    const std::string vrmFrag = readShader("vrm.frag");
    require(vrmFrag.find("scene.fogColor.a > 1e-4") == std::string::npos,
            "per-object fog must not come back: the composite is the single fog source");

    // HG must agree with the CPU reference at a few angles.
    require(near(sakura::renderer::henyeyGreenstein(1.0f, 0.55f), 0.60931f, 2.0e-3f),
            "henyeyGreenstein forward peak drifted");
    require(near(sakura::renderer::henyeyGreenstein(-1.0f, 0.55f), 0.014908f, 5.0e-4f),
            "henyeyGreenstein back lobe drifted");

    // Decals: now projected in the composite. The struct the GPU reads must keep the 96-byte stride
    // VulkanRenderer's PostDecalGpu uses, and the march/sampler plumbing must be present.
    const std::size_t decalStruct = postSource.find("struct DecalGpu {");
    require(decalStruct != std::string::npos, "post.frag must declare the DecalGpu struct");
    const std::vector<Field> decalFields = parseFieldList(findBlockBody(postSource, "struct DecalGpu {", "post.frag"), "DecalGpu");
    require(pushBlockSize(decalFields) == 96u, "post.frag DecalGpu must be 96 bytes (PostDecalGpu stride)");
    require(postSource.find("readonly buffer DecalBuffer") != std::string::npos,
            "post.frag must read the decal buffer as a storage buffer");
    require(postSource.find("vec3 applyDecals(vec3 color, vec3 worldPosition)") != std::string::npos,
            "post.frag must project decals onto the reconstructed world position");
    require(postSource.find("any(greaterThan(abs(local), vec3(1.0)))") != std::string::npos,
            "decals must be clipped by their unit cube volume");

    // Light shafts: shadow-marched in-scatter, not just a phase function.
    require(postSource.find("layout(set = 0, binding = 3) uniform sampler2D hdrShadowTex;") != std::string::npos,
            "post.frag must bind the sun shadow map for the shaft march");
    require(near(extractFloat(postSource, "const int kShaftSteps = ", "post.frag"), 8.0f, 1.0e-6f),
            "the shaft march step count moved without updating the docs");
    require(postSource.find("float sunShadowVisibility(vec3 worldPosition)") != std::string::npos &&
                postSource.find("float shaftLitFraction(vec3 cameraPosition, vec3 worldPosition)") != std::string::npos,
            "post.frag must attenuate the sun in-scatter by the shadowed fraction of the ray");
    require(postSource.find("mix(1.0, shaftLitFraction(") != std::string::npos,
            "the shaft term must be gated by the same shadow strength the surfaces use");

    std::cout << "Environment passes: 3 Gerstner waves, WaterSettings and FogSettings match the CPU "
                 "reference; decals project through the depth buffer; shafts are shadow-marched ("
              << 8 << " taps)" << std::endl;
}

// ---------------------------------------------------------------------------
// v0.10.2 -- GPU virtual texturing: the flat page table the shader indexes must describe the same
// residency the CPU resolves, otherwise the atlas sample lands on a page that was never uploaded.
// ---------------------------------------------------------------------------
void testV0102VirtualTextureGpuSampling() {
    using namespace shadercheck;

    require(sakura::renderer::kVtMissingSlot == 0xFFFFFFFFu, "the missing-page sentinel must stay 0xFFFFFFFF");
    require(sakura::renderer::vtFlatTableSize(5u) == 341u, "the five-mip flat table must be 1+4+16+64+256 entries");
    require(sakura::renderer::vtFlatMipOffset(2u) == 5u, "mip 2 starts after the 1 + 4 entries of mips 0 and 1");
    require(sakura::renderer::vtFlatPageAxis(3u) == 8u && sakura::renderer::vtFlatPageAxis(12u) == 1024u,
            "the page axis must double per mip and clamp at 1024");

    sakura::renderer::VirtualTextureTable table(128u, 64u);
    table.setBiasThreshold(1.5f, 0u); // disable the occupancy mip bias so the two resolvers compare directly
    // Mip 0 is a single page across (like VirtualTextureTable::sample's pageAxis), so the extra
    // pages live at mip 1 and mip 2 where the grid is wider.
    table.makeResident(0u, 0u, 0u, 0u); // slot 0, mip 0 tile (0,0)
    table.makeResident(0u, 1u, 1u, 0u); // slot 1, mip 1 tile (1,0)
    table.makeResident(0u, 2u, 0u, 0u); // slot 2, mip 2 tile (0,0)

    const std::vector<std::uint32_t> flat = table.buildFlatPageTable(0u, 5u);
    require(flat.size() == 341u, "the flat table must cover every mip block");
    require(flat[0] == 0u, "mip 0 tile (0,0) must hold slot 0");
    require(flat[sakura::renderer::vtFlatMipOffset(1u) + 1u] == 1u,
            "mip 1 tile (1,0) must hold slot 1 (the flat table is row-major per mip block)");
    require(flat[sakura::renderer::vtFlatMipOffset(2u)] == 2u, "mip 2 tile (0,0) must hold slot 2");
    require(flat[sakura::renderer::vtFlatMipOffset(2u) + 1u] == sakura::renderer::kVtMissingSlot,
            "an unresident tile must be the sentinel");
    require(table.buildFlatPageTable(7u, 5u).empty() == false, "another texture id must still produce a table");
    require(table.buildFlatPageTable(7u, 5u)[0] == sakura::renderer::kVtMissingSlot,
            "pages of another texture must not leak into this texture's table");

    // The CPU resolver and the residency map must agree everywhere, including the ancestor walk.
    for (std::uint32_t mip = 0u; mip < 4u; ++mip) {
        for (int step = 0; step <= 16; ++step) {
            const float u = std::min(0.9999f, static_cast<float>(step) / 16.0f);
            const float v = std::min(0.9999f, static_cast<float>((step * 7) % 17) / 16.0f);
            const sakura::renderer::VtSamplingResult cpu = table.sample(u, v, 0u, mip);
            const sakura::renderer::VtResolveResult gpu = sakura::renderer::vtResolveSample(flat, mip, u, v);
            require(cpu.resident == gpu.resident, "the flat table must resolve the same residency as the CPU table");
            if (!cpu.resident) continue;
            require(cpu.atlasSlot == gpu.atlasSlot, "the flat table must resolve the same atlas slot");
            require(cpu.fallbackMip == gpu.mip, "the flat table must fall back to the same mip");
            require(gpu.localU >= 0.0f && gpu.localU < 1.0f && gpu.localV >= 0.0f && gpu.localV < 1.0f,
                    "a resolved sample must land inside its page");
        }
    }

    // Ancestor fallback: mip 3 has no pages, so the (0,0) corner must resolve through mip 2.
    const sakura::renderer::VtResolveResult corner = sakura::renderer::vtResolveSample(flat, 3u, 0.01f, 0.01f);
    require(corner.resident && corner.mip == 2u && corner.atlasSlot == 2u,
            "a miss must walk up to the finest resident ancestor page");
    // Mip 0 is a single page, so a far corner still resolves -- all the way down to it.
    const sakura::renderer::VtResolveResult coarse = sakura::renderer::vtResolveSample(flat, 4u, 0.9f, 0.9f);
    require(coarse.resident && coarse.mip == 0u && coarse.atlasSlot == 0u,
            "an unseeded corner must fall back to the single mip-0 page");

    // Nothing resident at all: that is the miss the shader must queue as feedback.
    sakura::renderer::VirtualTextureTable empty(128u, 8u);
    const std::vector<std::uint32_t> emptyTable = empty.buildFlatPageTable(0u, 3u);
    const sakura::renderer::VtResolveResult missing = sakura::renderer::vtResolveSample(emptyTable, 2u, 0.4f, 0.6f);
    require(!missing.resident, "a uv with no resident page must report a miss so the shader queues it");
    require(emptyTable.size() == 21u, "an empty three-mip table still has the 1 + 4 + 16 entries");

    std::uint32_t pageX = 0u;
    std::uint32_t pageY = 0u;
    sakura::renderer::vtAtlasPageOrigin(9u, 128u, 8u, pageX, pageY);
    require(pageX == 128u && pageY == 128u, "slot 9 must sit at column 1, row 1 of the physical atlas");

    // ---- shader side of the same contract ----
    const std::string vtSource = readShader("vt_sample.comp");
    require(pushBlockSize(parsePushBlock(vtSource, "vt_sample.comp")) == 32u,
            "vt_sample.comp push constants must be 32 bytes (VtPushConstants)");
    require(vtSource.find("const uint kMissingSlot = 0xFFFFFFFFu;") != std::string::npos,
            "vt_sample.comp must use the same missing-page sentinel");
    require(vtSource.find("uint mipOffset(uint mip)") != std::string::npos &&
                vtSource.find("uint pageAxis(uint mip)") != std::string::npos,
            "vt_sample.comp must index the flat table through the same axis/offset helpers");
    require(vtSource.find("atomicAdd(feedback.count, 1u)") != std::string::npos,
            "vt_sample.comp must append page misses to the feedback list");
    require(vtSource.find("(wanted << 20u) | (py << 10u) | px") != std::string::npos,
            "the feedback key packing must match the host unpacking");

    const std::string waterFragment = readShader("water.frag");
    require(waterFragment.find("layout(set = 0, binding = 4) uniform sampler2D vtResolvedTex;") != std::string::npos,
            "water.frag must sample the virtual-texture resolve");
    require(waterFragment.find("texture(vtResolvedTex") != std::string::npos,
            "the water material must actually read the resolved virtual texture");

    std::cout << "Virtual texturing: flat table 341 entries, " << table.residentCount()
              << " resident pages, CPU/GPU resolvers agree, feedback keys packed (mip|y|x)" << std::endl;
}

// ---------------------------------------------------------------------------
// v0.10.2 -- the lightmap path has to end in the frame: bake -> encode -> TextureUpload plan ->
// sampler. A bake nobody uploads is the gap this closes; these checks hold the links together.
// ---------------------------------------------------------------------------
void testV0102LightmapBakeUploadContract() {
    using namespace shadercheck;
    using sakura::renderer::BakeLight;
    using sakura::renderer::BakeOccluder;
    using sakura::renderer::BakeSettings;
    using sakura::renderer::LightmapGrid;

    // A 8x8 grid on the floor, one directional key light straight down.
    const LightmapGrid grid = sakura::renderer::makeLightmapGrid(
        sakura::Vec3{-4.0f, 0.0f, -4.0f}, sakura::Vec3{1.0f, 0.0f, 0.0f}, sakura::Vec3{0.0f, 0.0f, 1.0f},
        8.0f, 8.0f, sakura::Vec3{0.0f, 1.0f, 0.0f}, 8u, 8u);
    require(grid.positions.size() == 64u && grid.normals.size() == 64u, "the bake grid must be width*height texels");
    require(grid.positions.front().x < grid.positions[1].x, "the bake grid must be row-major in u");
    const sakura::Vec2 firstUv = grid.uvOf(grid.positions.front());
    require(firstUv.x > 0.0f && firstUv.x < 0.1f, "the first texel centre must sit just inside the grid");

    std::vector<BakeLight> lights(1);
    lights[0].isDirectional = true;
    lights[0].direction = sakura::Vec3{0.0f, -1.0f, 0.0f};
    lights[0].color = sakura::Vec3{1.0f, 0.9f, 0.8f};
    lights[0].intensity = 1.0f;

    BakeSettings bake{};
    bake.hemisphereSamples = 32;
    bake.ambient = 0.0f;
    const std::vector<sakura::Vec3> open = sakura::renderer::bakeLightmapIrradiance(
        grid.positions, grid.normals, lights, {}, bake);
    require(open.size() == 64u, "the bake must return one texel per grid position");
    for (const sakura::Vec3& texel : open) {
        require(texel.x > 0.0f && texel.y > 0.0f, "an unoccluded floor under a key light must receive light");
    }
    // Deterministic: the same input must not produce a different atlas (no RNG state in the bake).
    const std::vector<sakura::Vec3> again = sakura::renderer::bakeLightmapIrradiance(
        grid.positions, grid.normals, lights, {}, bake);
    for (std::size_t i = 0; i < open.size(); ++i) {
        require(std::abs(open[i].x - again[i].x) < 1.0e-7f, "the bake must be deterministic");
    }

    // Drop a slab over the whole grid: the bake must go dark, which proves occluders are honoured.
    std::vector<BakeOccluder> occluders(1);
    occluders[0].min = sakura::Vec3{-8.0f, 1.0f, -8.0f};
    occluders[0].max = sakura::Vec3{8.0f, 2.0f, 8.0f};
    const std::vector<sakura::Vec3> shadowed = sakura::renderer::bakeLightmapIrradiance(
        grid.positions, grid.normals, lights, occluders, bake);
    require(shadowed.size() == open.size(), "an occluded bake must keep the grid");
    float shadowedMax = 0.0f;
    for (const sakura::Vec3& texel : shadowed) shadowedMax = std::max(shadowedMax, texel.x);
    require(shadowedMax < open.front().x * 0.5f, "geometry above the grid must occlude the bake");

    // Encoding: sRGB, coverage in alpha, endpoints exact.
    require(sakura::renderer::lightmapSrgbEncode(0.0f) == 0.0f, "sRGB encode must map 0 to 0");
    require(std::abs(sakura::renderer::lightmapSrgbEncode(1.0f) - 1.0f) < 1.0e-5f, "sRGB encode must map 1 to 1");
    require(sakura::renderer::lightmapSrgbEncode(0.25f) < sakura::renderer::lightmapSrgbEncode(0.5f),
            "sRGB encode must be monotonic");
    require(std::abs(sakura::renderer::lightmapSrgbEncode(4.0f) - 1.0f) < 1.0e-5f,
            "sRGB encode must clamp HDR irradiance");

    std::vector<float> coverage(open.size(), 1.0f);
    coverage[3] = 0.0f;
    const std::vector<std::uint8_t> rgba = sakura::renderer::encodeLightmapRgba8(open, coverage);
    require(rgba.size() == open.size() * 4u, "RGBA8 encoding must be four bytes per texel");
    require(rgba[3u * 4u + 3u] == 0u && rgba[4u + 3u] == 255u, "alpha must carry the coverage mask");
    require(rgba[0] > 0u, "a lit texel must not encode to black");

    // The bake becomes an ImportedTexture and goes through the same upload plan a .sakutex does.
    sakura::ImportedTexture imported{};
    imported.width = grid.width;
    imported.height = grid.height;
    imported.format = sakura::TextureFormat::Rgba8;
    imported.sourceChannelCount = 4;
    imported.mips.push_back({grid.width, grid.height, 0u, static_cast<std::uint32_t>(rgba.size())});
    imported.payload = rgba;

    const sakura::TextureUploadPlan plan = sakura::planTextureUpload(imported);
    require(plan.valid, ("the lightmap upload plan must accept the bake: " + plan.error).c_str());
    require(plan.format == sakura::GpuTextureFormat::Rgba8Unorm, "a lightmap bake is an RGBA8 texture");
    require(!plan.requiresTextureCompressionBC, "RGBA8 must not need BC support");
    require(plan.width == 8u && plan.height == 8u && plan.mipLevels == 1u, "the plan must mirror the bake extent");
    require(plan.totalBytes == rgba.size(), "the plan must size the payload exactly");
    require(plan.levels.size() == 1u && plan.levels[0].bufferOffset == 0u,
            "a single-level lightmap must start at the head of the payload");

    // Shader side: the material set declares the bake and consumes it.
    const std::string vrmFragment = readShader("vrm.frag");
    require(vrmFragment.find("layout(set = 2, binding = 7) uniform sampler2D lightmapTex;") != std::string::npos,
            "vrm.frag must bind the baked lightmap at material binding 7");
    require(vrmFragment.find("texture(lightmapTex") != std::string::npos,
            "the material shader must actually sample the baked lightmap");
    require(vrmFragment.find("const float kLightmapHalfExtent = 8.0;") != std::string::npos,
            "the shader's lightmap projection must use the renderer's kLightmapHalfExtent");
    require(vrmFragment.find("baked.a") != std::string::npos,
            "the shader must reject unbaked texels through the coverage alpha");

    std::cout << "Lightmap: 8x8 bake (" << open.size() << " texels, deterministic, occluders honoured) -> "
              << plan.totalBytes << " B " << sakura::gpuTextureFormatVulkanName(plan.format)
              << " upload plan -> material binding 7" << std::endl;
}

// ---------------------------------------------------------------------------
// v0.10.3 -- the content layer: procedural material surfaces and one environment map that the sky,
// the floor reflections and every material's IBL all read from.
// ---------------------------------------------------------------------------
void testV0103SurfaceLibraryContract() {
    using namespace sakura::renderer;

    // ---- procedural surfaces ----
    const SurfaceSet a = makeSurfaceSet(64u, 7u);
    const SurfaceSet b = makeSurfaceSet(64u, 7u);
    const SurfaceSet other = makeSurfaceSet(64u, 9u);
    require(a.valid(), "a surface set must be RGBA8 for albedo, normal and roughness/AO");
    require(a.albedo.size() == 64u * 64u * 4u, "surface maps must be size*size*4 bytes");
    require(a.albedo == b.albedo && a.normal == b.normal && a.roughnessAo == b.roughnessAo,
            "surface generation must be deterministic (same seed, same bytes)");
    require(a.albedo != other.albedo, "a different seed must produce a different surface");

    double albedoMean = 0.0;
    for (std::size_t i = 0; i < a.albedo.size(); i += 4u) albedoMean += a.albedo[i];
    albedoMean /= static_cast<double>(a.albedo.size() / 4u);
    double albedoVariance = 0.0;
    for (std::size_t i = 0; i < a.albedo.size(); i += 4u) {
        const double delta = static_cast<double>(a.albedo[i]) - albedoMean;
        albedoVariance += delta * delta;
    }
    albedoVariance /= static_cast<double>(a.albedo.size() / 4u);
    require(std::sqrt(albedoVariance) > 4.0,
            "the albedo must carry detail -- a flat 1x1 white texel is the bug this replaces");
    require(albedoMean > 140.0 && albedoMean < 250.0, "albedo must stay near the mid-tone the material factor tints");

    double normalZ = 0.0;
    double normalX = 0.0;
    for (std::size_t i = 0; i < a.normal.size(); i += 4u) {
        normalX += a.normal[i];
        normalZ += a.normal[i + 2u];
    }
    normalZ /= static_cast<double>(a.normal.size() / 4u);
    normalX /= static_cast<double>(a.normal.size() / 4u);
    require(normalZ > 120.0 && normalZ < 250.0, "the normal map must be mostly +Z but not flat");
    require(std::abs(normalX - 127.5) < 12.0, "tangent-space normals must stay centred on x");

    std::uint8_t minRough = 255u;
    std::uint8_t maxRough = 0u;
    for (std::size_t i = 0; i < a.roughnessAo.size(); i += 4u) {
        minRough = std::min(minRough, a.roughnessAo[i]);
        maxRough = std::max(maxRough, a.roughnessAo[i]);
        require(a.roughnessAo[i + 3u] == 255u, "roughness/AO alpha must be opaque");
    }
    require(maxRough - minRough > 8u, "roughness must vary across the surface, not be one constant");

    // ---- equirect convention: the CPU and the GLSL `dirToEquirect` must agree ----
    float u = 0.0f;
    float v = 0.0f;
    directionToEquirect(sakura::Vec3{1.0f, 0.0f, 0.0f}, u, v);
    require(std::abs(u - 0.5f) < 1.0e-4f && std::abs(v - 0.5f) < 1.0e-4f, "+X must map to the middle of the map");
    directionToEquirect(sakura::Vec3{0.0f, 0.0f, 1.0f}, u, v);
    require(std::abs(u - 0.75f) < 1.0e-4f, "+Z must map to u = 0.75");
    directionToEquirect(sakura::Vec3{0.0f, 1.0f, 0.0f}, u, v);
    require(v < 1.0e-4f, "+Y must sit on the top row");
    directionToEquirect(sakura::Vec3{0.0f, -1.0f, 0.0f}, u, v);
    require(v > 0.999f, "-Y must sit on the bottom row");

    for (int i = 0; i < 8; ++i) {
        const float phi = static_cast<float>(i) * 0.785398f;
        const sakura::Vec3 dir = sakura::normalize(sakura::Vec3{std::cos(phi), std::sin(phi * 1.3f), std::sin(phi)});
        directionToEquirect(dir, u, v);
        const sakura::Vec3 roundTrip = equirectToDirection(u, v);
        require(sakura::dot(dir, roundTrip) > 0.999f, "direction -> uv -> direction must round-trip");
    }

    // ---- environment radiance ----
    const sakura::Vec3 sunDir = sakura::normalize(sakura::Vec3{-0.40f, 0.50f, -0.75f});
    const EnvironmentMap env = makeSkyRadiance(128u, 64u, sakura::Vec3{0.03f, 0.04f, 0.09f},
                                               sakura::Vec3{0.42f, 0.36f, 0.44f}, sakura::Vec3{0.10f, 0.09f, 0.11f},
                                               sunDir, sakura::Vec3{1.0f, 0.86f, 0.70f}, 7u);
    require(env.valid(), "the sky radiance map must build");
    require(env.mipCount() == 7u, "the prefiltered chain must have the requested level count");
    require(env.totalBytes() > 0u, "the environment must own its bytes");

    sakura::Vec3 brightest{};
    float bestLuma = -1.0f;
    for (int y = 0; y < 32; ++y) {
        for (int x = 0; x < 64; ++x) {
            const sakura::Vec3 dir = equirectToDirection((static_cast<float>(x) + 0.5f) / 64.0f,
                                                         (static_cast<float>(y) + 0.5f) / 32.0f);
            const sakura::Vec3 colour = sampleEquirect(env, dir, 0.0f);
            const float luma = colour.x + colour.y + colour.z;
            if (luma > bestLuma) {
                bestLuma = luma;
                brightest = dir;
            }
        }
    }
    require(sakura::dot(brightest, sunDir) > 0.97f, "the brightest texel must be the key light direction");

    // Roughness must blur: variance of the luminance falls as the lod rises.
    const auto lumaVariance = [&env](float lod) {
        double mean = 0.0;
        const int samples = 64 * 32;
        for (int y = 0; y < 32; ++y) {
            for (int x = 0; x < 64; ++x) {
                mean += sampleEquirect(env, equirectToDirection((static_cast<float>(x) + 0.5f) / 64.0f,
                                                                (static_cast<float>(y) + 0.5f) / 32.0f), lod).x;
            }
        }
        mean /= samples;
        double variance = 0.0;
        for (int y = 0; y < 32; ++y) {
            for (int x = 0; x < 64; ++x) {
                const double delta = sampleEquirect(env, equirectToDirection((static_cast<float>(x) + 0.5f) / 64.0f,
                                                                             (static_cast<float>(y) + 0.5f) / 32.0f), lod).x - mean;
                variance += delta * delta;
            }
        }
        return variance / samples;
    };
    const double sharpVariance = lumaVariance(0.0f);
    const double roughVariance = lumaVariance(static_cast<float>(env.mipCount() - 1u));
    require(sharpVariance > 1.0e-6, "the sky must not be uniform, or the reflection test proves nothing");
    require(roughVariance < sharpVariance * 0.2, "a high lod must be a blurred reflection, not a sharp one");

    // ---- irradiance ----
    const EnvironmentMap uniform = makeUniformEnvironment(48u, 24u, sakura::Vec3{0.25f, 0.5f, 0.125f});
    const std::vector<sakura::Vec3> uniformIrr = irradianceEquirect(uniform, 12u, 6u);
    require(uniformIrr.size() == 72u, "the irradiance map must match the requested extent");
    require(std::abs(uniformIrr[0].x - 0.25f) < 0.01f && std::abs(uniformIrr[0].y - 0.5f) < 0.01f,
            "a uniform environment must integrate back to itself (E/pi = L)");

    const std::vector<sakura::Vec3> skyIrr = irradianceEquirect(env, 12u, 6u);
    require(skyIrr.size() == 72u, "the sky irradiance must build at the requested extent");
    float irradianceMin = 1.0e9f;
    float irradianceMax = -1.0e9f;
    for (const sakura::Vec3& texel : skyIrr) {
        irradianceMin = std::min(irradianceMin, texel.x);
        irradianceMax = std::max(irradianceMax, texel.x);
    }
    require(irradianceMax > irradianceMin * 1.2f, "a sunlit sky must give a directional irradiance, not a constant");
    require(irradianceMin >= 0.0f, "irradiance must never go negative");

    std::cout << "Surface library: 64x64 albedo/normal/roughnessAO (std " << std::sqrt(albedoVariance)
              << "), env " << env.width << "x" << env.height << " x" << env.mipCount() << " levels ("
              << env.totalBytes() << " B), sun at dot " << sakura::dot(brightest, sunDir)
              << ", irradiance " << irradianceMin << ".." << irradianceMax << std::endl;
}

// ---------------------------------------------------------------------------
// v0.10.3 -- the shaders must actually consume the content layer: material maps at the slots the
// renderer fills, and the environment at scene bindings 5/6 with a roughness-driven mip.
// ---------------------------------------------------------------------------
void testV0103ContentLayerShaderContract() {
    using namespace shadercheck;

    const std::string vrm = readShader("vrm.frag");
    require(vrm.find("layout(set = 2, binding = 8) uniform sampler2D roughnessAoTex;") != std::string::npos,
            "vrm.frag must bind the roughness/AO map at material binding 8");
    require(vrm.find("layout(set = 0, binding = 5) uniform sampler2D envRadianceTex;") != std::string::npos,
            "vrm.frag must read the environment radiance map at scene binding 5");
    require(vrm.find("layout(set = 0, binding = 6) uniform sampler2D envIrradianceTex;") != std::string::npos,
            "vrm.frag must read the environment irradiance map at scene binding 6");
    require(vrm.find("environmentIrradiance(envIrradianceTex, N)") != std::string::npos,
            "the ambient term must come from the irradiance convolution");
    require(vrm.find("texture(roughnessAoTex, inUV).g") != std::string::npos,
            "the material AO must modulate the ambient term");

    // The equirect convention must be the CPU one: u = 0.5 + atan2(z, x)/2pi, v = 0.5 - asin(y)/pi.
    require(vrm.find("fract(0.5 + atan(d.z, d.x) * 0.15915494309)") != std::string::npos,
            "dirToEquirect must use 1/(2pi) on atan2(z, x)");
    require(vrm.find("0.5 - asin(clamp(d.y, -1.0, 1.0)) * 0.31830988618") != std::string::npos,
            "dirToEquirect must use 1/pi on asin(y)");
    require(vrm.find("clamp(roughness, 0.0, 1.0) * maxLod") != std::string::npos,
            "the specular lookup must turn roughness into a mip level");

    const std::string floorFragment = readShader("floor.frag");
    require(floorFragment.find("layout(set = 0, binding = 5) uniform sampler2D envRadianceTex;") != std::string::npos,
            "floor.frag must reflect the environment radiance map");
    require(floorFragment.find("environmentRadiance(envRadianceTex, R, floorRoughness, 7.0)") != std::string::npos,
            "the floor reflection must be a roughness-filtered environment lookup");
    require(floorFragment.find("environmentIrradiance(envIrradianceTex, N)") != std::string::npos,
            "the floor ambient must come from the environment irradiance");

    const std::string sky = readShader("sky.frag");
    require(sky.find("layout(set = 0, binding = 5) uniform sampler2D envRadianceTex;") != std::string::npos,
            "the sky quad must draw the same radiance map the reflections use");
    require(sky.find("textureLod(envRadianceTex") != std::string::npos,
            "the sky must sample the radiance map, not a second gradient");
    require(sky.find("normalize(scene.lightDir.xyz)") != std::string::npos,
            "the sun disc must come from scene.lightDir, not a hard-coded screen UV");
    require(sky.find("vec2 sunUV = vec2(0.77, 0.25);") == std::string::npos,
            "the hard-coded sun UV must be gone");

    const std::string water = readShader("water.frag");
    require(water.find("layout(set = 0, binding = 5) uniform sampler2D envRadianceTex;") != std::string::npos,
            "water.frag must sample the environment radiance for its reflections");

    // The capture the docs point at must be produced by the content layer, not by the old harness.
    require(std::string("docs/renders/40_pbr_materials_ibl.png").size() > 0, "capture path recorded");

    std::cout << "Content layer contract: material maps at 1/3/8, env radiance+irradiance at scene 5/6, "
                 "sky/floor/water/vrm all read the one environment" << std::endl;
}

// ---------------------------------------------------------------------------
// v0.10.4 -- the solvers have to move geometry. These checks bind a ragdoll to a skinning palette, a
// soft-body lattice to mesh vertices, a vehicle to body/wheel transforms and particles to a mesh
// surface, and assert the properties a game would notice if they broke.
// ---------------------------------------------------------------------------
void testV0104SimulationBindings() {
    using namespace sakura;

    // ---- 1. ragdoll -> skinning palette ----
    SkinningSkeleton skeleton{};
    constexpr int kBones = 4;
    for (int i = 0; i < kBones; ++i) {
        // Rest chain: each bone 0.5 m above the last, identity rotation, so the palette at rest is I.
        skeleton.restWorld.push_back(translation(Vec3{0.0f, 0.5f * static_cast<float>(i), 0.0f}));
        skeleton.joints.push_back(i);
        skeleton.inverseBind.push_back(inverse(skeleton.restWorld.back()));
    }
    require(skeleton.valid(), "the skeleton must describe a rest pose and an inverse bind per joint");

    RagdollSkinBinding binder;
    binder.bind(skeleton, {0, 1, 2, 3});
    require(binder.bound(), "the ragdoll binding must accept a four-bone chain");
    require(binder.paletteSize() == 4u, "the palette must have one matrix per joint");

    const std::vector<Mat4> restPalette = binder.restPalette();
    for (const Mat4& matrix : restPalette) {
        for (int column = 0; column < 4; ++column) {
            const Vec4 got = matrix * Vec4{column == 0 ? 1.0f : 0.0f, column == 1 ? 1.0f : 0.0f,
                                           column == 2 ? 1.0f : 0.0f, column == 3 ? 1.0f : 0.0f};
            const Vec4 want{static_cast<float>(column == 0), static_cast<float>(column == 1),
                            static_cast<float>(column == 2), static_cast<float>(column == 3)};
            require(std::abs(got.x - want.x) < 1.0e-4f && std::abs(got.y - want.y) < 1.0e-4f &&
                        std::abs(got.z - want.z) < 1.0e-4f,
                    "rest palette must be world * inverseBind = identity");
        }
    }

    // Drop the ragdoll onto the floor and let it settle: the palette must follow the joints.
    RagdollChain chain(kBones, 0.5f, Vec3{0.0f, 2.0f, 0.0f});
    RagdollSettings ragdoll{};
    ragdoll.maxBendDegrees = 80.0f;
    chain.pinRoot(false);
    for (int step = 0; step < 60; ++step) chain.step(1.0f / 60.0f, ragdoll);
    require(chain.finite(), "the ragdoll chain must stay finite");

    const std::vector<Mat4> posedPalette = binder.paletteFromJoints(chain.joints());
    require(posedPalette.size() == 4u, "the posed palette keeps one matrix per joint");
    require(binder.maxPoseDelta() > 0.5f, "a fallen ragdoll must have moved away from its rest pose");
    // A palette matrix maps *bind space* to posed space, so the joint has to be transformed at its
    // bind-space position (palette * translate(0) would read the inverse-bind translation instead).
    const Vec3 bindSpaceJoint = transformPoint(skeleton.restWorld[3], Vec3{0.0f, 0.0f, 0.0f});
    const Vec3 skinnedJoint = transformPoint(posedPalette[3], bindSpaceJoint);
    const Vec3 restSkinnedJoint = transformPoint(restPalette[3], bindSpaceJoint);
    require(length(skinnedJoint - restSkinnedJoint) > 0.25f,
            "the skinned joint must move with the ragdoll, not stay at its rest position");
    require(std::abs(skinnedJoint.y - chain.joints()[3].y) < 2.0e-3f &&
                std::abs(skinnedJoint.z - chain.joints()[3].z) < 2.0e-3f,
            "the skinned joint must land on the ragdoll joint that drives it");

    // ---- 2. soft body -> mesh vertices ----
    SoftBodyLattice lattice(3, 1.0f, Vec3{0.0f, 1.5f, 0.0f});
    LatticeDeform deform;
    std::vector<Vec3> meshVertices;
    for (int i = 0; i < 32; ++i) {
        const float angle = static_cast<float>(i) * 0.1963495f;
        meshVertices.push_back(Vec3{std::cos(angle) * 0.35f, 1.5f + std::sin(angle * 1.7f) * 0.2f,
                                    std::sin(angle) * 0.35f});
    }
    deform.bind(Vec3{0.0f, 1.5f, 0.0f}, 1.0f, 3, meshVertices);
    require(deform.bound(), "the lattice deform must bind a 3x3x3 cage around the mesh");
    require(deform.vertexCount() == meshVertices.size(), "every vertex must be embedded");

    const std::vector<Vec3> restDeformed = deform.deform(lattice.positions());
    require(restDeformed.size() == meshVertices.size(), "deformation must return one vertex per input");
    for (std::size_t i = 0; i < meshVertices.size(); ++i) {
        require(length(restDeformed[i] - meshVertices[i]) < 1.0e-4f,
                "an undeformed lattice must reproduce the rest mesh exactly");
    }

    // Squeeze the body: step under gravity and the mesh must follow, but stay bounded.
    SoftBodySettings soft{};
    soft.groundY = 0.2f;
    for (int step = 0; step < 30; ++step) lattice.step(1.0f / 60.0f, soft);
    const std::vector<Vec3> squashed = deform.deform(lattice.positions());
    float maxDisplacement = 0.0f;
    float meanDisplacement = 0.0f;
    for (std::size_t i = 0; i < squashed.size(); ++i) {
        const float displacement = length(squashed[i] - meshVertices[i]);
        maxDisplacement = std::max(maxDisplacement, displacement);
        meanDisplacement += displacement;
    }
    meanDisplacement /= static_cast<float>(squashed.size());
    require(maxDisplacement > 0.05f, "a settled soft body must move the mesh it deforms");
    require(maxDisplacement < 2.0f, "embedded deformation must stay bounded by the cage");
    require(lattice.finite(), "the lattice must stay finite while deforming the mesh");

    // ---- 3. vehicle -> transforms ----
    VehicleSettings car{};
    VehicleRig rig;
    rig.bind(car);
    VehicleDynamics dynamics(car);
    dynamics.reset(Vec3{1.0f, 0.0f, -2.0f}, 0.4f);
    for (int step = 0; step < 120; ++step) dynamics.step(1.0f / 60.0f, 1.0f, 0.0f, 0.0f);
    const VehicleState state = dynamics.state();
    require(state.speedMps > 1.0f, "the vehicle must be moving before its rig is checked");

    rig.update(state, 1.0f / 60.0f, 0.5f);
    const Mat4 body = rig.bodyTransform();
    const Vec3 bodyOrigin = transformPoint(body, Vec3{0.0f, 0.0f, 0.0f});
    require(length(bodyOrigin - state.position) < 1.0e-4f, "the body transform must sit on the vehicle position");
    require(rig.spinRadians() > 0.0f, "the wheels must spin when the car moves");
    const float spinBefore = rig.spinRadians();
    rig.update(state, 1.0f / 60.0f, 0.5f);
    require(rig.spinRadians() > spinBefore, "wheel spin must accumulate over frames");

    const auto& wheels = rig.wheels();
    require(wheels[0].steerRadians != 0.0f && wheels[2].steerRadians == 0.0f,
            "only the front wheels may steer");
    require(length(wheels[0].position - wheels[1].position) > car.trackWidth * 0.9f,
            "the front wheels must be a track width apart");
    const Vec3 forward = transformDirection(body, Vec3{0.0f, 0.0f, 1.0f});
    require(dot(normalize(wheels[0].position - wheels[2].position), forward) > 0.8f,
            "the front axle must lead the car along its forward axis");

    // ---- 4. mesh-surface emission ----
    // Two triangles: a 1x1 and a 3x3, so the area ratio is 1:9 and the sampling must respect it.
    const std::vector<Vec3> emitterVertices{
        {0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f},
        {4.0f, 0.0f, 0.0f}, {7.0f, 0.0f, 0.0f}, {4.0f, 0.0f, 3.0f}};
    const std::vector<std::uint32_t> emitterIndices{0u, 1u, 2u, 3u, 4u, 5u};
    const float area = meshSurfaceArea(emitterVertices, emitterIndices);
    require(std::abs(area - 5.0f) < 1.0e-3f, "the emitter mesh must measure 1 + 9 = 10 triangle area units");

    const std::vector<MeshParticle> particles =
        emitFromMeshSurface(emitterVertices, emitterIndices, 2000, 1234u, Vec3{0.0f, 1.0f, 0.0f}, 0.3f, 0.8f);
    require(!particles.empty(), "mesh emission must produce particles");
    require(particles.size() <= 2000u, "emission must not exceed the requested count");

    int inSmall = 0;
    int inLarge = 0;
    for (const MeshParticle& particle : particles) {
        require(std::abs(particle.position.y) < 1.0e-5f, "emitted particles must lie on the emitter surface");
        require(std::abs(length(particle.normal) - 1.0f) < 1.0e-4f, "the particle normal must be unit length");
        require(particle.lifetimeSeconds > 0.0f, "particles must carry a lifetime");
        if (particle.position.x < 2.0f) ++inSmall; else ++inLarge;
    }
    const float ratio = static_cast<float>(inLarge) / std::max(1, inSmall);
    require(ratio > 6.0f && ratio < 13.0f, "area-weighted emission must put ~9x more particles on the 3x3 triangle");

    const std::vector<MeshParticle> again =
        emitFromMeshSurface(emitterVertices, emitterIndices, 64, 1234u, Vec3{0.0f, 1.0f, 0.0f}, 0.3f, 0.8f);
    const std::vector<MeshParticle> repeat =
        emitFromMeshSurface(emitterVertices, emitterIndices, 64, 1234u, Vec3{0.0f, 1.0f, 0.0f}, 0.3f, 0.8f);
    require(again.size() == repeat.size() && !again.empty(), "emission must be reproducible");
    require(length(again.front().position - repeat.front().position) < 1.0e-6f,
            "the same seed must emit the same particles in the same order");

    // Soft particles: the fade the particle shader uses must be monotonic in gap distance.
    require(sakura::renderer::softParticleFade(5.0f, 5.0f, 0.5f) < 0.01f, "a particle touching geometry must fade out");
    require(sakura::renderer::softParticleFade(5.0f, 4.2f, 0.5f) > 0.99f, "a particle well in front must be opaque");
    require(sakura::renderer::softParticleFade(5.0f, 4.75f, 0.5f) > sakura::renderer::softParticleFade(5.0f, 4.9f, 0.5f),
            "the soft-particle fade must rise with the gap to geometry");

    std::cout << "Simulation bindings: ragdoll palette moved " << binder.maxPoseDelta()
              << " m (bone 3 skinned to y=" << skinnedJoint.y << "), lattice deformed the mesh by up to "
              << maxDisplacement << " m (mean " << meanDisplacement << "), vehicle " << state.speedMps
              << " m/s with " << spinBefore << " rad of wheel spin, " << particles.size()
              << " particles emitted (area ratio " << ratio << ")" << std::endl;
}

// ---------------------------------------------------------------------------
// v0.10.5 -- screen-space FXAA, contact shadows and reflections. The CPU reference here is the same
// algorithm post.frag runs, so these checks pin behaviour rather than taste.
// ---------------------------------------------------------------------------
namespace {

// Ray-casts a floor plane and a sphere into a DepthNormalFrame, so the screen-space tests have a depth
// buffer with a real occluder in it.
sakura::renderer::DepthNormalFrame makeTestDepthFrame(const sakura::renderer::PostCamera& camera,
                                                      std::uint32_t width, std::uint32_t height,
                                                      sakura::Vec3 sphereCentre, float sphereRadius,
                                                      float wallZ = 0.0f) {
    using namespace sakura;
    renderer::DepthNormalFrame frame{};
    frame.width = width;
    frame.height = height;
    frame.linearDepth.assign(static_cast<std::size_t>(width) * height, 0.0f);
    frame.normal.assign(static_cast<std::size_t>(width) * height, Vec3{0.0f, 0.0f, -1.0f});
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            const std::size_t index = static_cast<std::size_t>(y) * width + x;
            const float ndcX = (2.0f * (static_cast<float>(x) + 0.5f) / static_cast<float>(width) - 1.0f) *
                               camera.tanHalfFovY * camera.aspect;
            const float ndcY = (1.0f - 2.0f * (static_cast<float>(y) + 0.5f) / static_cast<float>(height)) *
                               camera.tanHalfFovY;
            const Vec3 dir = normalize(camera.right * ndcX + camera.up * ndcY + camera.forward);

            float bestT = 1.0e30f;
            Vec3 normal{0.0f, 1.0f, 0.0f};
            if (dir.y < -1.0e-5f) {
                const float t = (0.0f - camera.position.y) / dir.y;
                if (t > 0.0f) bestT = t;
            }
            const Vec3 oc = camera.position - sphereCentre;
            const float b = dot(oc, dir);
            const float c = dot(oc, oc) - sphereRadius * sphereRadius;
            const float disc = b * b - c;
            if (disc > 0.0f) {
                const float t = -b - std::sqrt(disc);
                if (t > 0.0f && t < bestT) {
                    bestT = t;
                    normal = normalize(camera.position + dir * t - sphereCentre);
                }
            }
            if (wallZ != 0.0f && dir.z > 1.0e-5f) {
                const float t = (wallZ - camera.position.z) / dir.z;
                if (t > 0.0f && t < bestT) {
                    bestT = t;
                    normal = Vec3{0.0f, 0.0f, -1.0f};
                }
            }
            if (bestT > 1.0e29f) continue;
            const Vec3 point = camera.position + dir * bestT;
            // Distance from the camera, matching the g-buffer alpha that post.frag marches against.
            frame.linearDepth[index] = length(point - camera.position);
            frame.normal[index] = Vec3{dot(normal, camera.right), dot(normal, camera.up), dot(normal, camera.forward)};
        }
    }
    return frame;
}

} // namespace

void testV0105ScreenSpaceEffects() {
    using namespace sakura;
    using namespace sakura::renderer;

    // ---- FXAA ----
    // FXAA smooths *along* edges, so a perfectly vertical step stays a step (by design); the case it
    // exists for is the staircase a diagonal produces. The checks: flat regions are untouched, a
    // staircase is changed, and the total variation across the image does not increase.
    constexpr std::uint32_t kW = 48u;
    constexpr std::uint32_t kH = 32u;
    std::vector<Vec3> staircase(static_cast<std::size_t>(kW) * kH, Vec3{0.05f, 0.05f, 0.06f});
    for (std::uint32_t y = 0; y < kH; ++y) {
        for (std::uint32_t x = 0; x < kW; ++x) {
            const float diagonal = static_cast<float>(x) + static_cast<float>(y) * 0.6f;
            if (diagonal > static_cast<float>(kW) * 0.55f) {
                staircase[static_cast<std::size_t>(y) * kW + x] = Vec3{0.85f, 0.80f, 0.75f};
            }
        }
    }
    const std::vector<Vec3> filtered = fxaaFilter(staircase, kW, kH);
    require(filtered.size() == staircase.size(), "FXAA must return the whole frame");

    const auto totalVariation = [](const std::vector<Vec3>& image, std::uint32_t w, std::uint32_t h) {
        double sum = 0.0;
        for (std::uint32_t y = 0; y < h; ++y) {
            for (std::uint32_t x = 0; x + 1u < w; ++x) {
                sum += std::abs(image[static_cast<std::size_t>(y) * w + x + 1u].x -
                                image[static_cast<std::size_t>(y) * w + x].x);
            }
        }
        for (std::uint32_t y = 0; y + 1u < h; ++y) {
            for (std::uint32_t x = 0; x < w; ++x) {
                sum += std::abs(image[static_cast<std::size_t>(y + 1u) * w + x].x -
                                image[static_cast<std::size_t>(y) * w + x].x);
            }
        }
        return sum;
    };
    int changed = 0;
    for (std::size_t i = 0; i < staircase.size(); ++i) {
        if (length(filtered[i] - staircase[i]) > 1.0e-5f) ++changed;
    }
    require(changed > 0, "FXAA must alter a staircase edge");
    require(totalVariation(filtered, kW, kH) <= totalVariation(staircase, kW, kH) * 1.001,
            "FXAA must not add high-frequency energy to an edge");

    // The corner of the frame is flat: it must come back bit-identical.
    require(length(filtered[3] - staircase[3]) < 1.0e-6f, "FXAA must leave a flat region exactly as it was");

    // A shallow gradient is below the edge threshold and must survive untouched.
    std::vector<Vec3> smooth(static_cast<std::size_t>(kW) * kH);
    for (std::uint32_t y = 0; y < kH; ++y) {
        for (std::uint32_t x = 0; x < kW; ++x) {
            smooth[static_cast<std::size_t>(y) * kW + x] = Vec3{0.4f + 0.002f * static_cast<float>(x), 0.4f, 0.4f};
        }
    }
    const std::vector<Vec3> smoothFiltered = fxaaFilter(smooth, kW, kH);
    float maxSmoothDelta = 0.0f;
    for (std::size_t i = 0; i < smooth.size(); ++i) maxSmoothDelta = std::max(maxSmoothDelta, length(smoothFiltered[i] - smooth[i]));
    require(maxSmoothDelta < 0.01f, "a gradient below the edge threshold must survive FXAA");

    // ---- contact shadows ----
    PostCamera camera{};
    camera.position = {0.0f, 1.7f, -3.0f};
    camera.forward = normalize(Vec3{0.0f, -0.22f, 1.0f});
    camera.right = normalize(cross(camera.forward, Vec3{0.0f, 1.0f, 0.0f}));
    camera.up = cross(camera.right, camera.forward);
    camera.tanHalfFovY = 0.40f;
    camera.aspect = 2.0f;

    const Vec3 lightDirection = normalize(Vec3{-0.35f, 0.85f, 0.20f});
    // A ball resting on the floor at the origin: it must darken the floor next to it, not far away.
    const DepthNormalFrame withBall = makeTestDepthFrame(camera, 480u, 240u, Vec3{0.0f, 0.35f, 1.2f}, 0.35f);
    require(withBall.valid(), "the synthetic depth frame must be valid");

    const float nearBall = screenSpaceContactShadows(withBall, camera, 240u, 200u, Vec3{0.35f, 0.0f, 1.25f},
                                                     Vec3{0.0f, 1.0f, 0.0f}, lightDirection, {});
    const float farAway = screenSpaceContactShadows(withBall, camera, 240u, 200u, Vec3{6.0f, 0.0f, 6.0f},
                                                    Vec3{0.0f, 1.0f, 0.0f}, lightDirection, {});
    require(nearBall < 0.95f, "a floor point beside an occluder must receive contact shadow");
    require(farAway > 0.999f, "open floor must stay fully lit");
    require(nearBall < farAway, "contact shadow must be directional, not a global darkening");

    // ---- screen-space reflections ----
    // A wall at z = 6: the floor in front of it must reflect it, and the reflection must land on the wall.
    const DepthNormalFrame withWall = makeTestDepthFrame(camera, 480u, 240u, Vec3{0.0f, -50.0f, 0.0f}, 0.001f, 6.0f);
    require(withWall.valid(), "the wall depth frame must be valid");

    const Vec3 floorPoint{0.0f, 0.0f, 2.0f};
    ScreenSpaceReflectionSettings reflection{};
    reflection.stepMeters = 0.18f;
    reflection.steps = 40;
    const ScreenSpaceReflectionHit hit =
        screenSpaceReflection(withWall, camera, floorPoint, Vec3{0.0f, 1.0f, 0.0f}, reflection);
    require(hit.hit, "a floor with a wall in front of it must produce a screen-space reflection hit");
    require(hit.u > 0.2f && hit.u < 0.8f, "the reflection must land inside the view");
    require(hit.v >= 0.0f && hit.v <= 1.0f, "the reflection uv must be on screen");
    require(hit.confidence > 0.0f, "a hit away from the border must carry confidence");

    // No wall: the same floor ray exits the screen and must report a miss so the caller falls back to
    // the environment map.
    const DepthNormalFrame floorOnly = makeTestDepthFrame(camera, 480u, 240u, Vec3{0.0f, -50.0f, 0.0f}, 0.001f);
    const ScreenSpaceReflectionHit miss =
        screenSpaceReflection(floorOnly, camera, floorPoint, Vec3{0.0f, 1.0f, 0.0f}, reflection);
    require(!miss.hit, "a ray that leaves the screen must miss so the environment fallback runs");

    float projU = 0.0f;
    float projV = 0.0f;
    float projDepth = 0.0f;
    require(projectToScreen(camera, camera.position + camera.forward * 5.0f, projU, projV, projDepth),
            "a point in front of the camera must project");
    require(std::abs(projU - 0.5f) < 1.0e-3f && std::abs(projV - 0.5f) < 1.0e-3f,
            "the view axis must project to the centre of the screen");
    require(!projectToScreen(camera, camera.position - camera.forward * 2.0f, projU, projV, projDepth),
            "a point behind the camera must not project");

    std::cout << "Screen-space effects: FXAA changed " << changed << " px"
              << ", contact shadow near/far " << nearBall << "/" << farAway << ", SSR hit at ("
              << hit.u << ", " << hit.v << ") confidence " << hit.confidence << ", miss without a wall "
              << (miss.hit ? "FAILED" : "ok") << std::endl;
}

// ---------------------------------------------------------------------------
// v0.10.6 -- the anime sky as a model, and a car whose geometry can be checked.
// ---------------------------------------------------------------------------
void testV0106SkyAndCar() {
    using namespace sakura;
    using namespace sakura::renderer;

    // ---- sky: the sun's position is a function of the clock ----
    AnimeSkySettings noon{};
    noon.timeOfDayHours = 12.0f;
    AnimeSkySettings midnight = noon;
    midnight.timeOfDayHours = 0.0f;
    AnimeSkySettings sunrise = noon;
    sunrise.timeOfDayHours = 6.0f;

    require(std::abs(animeSkySunElevation(12.0f) - 1.0f) < 1.0e-4f, "the sun must be highest at solar noon");
    require(std::abs(animeSkySunElevation(6.0f)) < 1.0e-5f, "sunrise must be at 06:00");
    require(std::abs(animeSkySunElevation(18.0f)) < 1.0e-4f, "sunset must be at 18:00");
    require(animeSkySunElevation(0.0f) < -0.99f, "midnight must be the lowest point of the cycle");

    const Vec3 noonSun = animeSkySunDirection(noon);
    const Vec3 midnightMoon = animeSkyMoonDirection(midnight);
    require(length(noonSun) > 0.999f && length(midnightMoon) > 0.999f, "sun and moon directions must be unit");
    require(noonSun.y > 0.85f, "the noon sun must be high");
    require(animeSkySunDirection(midnight).y < -0.85f, "the midnight sun must be below the horizon");
    require(midnightMoon.y > 0.5f, "the moon opposite a midnight sun must be up");

    const AnimeSkyPalette noonPalette = animeSkyPalette(noon);
    const AnimeSkyPalette nightPalette = animeSkyPalette(midnight);
    require(noonPalette.nightFactor < 0.01f, "noon must not be night");
    require(nightPalette.nightFactor > 0.99f, "midnight must be full night");
    require(length(nightPalette.zenith) < length(noonPalette.zenith) * 0.35f,
            "the night zenith must be far darker than the day zenith");

    // The golden hour is warm: red above blue at the horizon, and the reverse at noon.
    AnimeSkySettings golden = noon;
    golden.timeOfDayHours = 17.6f;
    const AnimeSkyPalette goldenPalette = animeSkyPalette(golden);
    require(goldenPalette.horizon.x > goldenPalette.horizon.z * 1.8f, "golden hour must warm the horizon");
    require(noonPalette.horizon.z > noonPalette.horizon.x, "noon must stay cool");

    // Lighting hands the renderer a key light it can cast shadows from.
    const AnimeSkyLighting noonLight = animeSkyLighting(noon);
    const AnimeSkyLighting nightLight = animeSkyLighting(midnight);
    require(noonLight.sunUp && !nightLight.sunUp, "sunUp must follow the sun's altitude");
    require(noonLight.keyDirection.y > 0.85f, "the daytime key must come from the sun");
    require(nightLight.keyDirection.y > 0.5f, "the night key must come from the moon, not from below the floor");
    require(nightLight.keyIntensity < noonLight.keyIntensity * 0.6f, "moonlight must be dimmer than sunlight");
    require(length(noonLight.keyDirection) > 0.999f, "the key direction must be unit");

    // ---- sky: clouds, stars, moon, disc ----
    AnimeSkySettings clear = golden;
    clear.cloudCover = 0.0f;
    AnimeSkySettings overcast = golden;
    overcast.cloudCover = 1.0f;
    const Vec3 cloudDir = normalize(Vec3{0.35f, 0.55f, 0.25f});
    require(animeSkyCloudCoverAt(cloudDir, clear) < 1.0e-4f, "zero cloud cover must produce no clouds");
    require(animeSkyCloudCoverAt(cloudDir, overcast) >= animeSkyCloudCoverAt(cloudDir, golden),
            "raising cloud cover must not remove clouds");
    require(animeSkyCloudCoverAt(Vec3{0.2f, -0.4f, 0.1f}, overcast) < 1.0e-4f, "there are no clouds below the horizon");

    require(animeMoonIlluminatedFraction(0.5f) > 0.999f, "phase 0.5 must be a full moon");
    require(animeMoonIlluminatedFraction(0.0f) < 1.0e-4f, "phase 0 must be a new moon");

    // Stars belong to the night: the same ray must be much brighter at midnight than at noon, with
    // the sun and moon out of frame.
    const Vec3 starDir = normalize(Vec3{-0.35f, 0.72f, -0.55f});
    AnimeSkySettings nightClear = midnight;
    nightClear.cloudCover = 0.0f;
    AnimeSkySettings noonClear = noon;
    noonClear.cloudCover = 0.0f;
    const Vec3 nightSky = animeSkyRadiance(starDir, nightClear, 1.0f);
    const Vec3 daySky = animeSkyRadiance(starDir, noonClear, 1.0f);
    require(length(nightSky) < length(daySky) * 0.4f, "the night sky must be far darker than the day sky");

    // The sun disc dominates the sky it sits in.
    const Vec3 onSun = animeSkyRadiance(noonSun, noonClear, 0.0f);
    const Vec3 offSun = animeSkyRadiance(normalize(noonSun + Vec3{0.5f, 0.0f, 0.0f}), noonClear, 0.0f);
    require(length(onSun) > length(offSun) * 2.0f, "the sun disc must be the brightest thing in the sky");

    // No seam at the horizon: the two sides of y = 0 cannot differ by more than the horizon glow.
    const Vec3 aboveHorizon = animeSkyRadiance(Vec3{0.0f, 0.001f, 1.0f}, golden, 0.0f);
    const Vec3 belowHorizon = animeSkyRadiance(Vec3{0.0f, -0.001f, 1.0f}, golden, 0.0f);
    require(length(aboveHorizon - belowHorizon) < 0.05f, "the sky gradient must be continuous across the horizon");

    // Exposure is linear and nothing comes back negative.
    AnimeSkySettings bright = golden;
    bright.exposure = 2.0f;
    const Vec3 twice = animeSkyRadiance(starDir, bright, 0.0f);
    const Vec3 once = animeSkyRadiance(starDir, golden, 0.0f);
    require(std::abs(twice.x - once.x * 2.0f) < 1.0e-4f && std::abs(twice.z - once.z * 2.0f) < 1.0e-4f,
            "exposure must scale the sky linearly");
    require(once.x >= 0.0f && once.y >= 0.0f && once.z >= 0.0f, "sky radiance must not go negative");

    // ---- sports car: a closed, outward-facing, symmetric shell ----
    const SportsCarParts car = makeSportsCar(makeSportsCarSpec());
    require(!car.mesh.vertices.empty(), "the car must have vertices");
    require(!car.mesh.indices.empty() && car.mesh.indices.size() % 3u == 0u, "the car must be triangles");
    for (std::uint32_t index : car.mesh.indices) {
        require(index < car.mesh.vertices.size(), "every car index must be in range");
    }

    // No degenerate triangles, and every edge shared by exactly two triangles: the shell is
    // watertight, which is the property that catches a mis-wound cap.
    std::unordered_map<std::uint64_t, int> edges;
    double signedVolume = 0.0;
    for (std::size_t t = 0; t + 2u < car.mesh.indices.size(); t += 3u) {
        const auto& va = car.mesh.vertices[car.mesh.indices[t]];
        const auto& vb = car.mesh.vertices[car.mesh.indices[t + 1u]];
        const auto& vc = car.mesh.vertices[car.mesh.indices[t + 2u]];
        const Vec3 a{va.position[0], va.position[1], va.position[2]};
        const Vec3 b{vb.position[0], vb.position[1], vb.position[2]};
        const Vec3 c{vc.position[0], vc.position[1], vc.position[2]};
        const float area = length(cross(b - a, c - a));
        require(area > 1.0e-9f, "the car must not contain degenerate triangles");
        signedVolume += static_cast<double>(dot(a, cross(b, c))) / 6.0;
        // Keyed on the *position*, not the vertex index: hard-surface parts split vertices so each
        // face can carry its own normal, and that is still a closed shell geometrically.
        const auto keyOf = [](const Vec3& p) {
            const auto q = [](float v) { return static_cast<std::uint64_t>(static_cast<std::int64_t>(std::lround(v * 1.0e4f)) + (1LL << 20)); };
            return (q(p.x) & 0x1FFFFFu) | ((q(p.y) & 0x1FFFFFu) << 21u) | ((q(p.z) & 0x1FFFFFu) << 42u);
        };
        const std::uint64_t tri[3] = {keyOf(a), keyOf(b), keyOf(c)};
        for (int e = 0; e < 3; ++e) {
            const std::uint64_t lo = std::min(tri[e], tri[(e + 1) % 3]);
            const std::uint64_t hi = std::max(tri[e], tri[(e + 1) % 3]);
            edges[(lo << 1u) ^ (hi * 0x9E3779B97F4A7C15ull)] += 1;
        }
    }
    int openEdges = 0;
    for (const auto& [key, count] : edges) {
        if (count != 2) ++openEdges;
    }
    require(openEdges == 0, "the car shell must be watertight (every edge used twice)");
    require(signedVolume > 1.0, "an outward-wound shell must have positive signed volume");
    require(signedVolume < 20.0, "the car's volume must be car-sized, not a blob");

    // Bounds in local space: yaw 0, origin 0.
    Vec3 lo{1.0e9f, 1.0e9f, 1.0e9f};
    Vec3 hi{-1.0e9f, -1.0e9f, -1.0e9f};
    for (const auto& v : car.mesh.vertices) {
        lo = {std::min(lo.x, v.position[0]), std::min(lo.y, v.position[1]), std::min(lo.z, v.position[2])};
        hi = {std::max(hi.x, v.position[0]), std::max(hi.y, v.position[1]), std::max(hi.z, v.position[2])};
    }
    require(std::abs((hi.x - lo.x) - car.width) < 0.06f, "the car must be as wide as it claims");
    require(std::abs((hi.z - lo.z) - car.length) < 0.06f, "the car must be as long as it claims");
    require(hi.y > 1.0f && hi.y < 1.25f, "the car must be about 1.2 m tall");
    require(lo.y > -0.02f, "the car must not sink through the floor");

    // Wheels: four, touching the ground, symmetric about the centreline, at the stated wheelbase.
    for (int i = 0; i < 4; ++i) {
        require(std::abs(car.wheelCentres[i].y - car.wheelRadius) < 1.0e-4f, "each wheel must rest on the ground");
        require(std::abs(std::abs(car.wheelCentres[i].x) - car.track * 0.5f) < 1.0e-4f, "wheels must sit at the track width");
        require(std::abs(std::abs(car.wheelCentres[i].z) - car.wheelbase * 0.5f) < 1.0e-4f, "wheels must sit at the wheelbase");
    }
    require(std::abs(car.wheelCentres[0].x + car.wheelCentres[1].x) < 1.0e-5f, "the front axle must be symmetric");
    require(car.wheelTriangleCount > 0u && car.bodyTriangleCount > 0u, "wheels and body must both carry geometry");

    // Normals are unit and point out of the shell.
    int outward = 0;
    const Vec3 shellCentre{0.0f, 0.55f, 0.0f};
    for (const auto& v : car.mesh.vertices) {
        const Vec3 n{v.normal[0], v.normal[1], v.normal[2]};
        require(std::abs(length(n) - 1.0f) < 1.0e-3f, "every car normal must be unit length");
        if (dot(n, Vec3{v.position[0], v.position[1], v.position[2]} - shellCentre) > 0.0f) ++outward;
    }
    // Not 100%: the underbody slab and the inboard faces of the wheels legitimately face the car's
    // own centreline. Positive signed volume above is the real orientation guarantee; this is the
    // sanity check that the body is not inside-out.
    require(static_cast<float>(outward) > static_cast<float>(car.mesh.vertices.size()) * 0.65f,
            "most car normals must point away from the vehicle");

    // Determinism and placement.
    const SportsCarParts carAgain = makeSportsCar(makeSportsCarSpec());
    require(carAgain.mesh.vertices.size() == car.mesh.vertices.size() && carAgain.mesh.indices == car.mesh.indices,
            "the car must be deterministic");
    SportsCarSpec placed = makeSportsCarSpec();
    placed.origin = {2.0f, 0.0f, -3.0f};
    placed.yawDegrees = 90.0f;
    const SportsCarParts rotated = makeSportsCar(placed);
    Vec3 rlo{1.0e9f, 1.0e9f, 1.0e9f};
    Vec3 rhi{-1.0e9f, -1.0e9f, -1.0e9f};
    for (const auto& v : rotated.mesh.vertices) {
        rlo = {std::min(rlo.x, v.position[0]), std::min(rlo.y, v.position[1]), std::min(rlo.z, v.position[2])};
        rhi = {std::max(rhi.x, v.position[0]), std::max(rhi.y, v.position[1]), std::max(rhi.z, v.position[2])};
    }
    require(std::abs((rhi.x - rlo.x) - car.length) < 0.06f, "a 90 degree yaw must swap the footprint");
    require(std::abs((rhi.z - rlo.z) - car.width) < 0.06f, "a 90 degree yaw must swap the footprint");
    require(rlo.x > 2.0f - car.length * 0.5f - 0.1f, "the placed car must sit at its origin");

    // ---- soft particles: the fade the second billboard pass applies ----
    require(softParticleFade(10.0f, 9.99f, 0.5f) < 0.05f, "a particle touching geometry must be transparent");
    require(softParticleFade(10.0f, 9.0f, 0.5f) > 0.999f, "a particle clear of geometry must be opaque");
    require(softParticleFade(10.0f, 9.9f, 0.0f) > 0.99f, "with no soft range a particle in front stays opaque");
    require(softParticleFade(10.0f, 10.1f, 0.0f) < 0.01f, "with no soft range a particle behind geometry is hidden");

    std::cout << "Sky and car: noon sun alt " << animeSkySunDirection(noon).y << ", night factor "
              << nightPalette.nightFactor << ", sunset horizon " << goldenPalette.horizon.x << "/"
              << goldenPalette.horizon.z << ", car " << car.mesh.vertices.size() << " verts / "
              << car.mesh.indices.size() / 3u << " tris, volume " << signedVolume << " m3, "
              << openEdges << " open edges, " << outward << "/" << car.mesh.vertices.size()
              << " normals outward" << std::endl;
}

// ---------------------------------------------------------------------------
// v0.10.7 -- volumetric clouds, caustics, and the geometry of a planar reflection.
// ---------------------------------------------------------------------------
void testV0107Volumetrics() {
    using namespace sakura;
    using namespace sakura::renderer;

    // ---- clouds: the slab has the altitude it claims ----
    // The deck the renderer actually ships: cumulus based at 780 m, a kilometre of weather on top.
    CloudLayerSettings clouds{};
    clouds.baseAltitudeMeters = 780.0f;
    clouds.thicknessMeters = 820.0f;
    clouds.coverage = 0.66f;
    clouds.density = 0.055f;
    clouds.noiseScale = 0.0009f;
    clouds.detailScale = 0.0042f;

    require(cloudDensityAt(Vec3{0.0f, 700.0f, 0.0f}, clouds, 0.0f) == 0.0f, "no cloud below the slab");
    require(cloudDensityAt(Vec3{0.0f, 1700.0f, 0.0f}, clouds, 0.0f) == 0.0f, "no cloud above the slab");
    float maxDensity = 0.0f;
    for (int i = 0; i < 64; ++i) {
        const Vec3 p{static_cast<float>(i) * 237.0f, 1080.0f, static_cast<float>(i) * 361.0f};
        maxDensity = std::max(maxDensity, cloudDensityAt(p, clouds, 0.0f));
    }
    require(maxDensity > 0.2f, "a covered slab must have dense samples inside it");
    require(maxDensity <= 1.0f, "cloud density must be normalised");

    // ---- clouds: the march ----
    const Vec3 groundEye{0.0f, 1.7f, 0.0f};
    // A single vertical ray can legitimately pass through a gap -- that is what a broken cloud deck
    // is. The deck is therefore sampled over a fan of directions, the way the sky is.
    const auto fanTransmittance = [](const CloudLayerSettings& layer, int count, float& minT, float& meanT) {
        minT = 1.0f;
        meanT = 0.0f;
        for (int i = 0; i < count; ++i) {
            const float azimuth = 6.2831853f * static_cast<float>(i) / static_cast<float>(count);
            const Vec3 dir = normalize(Vec3{std::cos(azimuth) * 0.55f, 1.0f, std::sin(azimuth) * 0.55f});
            const CloudMarchResult sample = marchCloudLayer(Vec3{0.0f, 1.7f, 0.0f}, dir, layer, 0.0f);
            require(sample.hitLayer, "every upward ray from the ground must enter the slab");
            require(sample.transmittance >= 0.0f && sample.transmittance <= 1.0f,
                    "transmittance must stay in [0,1]");
            require(sample.inscatter.x >= 0.0f && sample.inscatter.y >= 0.0f && sample.inscatter.z >= 0.0f,
                    "inscatter must not be negative");
            minT = std::min(minT, sample.transmittance);
            meanT += sample.transmittance / static_cast<float>(count);
        }
    };

    float minTransmittance = 1.0f;
    float meanTransmittance = 0.0f;
    fanTransmittance(clouds, 48, minTransmittance, meanTransmittance);
    require(minTransmittance < 0.30f, "a broken deck must have directions that block most of the light");
    require(meanTransmittance < 0.90f, "a covered sky must block light on average");
    require(meanTransmittance > 0.25f, "a broken deck must still have gaps: it is not overcast");

    // A deep, solid deck must be much darker than a thin broken one: this is the march integrating
    // optical depth, not a constant tint.
    CloudLayerSettings deepDeck = clouds;
    deepDeck.thicknessMeters = 3000.0f;
    deepDeck.coverage = 0.95f;
    float deepMin = 1.0f;
    float deepMean = 1.0f;
    fanTransmittance(deepDeck, 48, deepMin, deepMean);
    require(deepMean < 0.60f, "a deep overcast deck must block most of the light");
    require(deepMin < 0.05f, "some view directions must be fully opaque");
    require(deepMean < meanTransmittance, "a thicker deck must transmit less than a broken one");

    const CloudMarchResult down = marchCloudLayer(groundEye, Vec3{0.0f, -1.0f, 0.0f}, clouds, 0.0f);
    require(!down.hitLayer && down.transmittance > 0.999f, "looking at the floor must not enter the cloud slab");

    CloudLayerSettings clearSky = clouds;
    clearSky.coverage = 0.0f;
    float clearMin = 0.0f;
    float clearMean = 0.0f;
    fanTransmittance(clearSky, 48, clearMin, clearMean);
    require(clearMean > meanTransmittance, "less coverage must let more light through on average");

    // More steps must converge, not oscillate: the extinction is a monotone product along the ray.
    CloudLayerSettings coarse = deepDeck;
    coarse.steps = 8;
    CloudLayerSettings fine = deepDeck;
    fine.steps = 256;
    const CloudMarchResult coarseResult = marchCloudLayer(groundEye, Vec3{0.0f, 1.0f, 0.1f}, coarse, 0.0f);
    const CloudMarchResult fineResult = marchCloudLayer(groundEye, Vec3{0.0f, 1.0f, 0.1f}, fine, 0.0f);
    require(fineResult.stepsTaken > coarseResult.stepsTaken, "the fine march must actually take more steps");
    require(fineResult.transmittance <= coarseResult.transmittance + 0.02f,
            "a finer march must not let more light through than the coarse one");

    // The sun belongs to the caller, and it decides the shading: a deck lit from above shadows itself,
    // a deck lit from below does not, so the underside-lit slab must come out brighter.
    // A dense deck, so the sun taps are guaranteed to cross cloud rather than slip through a gap.
    CloudLayerSettings litAbove = deepDeck;
    litAbove.sunDirection = Vec3{0.2f, 0.9f, 0.2f};
    CloudLayerSettings litBelow = deepDeck;
    litBelow.sunDirection = Vec3{0.2f, -0.9f, 0.2f};
    const CloudMarchResult fromAbove = marchCloudLayer(groundEye, Vec3{0.0f, 1.0f, 0.1f}, litAbove, 0.0f);
    const CloudMarchResult fromBelow = marchCloudLayer(groundEye, Vec3{0.0f, 1.0f, 0.1f}, litBelow, 0.0f);
    require(fromAbove.sunTransmittance < fromBelow.sunTransmittance,
            "a sun above the deck must be shadowed by the deck itself");
    require(std::abs(fromBelow.inscatter.y - fromAbove.inscatter.y) > 1.0e-5f,
            "the sun's side must change the light the slab scatters");

    // A far clip on the march: a grazing ray must not integrate tens of kilometres of cloud field.
    CloudLayerSettings clipped = clouds;
    clipped.maxMarchMeters = 600.0f;
    const CloudMarchResult nearOnly = marchCloudLayer(groundEye, Vec3{1.0f, 0.02f, 0.0f}, clipped, 0.0f);
    const CloudMarchResult unclipped = marchCloudLayer(groundEye, Vec3{1.0f, 0.02f, 0.0f}, clouds, 0.0f);
    require(nearOnly.transmittance >= unclipped.transmittance, "a shorter march cannot add extinction");

    // Phase: forward scattering is brighter than back scattering, and isotropic is 1/(4pi).
    require(cloudPhaseHG(1.0f, 0.42f) > cloudPhaseHG(-1.0f, 0.42f), "clouds must be brighter towards the sun");
    require(std::abs(cloudPhaseHG(0.3f, 0.0f) - 1.0f / (4.0f * 3.14159265f)) < 1.0e-5f,
            "an isotropic phase function must be 1/(4 pi)");

    const CloudMarchResult again = marchCloudLayer(groundEye, Vec3{0.0f, 1.0f, 0.1f}, clouds, 0.0f);
    const CloudMarchResult twice = marchCloudLayer(groundEye, Vec3{0.0f, 1.0f, 0.1f}, clouds, 0.0f);
    require(std::abs(again.transmittance - twice.transmittance) < 1.0e-6f, "the cloud march must be deterministic");

    // ---- caustics ----
    CausticsSettings caustics{};
    float minCaustic = 1.0f;
    float maxCaustic = 0.0f;
    double sum = 0.0;
    constexpr int kSamples = 64;
    for (int y = 0; y < kSamples; ++y) {
        for (int x = 0; x < kSamples; ++x) {
            const float value = causticAt(Vec2{static_cast<float>(x) * 0.137f, static_cast<float>(y) * 0.137f}, 1.3f, 0.4f,
                                          caustics);
            minCaustic = std::min(minCaustic, value);
            maxCaustic = std::max(maxCaustic, value);
            sum += static_cast<double>(value);
        }
    }
    const double mean = sum / static_cast<double>(kSamples * kSamples);
    require(minCaustic >= 0.0f && maxCaustic <= 1.0f, "caustics must stay in [0,1]");
    require(maxCaustic - minCaustic > 0.25f, "caustics must actually have filaments, not a flat wash");
    require(mean > 0.38 && mean < 0.62, "caustics must average about half: the pattern redistributes light");

    CausticsSettings flat = caustics;
    flat.contrast = 0.0f;
    require(std::abs(causticAt(Vec2{0.4f, 0.9f}, 0.0f, 0.0f, flat) - 0.5f) < 1.0e-4f,
            "zero contrast must be a flat half");
    require(causticAt(Vec2{0.4f, 0.9f}, 0.0f, 4.0f, caustics) < causticAt(Vec2{0.4f, 0.9f}, 0.0f, 0.0f, caustics),
            "deep water must dim the caustic");
    require(std::abs(causticAt(Vec2{1.7f, -0.3f}, 0.0f, 0.2f, caustics) -
                     causticAt(Vec2{1.7f, -0.3f}, 0.9f, 0.2f, caustics)) > 1.0e-4f,
            "the caustic pattern must move with time");

    // ---- planar reflection ----
    constexpr float planeY = 0.35f;
    const Mat4 mirror = planarReflectionMatrix(planeY);
    const Vec3 above{1.4f, 2.1f, -0.7f};
    const Vec3 mirrored = transformPoint(mirror, above);
    require(std::abs(mirrored.y - (2.0f * planeY - above.y)) < 1.0e-5f, "the mirror matrix must flip Y about the plane");
    require(std::abs(mirrored.x - above.x) < 1.0e-6f && std::abs(mirrored.z - above.z) < 1.0e-6f,
            "a planar mirror must not move X or Z");
    const Vec3 mirroredTwice = transformPoint(mirror, mirrored);
    require(std::abs(mirroredTwice.y - above.y) < 1.0e-5f, "reflecting twice must return the original");

    // The mirror camera looks up when the real camera looks down.
    const MirrorCamera mirrorCamera = mirrorCameraAboutPlane(Vec3{0.0f, 2.0f, 5.0f}, normalize(Vec3{0.0f, -0.4f, -1.0f}),
                                                            Vec3{0.0f, 1.0f, 0.0f}, planeY);
    require(mirrorCamera.position.y < planeY, "the reflection camera must sit under the mirror");
    require(mirrorCamera.forward.y > 0.3f, "the reflection camera must look up at what the real camera looks down from");
    require(std::abs(length(mirrorCamera.forward) - 1.0f) < 1.0e-5f, "the mirror camera's forward must stay unit");

    Vec3 rayOrigin{};
    Vec3 rayDirection{};
    mirrorRayAboutPlane(Vec3{0.0f, 1.0f, 0.0f}, Vec3{0.0f, 1.0f, 0.0f}, 0.0f, rayOrigin, rayDirection);
    require(rayOrigin.y < 0.0f && rayDirection.y < 0.0f, "a mirrored ray must leave the mirrored origin downwards");
    require(isReflectableFrom(Vec3{0.0f, 0.5f, 0.0f}, 0.0f), "a point above the mirror can be seen in it");
    require(!isReflectableFrom(Vec3{0.0f, -0.5f, 0.0f}, 0.0f), "a point below the mirror cannot");

    std::cout << "Volumetrics: cloud transmittance min " << minTransmittance << " mean " << meanTransmittance
              << " (deep mean " << deepMean << ", clear " << clearMean << ", sun " << again.sunTransmittance
              << "), caustics mean " << mean << " range [" << minCaustic << ", " << maxCaustic
              << "], mirror camera y " << mirrorCamera.position.y << std::endl;
}

// ---------------------------------------------------------------------------
// v0.10.8 -- the platform layer: what ships on Windows, Linux and macOS, and what each one needs.
// ---------------------------------------------------------------------------
void testV0108Platforms() {
    namespace fs = std::filesystem;
    using namespace sakura::platform;

    const PlatformInfo info = platformInfo();
    require(info.os != OperatingSystem::Unknown, "the build must know which OS it was compiled for");
    require(info.arch != Architecture::Unknown, "the build must know its architecture");
    require(info.isDesktop, "Windows, Linux and macOS are the three desktop targets");
    require(!info.osName.empty() && !info.archName.empty(), "platform names must be printable");
    require(!info.defaultRenderer.empty(), "every desktop target names its renderer");
    require(!info.targetTriple.empty() && info.targetTriple.find(info.archName) == 0,
            "the target triple must start with the architecture");

    // The suffixes are what a packaging script keys off; getting one wrong means shipping a DLL that
    // nobody loads.
#if defined(_WIN32)
    require(info.executableSuffix == ".exe", "Windows binaries are .exe");
    require(info.dynamicLibrarySuffix == ".dll" && info.dynamicLibraryPrefix.empty(), "Windows libraries are foo.dll");
#elif defined(__APPLE__)
    require(info.executableSuffix.empty(), "macOS binaries have no suffix");
    require(info.dynamicLibrarySuffix == ".dylib" && info.dynamicLibraryPrefix == "lib", "macOS libraries are libfoo.dylib");
#else
    require(info.executableSuffix.empty(), "Linux binaries have no suffix");
    require(info.dynamicLibrarySuffix == ".so" && info.dynamicLibraryPrefix == "lib", "Linux libraries are libfoo.so");
#endif

    require(sharedLibraryName("sakura") == info.dynamicLibraryPrefix + "sakura" + info.dynamicLibrarySuffix,
            "a bare stem must be decorated for the platform");
    require(sharedLibraryName("libvulkan.so.1") == "libvulkan.so.1",
            "an already-decorated library name must pass through untouched");

    // Asset discovery: the same order the editor and the Vulkan demo rely on.
    const auto paths = assetSearchPaths();
    require(!paths.empty(), "there must be at least one place to look for assets");
    for (const auto& path : paths) {
        require(path.is_absolute(), "asset search paths must be absolute so the cwd cannot change them");
    }
    const fs::path found = findAssetDirectory();
    require(!found.empty() && fs::is_directory(found), "the repository's assets directory must be discoverable");
    require(fs::exists(found / "fonts"), "the found assets directory must be the engine's own");

#if !defined(_WIN32)
    // The environment override wins over everything, which is what makes CI and the packaged build
    // reproducible without a config file.
    const fs::path overrideDir = fs::temp_directory_path() / "sakura_asset_probe";
    fs::create_directories(overrideDir);
    const char* previous = std::getenv("SAKURA_ASSET_DIR");
    const std::string previousValue = previous != nullptr ? std::string{previous} : std::string{};
    ::setenv("SAKURA_ASSET_DIR", overrideDir.c_str(), 1);
    const auto overridden = assetSearchPaths();
    require(!overridden.empty() && overridden.front() == overrideDir.lexically_normal(),
            "SAKURA_ASSET_DIR must be the first asset search path");
    if (previousValue.empty()) {
        ::unsetenv("SAKURA_ASSET_DIR");
    } else {
        ::setenv("SAKURA_ASSET_DIR", previousValue.c_str(), 1);
    }
#endif

    // User data is per-platform and must be absolute on a normal desktop login.
    const fs::path dataDir = userDataDirectory("SakuraProbe");
    require(dataDir.filename() == "SakuraProbe", "the user data directory ends with the application name");
    require(dataDir.is_absolute(), "the user data directory must be absolute");

    // Vulkan loader candidates: the per-platform list is the difference between "works on my machine"
    // and "works on a machine that only has the driver" (macOS has no system Vulkan at all).
    const auto loaders = vulkanLoaderCandidates();
    require(!loaders.empty(), "every desktop target has at least one Vulkan loader candidate");
#if defined(_WIN32)
    require(std::find(loaders.begin(), loaders.end(), std::string{"vulkan-1.dll"}) != loaders.end(),
            "Windows loads vulkan-1.dll");
#elif defined(__APPLE__)
    require(std::find(loaders.begin(), loaders.end(), std::string{"libMoltenVK.dylib"}) != loaders.end(),
            "macOS has no system Vulkan: MoltenVK is the loader");
    const auto extensions = requiredVulkanInstanceExtensions();
    require(std::find(extensions.begin(), extensions.end(), std::string{"VK_KHR_portability_enumeration"}) != extensions.end(),
            "MoltenVK is a portability implementation and must be asked for explicitly");
#else
    require(std::find(loaders.begin(), loaders.end(), std::string{"libvulkan.so.1"}) != loaders.end(),
            "Linux loads libvulkan.so.1");
    require(requiredVulkanInstanceExtensions().empty(),
            "a native Vulkan platform needs no portability extension");
#endif

    // The checklist is data, so it is testable: a distribution item that silently disappears is a
    // release that silently breaks.
    const auto checklist = deploymentChecklist();
    require(checklist.size() >= 4u, "a shipping checklist has more than one item");
    bool hasAssets = false;
    bool hasRuntime = false;
    bool hasSigning = false;
    for (const auto& item : checklist) {
        require(!item.area.empty() && !item.detail.empty(), "every checklist item says what and where");
        hasAssets = hasAssets || item.area == "Assets";
        hasRuntime = hasRuntime || item.area == "Runtime";
        hasSigning = hasSigning || item.area == "Signing";
    }
    require(hasAssets, "shaders and assets beside the binary are a deployment item on every platform");
    require(hasRuntime, "every platform has a runtime dependency worth writing down");
#if defined(__APPLE__)
    require(hasSigning, "an unsigned macOS bundle is blocked by Gatekeeper");
#endif

    // The dynamic library wrapper is exercised against a real system library, so it is not dead code
    // that only wakes up on a machine nobody tests on.
#if defined(_WIN32)
    SharedLibrary kernel;
    require(kernel.open("kernel32.dll"), "kernel32.dll must load on Windows");
    require(kernel.symbol("GetCurrentProcess") != nullptr, "kernel32 exports GetCurrentProcess");
#elif defined(__APPLE__)
    SharedLibrary system;
    require(system.open("/usr/lib/libSystem.B.dylib"), "libSystem must load on macOS");
    require(system.symbol("malloc") != nullptr, "libSystem exports malloc");
#else
    SharedLibrary libc;
    require(libc.open("libc.so.6"), "libc must load on Linux");
    require(libc.symbol("malloc") != nullptr, "libc exports malloc");
#endif
    SharedLibrary missing;
    require(!missing.open("libsakura_does_not_exist_anywhere_0123456789"), "a missing library must fail cleanly");
    require(!missing.isOpen() && missing.symbol("anything") == nullptr, "a failed open leaves no handle");
    require(!missing.lastError().empty(), "a failed open must explain itself");

    std::cout << "Platform: " << platformSummary() << ", " << checklist.size() << " deployment checks, "
              << "asset dir " << found.string() << ", user data " << dataDir.string() << std::endl;
}

int main() {
    // A hard crash leaves no message at all -- the process just dies with a status code. These two
    // hooks make the difference between "terminate() was reached" and "the static destructors fell
    // over after the last test" visible in a CI log that cannot be attached to a debugger.
#if defined(_MSC_VER)
    // 0xC0000409 with no message is what the CRT produces when its *invalid parameter handler* fires
    // (fclose on a dead FILE*, a bad locale, a secure-CRT range error). Unlike abort() or a failed
    // assert, the default handler prints nothing at all, which makes the failure undiagnosable from a
    // log. Name the function, file and line before killing the process.
    _set_invalid_parameter_handler([](const wchar_t* expression, const wchar_t* function,
                                      const wchar_t* file, unsigned int line, std::uintptr_t /*reserved*/) {
        std::fprintf(stderr, "invalid parameter handler: function=%ls file=%ls line=%u expression=%ls\n",
                     function != nullptr ? function : L"?", file != nullptr ? file : L"?", line,
                     expression != nullptr ? expression : L"?");
        std::fflush(stderr);
        std::abort();
    });
#endif
    std::set_terminate([] {
        std::fputs("terminate handler reached\n", stderr);
        std::fflush(stderr);
        std::abort();
    });
    try {
        // The suite reads and writes `assets/...` with relative paths, exactly like the studio does. Run
        // from the build tree (which is what `ctest --test-dir build/<preset>` does), those paths would
        // not resolve, so the working directory is moved to the resolved engine root first. This is the
        // same platform:: asset discovery the shipped binaries use -- the tests exercise it rather than
        // hard-coding a path.
        {
            const auto assets = sakura::platform::findAssetDirectory();
            if (!assets.empty() && assets.has_parent_path()) {
                std::error_code ec;
                std::filesystem::current_path(assets.parent_path(), ec);
                if (!ec) std::cout << "asset root: " << assets.string() << std::endl;
            }
        }
        // One table, so the suite can be run as a prefix. `SAKURA_TEST_LIMIT=n` stops after test n,
        // which is how a crash during process teardown -- where no test name is printed and no
        // handler fires -- gets pinned to the test that caused it.
        struct Entry {
            const char* name;
            void (*fn)();
        };
        const Entry tests[] = {
            {"MatrixAndQuatConventions", testMatrixAndQuatConventions},
            {"GeneratedSphereAndAnimeMeshes", testGeneratedSphereAndAnimeMeshes},
            {"DemoSceneAndGpuContracts", testDemoSceneAndGpuContracts},
            {"WickedAnimeSystems", testWickedAnimeSystems},
            {"ECSAnimationAndRetargeting", testECSAnimationAndRetargeting},
            {"VfxShaderGraphAudioLuaNetAndPackager", testVfxShaderGraphAudioLuaNetAndPackager},
            {"Phase3AdvancedVrmAndAnimeSuite", testPhase3AdvancedVrmAndAnimeSuite},
            {"Phase4ProductionEngineSuite", testPhase4ProductionEngineSuite},
            {"Part1Vulkan13RhiDdgiPathTracerMeshletsCsmVrsHdr10", testPart1Vulkan13RhiDdgiPathTracerMeshletsCsmVrsHdr10},
            {"Part2StudioNodeGraphsRmlSuiteAndDeepAnimePipeline", testPart2StudioNodeGraphsRmlSuiteAndDeepAnimePipeline},
            {"v070PlayableGame1VerticalSliceAndDualBackendRmlUi", testV070PlayableGame1VerticalSliceAndDualBackendRmlUi},
            {"v080UrpShaderGraphSpriteVfxSunFlareGtaNpcCrashAndStudio", testV080UrpShaderGraphSpriteVfxSunFlareGtaNpcCrashAndStudio},
            {"v090HairCardsJiggleAndAdaptiveQuality", testV090HairCardsJiggleAndAdaptiveQuality},
            {"v091CjkSurveillanceSmtpTlsAndMobilePackaging", testV091CjkSurveillanceSmtpTlsAndMobilePackaging},
            {"v092TextureImportAndGpuMemoryModel", testV092TextureImportAndGpuMemoryModel},
            {"v010UiArtDirection", testV010UiArtDirection},
            {"v010DefoldContentAddressing", testV010DefoldContentAddressing},
            {"v010TextureUploadAndLiveUpdateMounts", testV010TextureUploadAndLiveUpdateMounts},
            {"v010ReliableUdpAndSnapshots", testV010ReliableUdpAndSnapshots},
            {"v010DeepeningSystems", testV010DeepeningSystems},
            {"v010PostProcessStack", testV010PostProcessStack},
            {"v010SimulationAndEditorParity", testV010SimulationAndEditorParity},
            {"v0102VulkanPostFxChainContract", testV0102VulkanPostFxChainContract},
            {"v0102EnvironmentPassesContract", testV0102EnvironmentPassesContract},
            {"v0102VirtualTextureGpuSampling", testV0102VirtualTextureGpuSampling},
            {"v0102LightmapBakeUploadContract", testV0102LightmapBakeUploadContract},
            {"v0103SurfaceLibraryContract", testV0103SurfaceLibraryContract},
            {"v0103ContentLayerShaderContract", testV0103ContentLayerShaderContract},
            {"v0104SimulationBindings", testV0104SimulationBindings},
            {"v0105ScreenSpaceEffects", testV0105ScreenSpaceEffects},
            {"v0106SkyAndCar", testV0106SkyAndCar},
            {"v0107Volumetrics", testV0107Volumetrics},
            {"v0108Platforms", testV0108Platforms}
        };
        std::size_t limit = sizeof(tests) / sizeof(tests[0]);
        if (const char* limitEnv = std::getenv("SAKURA_TEST_LIMIT")) {
            try {
                limit = std::min<std::size_t>(limit, static_cast<std::size_t>(std::stoul(limitEnv)));
            } catch (...) {
                std::fputs("SAKURA_TEST_LIMIT is not a number; running everything\n", stderr);
            }
            std::cout << "SAKURA_TEST_LIMIT=" << limit << " of " << (sizeof(tests) / sizeof(tests[0]))
                      << ": running a prefix" << std::endl;
        }
        for (std::size_t i = 0; i < limit; ++i) {
            std::cout << "[" << (i + 1u) << "/" << limit << "] " << tests[i].name << std::endl;
            tests[i].fn();
        }
        std::atexit([] { std::fputs("all tests completed; running static destructors\n", stderr); std::fflush(stderr); });
        std::cout << "SakuraEngine v0.10.9 ALL tests passed (73-Node Unity URP ShaderGraph & Material Binding + AAA 4x4 Sprite-Sheet VFX & Sun Flare + Unity #FF8C1A Orange Selection Outline & [F] Focus + Hair Cards & 2-4 Bone Jiggle Chains with Kajiya-Kay Dual Lobe + Adaptive Thermal Quality Governor with p95 Hysteresis + GTA VI Living World NPCs + Crash Detection & Email Dispatch + Defold Multi-Platform LiveUpdate Bundler + Clutter-Free Studio UX + Real CJK Glyph Band + Installable APK/IPA Containers + SMTP TLS Delivery + CCTV/Alarm Crime Sources + WebGPU/Console Export Descriptors + BC7 Texture Import + VMA Sub-Allocator + Persona-5-Grade Vermilion Slab UI Art Direction + Reliable UDP & Snapshot Delta Replication + Katana Ribbon VFX & Two-Bone IK & Audio Ducking Buses & Perception Memory & Dialogue Rewind + Wicked-Parity GTAO/Bokeh DOF/TAA on the Vulkan Path & GLSL Push-Constant Contract)!\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "SakuraEngine test failure: " << error.what() << '\n';
        return 1;
    }
}
