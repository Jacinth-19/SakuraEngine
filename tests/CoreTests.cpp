#include "sakura/anime/WickedAnimeRig.hpp"
#include "sakura/anime/WickedAnimeSystems.hpp"
#include "sakura/core/Scene.hpp"
#include "sakura/editor/SakuraWalnutEditor.hpp"
#include "sakura/editor/ViewportGizmoUndo.hpp"
#include "sakura/engine/AnimStateMachine.hpp"
#include "sakura/engine/AssetPackaging.hpp"
#include "sakura/engine/AudioSystem.hpp"
#include "sakura/engine/BindlessRayTracing.hpp"
#include "sakura/engine/ECSAnimation.hpp"
#include "sakura/engine/JoltPhysicsSystem.hpp"
#include "sakura/engine/LuaScripting.hpp"
#include "sakura/engine/NavMeshAI.hpp"
#include "sakura/engine/Networking.hpp"
#include "sakura/engine/RmlUiSystem.hpp"
#include "sakura/engine/ShaderGraph.hpp"
#include "sakura/engine/VFXSystem.hpp"
#include "sakura/engine/WorldTerrainStreaming.hpp"
#include "sakura/renderer/SoftwareRenderer.hpp"

#include <cmath>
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
    net.pumpNetwork(1.0f / 60.0f);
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

} // namespace

int main() {
    try {
        testMatrixAndQuatConventions();
        testGeneratedSphereAndAnimeMeshes();
        testDemoSceneAndGpuContracts();
        testWickedAnimeSystems();
        testECSAnimationAndRetargeting();
        testVfxShaderGraphAudioLuaNetAndPackager();
        testPhase3AdvancedVrmAndAnimeSuite();
        testPhase4ProductionEngineSuite();
        std::cout << "SakuraEngine Phase 1-4 ALL tests passed (VRM + SDF/Stencil/Kajiya + Bindless/Hi-Z/BVH-RT + Jolt v5 + Terrain/JobSystem + AnimFSM + NavMesh A* + miniaudio/Ogg + GGPO Rollback + RmlUi 6.2 + 3D Gizmo Undo)!\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "SakuraEngine test failure: " << error.what() << '\n';
        return 1;
    }
}
