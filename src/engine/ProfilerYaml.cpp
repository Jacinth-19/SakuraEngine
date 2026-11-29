#include "sakura/engine/ProfilerYaml.hpp"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_map>

namespace sakura {

// ============================================================================
// 1. SakuraFrameProfiler (Tracy Profiler Mirror + Flamegraph Capture)
// ============================================================================
SakuraFrameProfiler& SakuraFrameProfiler::instance() noexcept {
    static SakuraFrameProfiler inst;
    return inst;
}

void SakuraFrameProfiler::beginFrame() noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    frameStart_ = std::chrono::steady_clock::now();
    currentDepth_ = 0u;
    activeZones_.clear();
    activeZones_.reserve(32u);
}

void SakuraFrameProfiler::endFrame() noexcept {
    const auto now = std::chrono::steady_clock::now();
    std::lock_guard<std::mutex> lock(mutex_);
    const double ms = std::chrono::duration<double, std::milli>(now - frameStart_).count();
    ++frameCounter_;
    emaFrameMs_ = emaFrameMs_ * 0.90 + ms * 0.10;
    historyMs_[historyWrite_] = static_cast<float>(ms);
    historyWrite_ = (historyWrite_ + 1u) % kHistoryFrames;

    lastCompleted_.frameIndex = frameCounter_;
    lastCompleted_.totalFrameMs = ms;
    lastCompleted_.zones = activeZones_;
}

std::uint32_t SakuraFrameProfiler::pushZone(const char* name, std::uint32_t colorRGB) noexcept {
    const auto now = std::chrono::steady_clock::now();
    std::lock_guard<std::mutex> lock(mutex_);
    const std::uint32_t idx = static_cast<std::uint32_t>(activeZones_.size());
    ProfileZoneEvent ev{};
    ev.name = (name != nullptr) ? name : "Zone";
    ev.colorRGB = colorRGB;
    ev.depth = currentDepth_++;
    ev.startOffsetMs = std::chrono::duration<double, std::milli>(now - frameStart_).count();
    ev.durationMs = 0.0;
    activeZones_.push_back(std::move(ev));
    return idx;
}

void SakuraFrameProfiler::popZone(std::uint32_t slotIndex, std::chrono::steady_clock::time_point t0) noexcept {
    const auto now = std::chrono::steady_clock::now();
    std::lock_guard<std::mutex> lock(mutex_);
    if (currentDepth_ > 0u) --currentDepth_;
    if (slotIndex < activeZones_.size()) {
        activeZones_[slotIndex].durationMs = std::chrono::duration<double, std::milli>(now - t0).count();
    }
}

void SakuraFrameProfiler::recordPlot(const char* /*plotName*/, double /*value*/) noexcept {
    // Forwarded to TracyPlot via macro when TRACY_ENABLE is active
}

ProfileFrameSnapshot SakuraFrameProfiler::latestCompletedFrame() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return lastCompleted_;
}

std::array<float, SakuraFrameProfiler::kHistoryFrames> SakuraFrameProfiler::frameTimeHistoryMs(
    std::size_t& outCursor) const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    outCursor = historyWrite_;
    return historyMs_;
}

double SakuraFrameProfiler::smoothedFps() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return 1000.0 / std::max(0.05, emaFrameMs_);
}

// ============================================================================
// 2. GameSuiteDatabase Default Campaign & Inventory Content
// ============================================================================
GameSuiteDatabase GameSuiteDatabase::createDefault() {
    GameSuiteDatabase db{};
    db.gameTitle = "SAKURA SHRINE CHRONICLES";
    db.versionBadge = "SakuraEngine v0.8.0 // Vulkan 1.3 + URP ShaderGraph + RmlUi 6.2";

    db.chapters = {
        {
            "ACT I // CH.01",
            "Vermilion Torii Highlands",
            "Awakening of the Crimson Spirit Blade",
            "Guardian Construct: Astral Komainu (Lv.48)",
            "Sakura Twilight // Wind 1.8 m/s",
            "Purify the three vermilion Torii wards, intercept the Astral Komainu vanguard, and stabilize the Dragon Vein shrine leyline.",
            "+1,800 Spirit Crysts  |  Relic: Celestial Hairpin",
            45,
            true,
            true,
        },
        {
            "ACT II // CH.02",
            "Frost Mirror Sanctum",
            "Whispers Beneath the Glacial Bell",
            "Onmyo Sovereign: Yuki-Onna Mirage (Lv.54)",
            "Moonlit Blizzard // Wind 3.4 m/s",
            "Escort Kaguya Azure across the shattered ice mirror terrace while deflecting spectral talismans with ArcSys parries.",
            "+2,600 Spirit Crysts  |  Weapon: Frost Onmyoji Fan",
            52,
            true,
            false,
        },
        {
            "ACT III // CH.03",
            "Astral Eclipse Citadel",
            "Final Resonance of the Three Maidens",
            "Calamity Sovereign: Eclipse Orochi (Lv.60)",
            "Crimson Eclipse // Zero-G Vortex",
            "Unite Victoria, Kaguya, and Homura in a 3-heroine resonance chain to seal the Astral Eclipse rift.",
            "+5,000 Spirit Crysts  |  Mythic Crest: Dawnbreaker",
            60,
            true,
            false,
        },
    };

    db.inventory = {
        {"katana_sakura", "Sakura Spirit Katana", "Weapon", "SSR // Mythic",
         "Forged in Dragon-Vein blossom fire; boosts ArcSys smear slash range and Kajiya-Kay aura.", 185, 20, 35, 1, true},
        {"fan_frost", "Frost Onmyoji Tessens", "Weapon", "SR // Arcane",
         "Kaguya's glacial folding fan; channels spirit frost barriers and DDGI cryo-radiance.", 142, 38, 60, 1, false},
        {"lance_solar", "Homura Solar Naginata", "Weapon", "SSR // Mythic",
         "Blazing polearm imbued with golden sunset embers and wide sweeping Jolt shockwaves.", 210, 15, 25, 1, false},
        {"relic_hairpin", "Celestial Angel Hairpin", "Relic", "SSR // Sacred",
         "Amplifies MatCap angel-ring sheen and restores +12% Spirit Burst gauge per combo rank.", 25, 54, 48, 1, true},
        {"charm_vermilion", "Vermilion Torii Omamori", "Talisman", "SR // Ward",
         "Woven shrine talisman granting 18% damage reduction and 2-frame parry window extension.", 10, 72, 30, 2, true},
        {"elixir_moon", "Moonstone Blossom Dew", "Consumable", "R // Curative",
         "Distilled twilight sakura nectar; restores 500 HP and clears astral corruption.", 0, 0, 45, 5, false},
    };

    db.creditsLines = {
        "SAKURA ENGINE v0.8.0 - OPEN ANIME & 3D GAME ENGINE",
        "Rendering & Shaders: Vulkan 1.3 + Unity URP 72-Node ShaderGraph + Flipbook VFX + Sun Flare",
        "Character Pipeline: VRM 0.0/1.0 + Humanoid Retargeting + Topology 2D SDF Face + MToon 1.0",
        "Physics, AI & World: Jolt Physics v5 + GTA VI Living World NPCs + Splatmap Terrain + NavMesh A*",
        "Studio, Packaging & Crash: Clutter-Free Studio + Defold LiveUpdate Bundler + Crash Email Reporter",
        "Heroine Model: CC0 Victoria Rubin (VRoid / VRM Consortium Community Release)",
    };

    return db;
}

// ============================================================================
// 3. YamlAssetSerializer (yaml-cpp)
// ============================================================================
std::string YamlAssetSerializer::shaderGraphToYaml(const ShaderGraph& graph) {
    YAML::Emitter out;
    out << YAML::BeginMap;
    out << YAML::Key << "shader_graph" << YAML::Value << graph.name;
    out << YAML::Key << "version" << YAML::Value << "0.8.0";
    out << YAML::Key << "is_scifi" << YAML::Value << graph.isSciFiCategory;
    out << YAML::Key << "blackboard" << YAML::Value << YAML::BeginSeq;
    for (const auto& prop : graph.blackboard) {
        out << YAML::BeginMap;
        out << YAML::Key << "name" << YAML::Value << prop.name;
        out << YAML::Key << "reference_name" << YAML::Value << prop.referenceName;
        out << YAML::Key << "type" << YAML::Value << static_cast<std::uint32_t>(prop.type);
        out << YAML::Key << "value" << YAML::Value << YAML::Flow << YAML::BeginSeq
            << prop.value.x << prop.value.y << prop.value.z << prop.value.w << YAML::EndSeq;
        out << YAML::Key << "limits" << YAML::Value << YAML::Flow << YAML::BeginSeq
            << prop.minLimit << prop.maxLimit << YAML::EndSeq;
        if (!prop.texturePath.empty()) {
            out << YAML::Key << "texture_path" << YAML::Value << prop.texturePath;
        }
        out << YAML::Key << "exposed" << YAML::Value << prop.exposed;
        out << YAML::EndMap;
    }
    out << YAML::EndSeq;
    out << YAML::Key << "nodes" << YAML::Value << YAML::BeginSeq;
    for (const ShaderNode& n : graph.nodes()) {
        out << YAML::BeginMap;
        out << YAML::Key << "id" << YAML::Value << n.id;
        out << YAML::Key << "type" << YAML::Value << static_cast<std::uint32_t>(n.type);
        out << YAML::Key << "title" << YAML::Value << n.title;
        if (!n.stringParam.empty()) {
            out << YAML::Key << "string_param" << YAML::Value << n.stringParam;
        }
        out << YAML::Key << "pos" << YAML::Value << YAML::Flow << YAML::BeginSeq << n.posX << n.posY << YAML::EndSeq;
        out << YAML::Key << "param0" << YAML::Value << YAML::Flow << YAML::BeginSeq
            << n.param0.x << n.param0.y << n.param0.z << n.param0.w << YAML::EndSeq;
        out << YAML::Key << "param1" << YAML::Value << YAML::Flow << YAML::BeginSeq
            << n.param1.x << n.param1.y << n.param1.z << n.param1.w << YAML::EndSeq;
        out << YAML::EndMap;
    }
    out << YAML::EndSeq;

    out << YAML::Key << "links" << YAML::Value << YAML::BeginSeq;
    for (const ShaderLink& l : graph.links()) {
        std::uint32_t fromIdx = 0u, toIdx = 0u;
        for (const ShaderNode& n : graph.nodes()) {
            if (n.id == l.fromNode) {
                for (std::size_t k = 0u; k < n.outputs.size(); ++k) {
                    if (n.outputs[k].id == l.fromPin) fromIdx = static_cast<std::uint32_t>(k);
                }
            }
            if (n.id == l.toNode) {
                for (std::size_t k = 0u; k < n.inputs.size(); ++k) {
                    if (n.inputs[k].id == l.toPin) toIdx = static_cast<std::uint32_t>(k);
                }
            }
        }
        out << YAML::BeginMap;
        out << YAML::Key << "from_node" << YAML::Value << l.fromNode;
        out << YAML::Key << "from_pin" << YAML::Value << fromIdx;
        out << YAML::Key << "to_node" << YAML::Value << l.toNode;
        out << YAML::Key << "to_pin" << YAML::Value << toIdx;
        out << YAML::EndMap;
    }
    out << YAML::EndSeq;
    out << YAML::EndMap;
    return std::string(out.c_str()) + "\n";
}

bool YamlAssetSerializer::shaderGraphFromYaml(const std::string& yamlText, ShaderGraph& outGraph) {
    try {
        const YAML::Node root = YAML::Load(yamlText);
        if (!root || !root["nodes"]) return false;
        outGraph.clear();
        if (root["shader_graph"]) outGraph.name = root["shader_graph"].as<std::string>();
        if (root["is_scifi"]) outGraph.isSciFiCategory = root["is_scifi"].as<bool>();
        if (root["blackboard"] && root["blackboard"].IsSequence()) {
            for (const YAML::Node& bp : root["blackboard"]) {
                ShaderBlackboardProperty p{};
                p.name = bp["name"].as<std::string>("");
                p.referenceName = bp["reference_name"] ? bp["reference_name"].as<std::string>() : ("_" + p.name);
                p.type = static_cast<ShaderPinType>(bp["type"].as<std::uint32_t>(0u));
                if (bp["value"] && bp["value"].size() == 4u) {
                    p.value = {bp["value"][0].as<float>(), bp["value"][1].as<float>(),
                               bp["value"][2].as<float>(), bp["value"][3].as<float>()};
                }
                if (bp["limits"] && bp["limits"].size() == 2u) {
                    p.minLimit = bp["limits"][0].as<float>();
                    p.maxLimit = bp["limits"][1].as<float>();
                }
                if (bp["texture_path"]) p.texturePath = bp["texture_path"].as<std::string>();
                if (bp["exposed"]) p.exposed = bp["exposed"].as<bool>();
                outGraph.blackboard.push_back(p);
            }
        }

        std::unordered_map<std::uint32_t, std::uint32_t> idRemap;
        for (const YAML::Node& yn : root["nodes"]) {
            const auto oldId = yn["id"].as<std::uint32_t>(0u);
            const auto nType = static_cast<ShaderNodeType>(yn["type"].as<std::uint32_t>(0u));
            const std::string title = yn["title"] ? yn["title"].as<std::string>() : "";
            float px = 40.0f, py = 40.0f;
            if (yn["pos"] && yn["pos"].IsSequence() && yn["pos"].size() >= 2u) {
                px = yn["pos"][0].as<float>();
                py = yn["pos"][1].as<float>();
            }
            const std::uint32_t newId = outGraph.addNode(nType, px, py, title);
            idRemap[oldId] = newId;
            for (ShaderNode& mut : outGraph.nodesMut()) {
                if (mut.id == newId) {
                    if (yn["string_param"]) {
                        mut.stringParam = yn["string_param"].as<std::string>();
                    }
                    if (yn["param0"] && yn["param0"].size() == 4u) {
                        mut.param0 = {yn["param0"][0].as<float>(), yn["param0"][1].as<float>(),
                                      yn["param0"][2].as<float>(), yn["param0"][3].as<float>()};
                    }
                    if (yn["param1"] && yn["param1"].size() == 4u) {
                        mut.param1 = {yn["param1"][0].as<float>(), yn["param1"][1].as<float>(),
                                      yn["param1"][2].as<float>(), yn["param1"][3].as<float>()};
                    }
                    break;
                }
            }
        }
        if (root["links"]) {
            for (const YAML::Node& yl : root["links"]) {
                const auto fn = yl["from_node"].as<std::uint32_t>(0u);
                const auto fp = yl["from_pin"].as<std::uint32_t>(0u);
                const auto tn = yl["to_node"].as<std::uint32_t>(0u);
                const auto tp = yl["to_pin"].as<std::uint32_t>(0u);
                if (idRemap.count(fn) && idRemap.count(tn)) {
                    outGraph.connect(idRemap[fn], fp, idRemap[tn], tp);
                }
            }
        }
        return true;
    } catch (...) {
        return false;
    }
}

bool YamlAssetSerializer::saveShaderGraphFile(const std::string& path, const ShaderGraph& graph) {
    const std::filesystem::path fp(path);
    if (fp.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(fp.parent_path(), ec);
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    const std::string text = shaderGraphToYaml(graph);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    return static_cast<bool>(out);
}

bool YamlAssetSerializer::loadShaderGraphFile(const std::string& path, ShaderGraph& outGraph) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    return shaderGraphFromYaml(ss.str(), outGraph);
}

std::string YamlAssetSerializer::gameDatabaseToYaml(const GameSuiteDatabase& db) {
    YAML::Emitter out;
    out << YAML::BeginMap;
    out << YAML::Key << "game_title" << YAML::Value << db.gameTitle;
    out << YAML::Key << "version_badge" << YAML::Value << db.versionBadge;

    out << YAML::Key << "settings" << YAML::Value << YAML::BeginMap;
    out << YAML::Key << "vulkan13_bindless" << YAML::Value << db.settings.vulkan13Bindless;
    out << YAML::Key << "four_cascade_csm" << YAML::Value << db.settings.fourCascadeCSM;
    out << YAML::Key << "ddgi_probes" << YAML::Value << db.settings.ddgiIrradianceProbes;
    out << YAML::Key << "adaptive_vrs" << YAML::Value << db.settings.adaptiveVRS;
    out << YAML::Key << "hdr10_st2084_pq" << YAML::Value << db.settings.hdr10ST2084PQ;
    out << YAML::Key << "tone_mapper" << YAML::Value << db.settings.toneMapperIndex;
    out << YAML::Key << "master_volume" << YAML::Value << db.settings.masterVolume;
    out << YAML::Key << "bgm_volume" << YAML::Value << db.settings.bgmVolume;
    out << YAML::Key << "voice_volume" << YAML::Value << db.settings.voiceVolume;
    out << YAML::Key << "sfx_volume" << YAML::Value << db.settings.sfxVolume;
    out << YAML::EndMap;

    out << YAML::Key << "chapters" << YAML::Value << YAML::BeginSeq;
    for (const auto& ch : db.chapters) {
        out << YAML::BeginMap;
        out << YAML::Key << "code" << YAML::Value << ch.chapterCode;
        out << YAML::Key << "title" << YAML::Value << ch.title;
        out << YAML::Key << "subtitle" << YAML::Value << ch.subtitle;
        out << YAML::Key << "boss_intel" << YAML::Value << ch.bossIntel;
        out << YAML::Key << "weather_time" << YAML::Value << ch.weatherTime;
        out << YAML::Key << "objective" << YAML::Value << ch.objectiveBrief;
        out << YAML::Key << "reward" << YAML::Value << ch.clearReward;
        out << YAML::Key << "recommended_level" << YAML::Value << ch.recommendedLevel;
        out << YAML::Key << "unlocked" << YAML::Value << ch.unlocked;
        out << YAML::Key << "cleared" << YAML::Value << ch.cleared;
        out << YAML::EndMap;
    }
    out << YAML::EndSeq;

    out << YAML::Key << "inventory" << YAML::Value << YAML::BeginSeq;
    for (const auto& it : db.inventory) {
        out << YAML::BeginMap;
        out << YAML::Key << "id" << YAML::Value << it.id;
        out << YAML::Key << "name" << YAML::Value << it.name;
        out << YAML::Key << "category" << YAML::Value << it.category;
        out << YAML::Key << "rarity" << YAML::Value << it.rarity;
        out << YAML::Key << "description" << YAML::Value << it.description;
        out << YAML::Key << "atk" << YAML::Value << it.attackBonus;
        out << YAML::Key << "def" << YAML::Value << it.defenseBonus;
        out << YAML::Key << "spirit" << YAML::Value << it.spiritBonus;
        out << YAML::Key << "quantity" << YAML::Value << it.quantity;
        out << YAML::Key << "equipped" << YAML::Value << it.equipped;
        out << YAML::EndMap;
    }
    out << YAML::EndSeq;

    out << YAML::Key << "credits" << YAML::Value << YAML::BeginSeq;
    for (const auto& line : db.creditsLines) {
        out << line;
    }
    out << YAML::EndSeq;

    out << YAML::EndMap;
    return std::string(out.c_str()) + "\n";
}

bool YamlAssetSerializer::gameDatabaseFromYaml(const std::string& yamlText, GameSuiteDatabase& outDb) {
    try {
        const YAML::Node root = YAML::Load(yamlText);
        if (!root) return false;
        outDb = GameSuiteDatabase::createDefault();
        if (root["game_title"]) outDb.gameTitle = root["game_title"].as<std::string>();
        if (root["version_badge"]) outDb.versionBadge = root["version_badge"].as<std::string>();

        if (const YAML::Node s = root["settings"]) {
            outDb.settings.vulkan13Bindless     = s["vulkan13_bindless"].as<bool>(true);
            outDb.settings.fourCascadeCSM       = s["four_cascade_csm"].as<bool>(true);
            outDb.settings.ddgiIrradianceProbes = s["ddgi_probes"].as<bool>(true);
            outDb.settings.adaptiveVRS          = s["adaptive_vrs"].as<bool>(true);
            outDb.settings.hdr10ST2084PQ        = s["hdr10_st2084_pq"].as<bool>(false);
            outDb.settings.toneMapperIndex      = s["tone_mapper"].as<int>(1);
            outDb.settings.masterVolume         = s["master_volume"].as<int>(92);
            outDb.settings.bgmVolume            = s["bgm_volume"].as<int>(78);
            outDb.settings.voiceVolume          = s["voice_volume"].as<int>(96);
            outDb.settings.sfxVolume            = s["sfx_volume"].as<int>(85);
        }

        if (const YAML::Node chs = root["chapters"]; chs && chs.IsSequence()) {
            outDb.chapters.clear();
            for (const YAML::Node& yc : chs) {
                ChapterBriefInfo c{};
                c.chapterCode      = yc["code"].as<std::string>("");
                c.title            = yc["title"].as<std::string>("");
                c.subtitle         = yc["subtitle"].as<std::string>("");
                c.bossIntel        = yc["boss_intel"].as<std::string>("");
                c.weatherTime      = yc["weather_time"].as<std::string>("");
                c.objectiveBrief   = yc["objective"].as<std::string>("");
                c.clearReward      = yc["reward"].as<std::string>("");
                c.recommendedLevel = yc["recommended_level"].as<int>(45);
                c.unlocked         = yc["unlocked"].as<bool>(true);
                c.cleared          = yc["cleared"].as<bool>(false);
                outDb.chapters.push_back(std::move(c));
            }
        }

        if (const YAML::Node inv = root["inventory"]; inv && inv.IsSequence()) {
            outDb.inventory.clear();
            for (const YAML::Node& yi : inv) {
                InventoryItemEntry it{};
                it.id           = yi["id"].as<std::string>("");
                it.name         = yi["name"].as<std::string>("");
                it.category     = yi["category"].as<std::string>("Item");
                it.rarity       = yi["rarity"].as<std::string>("R");
                it.description  = yi["description"].as<std::string>("");
                it.attackBonus  = yi["atk"].as<int>(0);
                it.defenseBonus = yi["def"].as<int>(0);
                it.spiritBonus  = yi["spirit"].as<int>(0);
                it.quantity     = yi["quantity"].as<int>(1);
                it.equipped     = yi["equipped"].as<bool>(false);
                outDb.inventory.push_back(std::move(it));
            }
        }

        if (const YAML::Node cr = root["credits"]; cr && cr.IsSequence()) {
            outDb.creditsLines.clear();
            for (const YAML::Node& line : cr) {
                outDb.creditsLines.push_back(line.as<std::string>(""));
            }
        }
        return true;
    } catch (...) {
        return false;
    }
}

bool YamlAssetSerializer::saveGameDatabaseFile(const std::string& path, const GameSuiteDatabase& db) {
    const std::filesystem::path fp(path);
    if (fp.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(fp.parent_path(), ec);
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    const std::string text = gameDatabaseToYaml(db);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    return static_cast<bool>(out);
}

bool YamlAssetSerializer::loadGameDatabaseFile(const std::string& path, GameSuiteDatabase& outDb) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    return gameDatabaseFromYaml(ss.str(), outDb);
}

} // namespace sakura
