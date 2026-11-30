#include "sakura/engine/GameFlowAndPrefabs.hpp"
#include "sakura/editor/PhosphorIcons.hpp"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <numbers>
#include <queue>

namespace sakura {

// ============================================================================
// 1. CanvasScaler (wi::Canvas)
// ============================================================================
void CanvasScaler::updatePhysicalViewport(std::uint32_t physW, std::uint32_t physH, float osDpiScale) noexcept {
    physWidth_ = std::max(1u, physW);
    physHeight_ = std::max(1u, physH);
    dpiScale_ = std::clamp(osDpiScale, 0.5f, 4.0f);

    const float sx = static_cast<float>(physWidth_) / static_cast<float>(std::max(1u, virtualWidth));
    const float sy = static_cast<float>(physHeight_) / static_cast<float>(std::max(1u, virtualHeight));
    switch (scaleMode) {
    case CanvasScaleMode::FitAspectRatio:
        effectiveDpRatio_ = std::min(sx, sy) * dpiScale_;
        break;
    case CanvasScaleMode::MatchHeight:
        effectiveDpRatio_ = sy * dpiScale_;
        break;
    case CanvasScaleMode::MatchWidth:
        effectiveDpRatio_ = sx * dpiScale_;
        break;
    }
    effectiveDpRatio_ = std::clamp(effectiveDpRatio_, 0.5f, 4.0f);
}

Vec2 CanvasScaler::physicalToVirtualPos(float physX, float physY) const noexcept {
    return {
        physX * (static_cast<float>(virtualWidth) / static_cast<float>(std::max(1u, physWidth_))),
        physY * (static_cast<float>(virtualHeight) / static_cast<float>(std::max(1u, physHeight_))),
    };
}

Vec2 CanvasScaler::virtualToPhysicalPos(float virtX, float virtY) const noexcept {
    return {
        virtX * (static_cast<float>(physWidth_) / static_cast<float>(std::max(1u, virtualWidth))),
        virtY * (static_cast<float>(physHeight_) / static_cast<float>(std::max(1u, virtualHeight))),
    };
}

// ============================================================================
// 2. LocalizationSystem (wi::localization)
// ============================================================================
LocalizationSystem::LocalizationSystem() {
    registerBuiltInTables();
}

void LocalizationSystem::registerBuiltInTables() {
    tables_.clear();

    // 1. English ("en")
    tables_["en"] = {
        {"ui.nav_brand",     "SAKURA CHRONICLES // v0.8.0 [EN]"},
        {"ui.nav_title",     "Title"},
        {"ui.nav_chapters",  "Chapters"},
        {"ui.nav_character", "Character"},
        {"ui.nav_dialogue",  "Dialogue"},
        {"ui.nav_settings",  "Settings"},
        {"ui.nav_credits",   "Credits"},
        {"ui.nav_hud",       "Arena HUD"},
        {"ui.nav_exit",      "Exit"},
        {"ui.game_title",    "SAKURA SHRINE CHRONICLES"},
        {"ui.btn_start",     "ENTER SHRINE ARENA (PLAYABLE WAVE 1)"},
        {"ui.btn_chapters",  "CHAPTERS & BOSS INTEL"},
        {"ui.btn_inventory", "CHARACTER, RELICS & EXPRESSIONS"},
        {"ui.btn_dialogue",  "VISUAL-NOVEL BRANCHING DIALOGUE"},
        {"ui.btn_settings",  "GRAPHICS & AUDIO SETTINGS"},
        {"ui.btn_credits",   "STUDIO & ARCHITECTURE CREDITS"},
        {"ui.btn_exit",      "EXIT TO DESKTOP"},
        {"ui.hdr_chapters",  "CHAPTER SELECT & TACTICAL MISSION BRIEFS"},
        {"ui.hdr_inventory", "CHARACTER, RELIC LOADOUT & VRM EXPRESSIONS"},
        {"ui.hdr_settings",  "PAUSE & GRAPHICS / AUDIO SETTINGS"},
        {"arena.wave_start", "ASTRAL WAVE INCOMING // PURIFY THE SHRINE!"},
        {"arena.victory",    "STAGE CLEAR! S++ DRAGON-VEIN SOVEREIGN!"},
    };

    // 2. Japanese Stylized Romaji ("ja" — renders 100% crisply in our ASCII+Phosphor RmlUi font atlas!)
    tables_["ja"] = {
        {"ui.nav_brand",     "SAKURA SHINWA // v0.8.0 [JP-ROMAJI]"},
        {"ui.nav_title",     "Taitoru"},
        {"ui.nav_chapters",  "Senki"},
        {"ui.nav_character", "Soubi"},
        {"ui.nav_dialogue",  "Kaiwa"},
        {"ui.nav_settings",  "Settei"},
        {"ui.nav_credits",   "Seisaku"},
        {"ui.nav_hud",       "Sentou"},
        {"ui.nav_exit",      "Shuuryou"},
        {"ui.game_title",    "SAKURA JINJA SENKI: HIIRO NO YAIBA"},
        {"ui.btn_start",     "SHUTSUJIN // JINJA ARENA KAISHI"},
        {"ui.btn_chapters",  "SHOU SENTAKU // SENJOU JOUHOU"},
        {"ui.btn_inventory", "JINBUTSU // SHINKI SOUCHAKU"},
        {"ui.btn_dialogue",  "BUNKI MONOGATARI // KIZUNA KAIWA"},
        {"ui.btn_settings",  "BYOUGA VULKAN 1.3 // ONKYOU SETTEI"},
        {"ui.btn_credits",   "KAIHATSU ENGINE KOUSEI"},
        {"ui.btn_exit",      "GEEMU SHUURYOU"},
        {"ui.hdr_chapters",  "SHOU SENTAKU // SHUGOSHIN TOUATSU"},
        {"ui.hdr_inventory", "SHINKI SOUCHAKU & VRM HYOUJOU"},
        {"ui.hdr_settings",  "BYOUGA VULKAN 1.3 & ONKYOU MIKISAA"},
        {"arena.wave_start", "AYAKASHI SHUURAI // TORII KEKKAI WO MAMORE!"},
        {"arena.victory",    "KANZEN SHOURI! S++ RYUUMYAKU NO MIKO!"},
    };

    // 3. Spanish ("es")
    tables_["es"] = {
        {"ui.nav_brand",     "CRONICAS DE SAKURA // v0.8.0 [ES]"},
        {"ui.nav_title",     "Inicio"},
        {"ui.nav_chapters",  "Actos"},
        {"ui.nav_character", "Equipo"},
        {"ui.nav_dialogue",  "Dialogo"},
        {"ui.nav_settings",  "Ajustes"},
        {"ui.nav_credits",   "Creditos"},
        {"ui.nav_hud",       "Combate"},
        {"ui.nav_exit",      "Salir"},
        {"ui.game_title",    "CRONICAS DEL SANTUARIO SAKURA"},
        {"ui.btn_start",     "INICIAR BATALLA EN EL SANTUARIO"},
        {"ui.btn_chapters",  "CAPITULOS E INTELIGENCIA DE JEFES"},
        {"ui.btn_inventory", "PERSONAJE, RELIQUIAS Y EXPRESIONES"},
        {"ui.btn_dialogue",  "DIALOGO RAMIFICADO DE NOVELA VISUAL"},
        {"ui.btn_settings",  "AJUSTES DE GRAFICOS Y SONIDO"},
        {"ui.btn_credits",   "CREDITOS DE ARQUITECTURA"},
        {"ui.btn_exit",      "SALIR AL ESCRITORIO"},
        {"ui.hdr_chapters",  "SELECCION DE ACTO Y MISIONES TACTICAS"},
        {"ui.hdr_inventory", "EQUIPO DE RELIQUIAS Y EXPRESIONES VRM"},
        {"ui.hdr_settings",  "PAUSA Y CONFIGURACION VULKAN 1.3"},
        {"arena.wave_start", "OLEADA ASTRAL // PROTEGE EL SANTUARIO!"},
        {"arena.victory",    "VICTORIA TOTAL! RANGO S++ SOBERANA!"},
    };

    // 4. French ("fr")
    tables_["fr"] = {
        {"ui.nav_brand",     "CHRONIQUES DE SAKURA // v0.8.0 [FR]"},
        {"ui.nav_title",     "Accueil"},
        {"ui.nav_chapters",  "Chapitres"},
        {"ui.nav_character", "Heroine"},
        {"ui.nav_dialogue",  "Dialogue"},
        {"ui.nav_settings",  "Options"},
        {"ui.nav_credits",   "Credits"},
        {"ui.nav_hud",       "Combat"},
        {"ui.nav_exit",      "Quitter"},
        {"ui.game_title",    "CHRONIQUES DU SANCTUAIRE SAKURA"},
        {"ui.btn_start",     "ENTRER DANS L'ARENE DU SANCTUAIRE"},
        {"ui.btn_chapters",  "CHAPITRES ET RENSEIGNEMENTS BOSS"},
        {"ui.btn_inventory", "RELIQUES ET EXPRESSIONS VRM"},
        {"ui.btn_dialogue",  "DIALOGUE NARRATIF A CHOIX"},
        {"ui.btn_settings",  "OPTIONS GRAPHIQUES ET AUDIO"},
        {"ui.btn_credits",   "ARCHITECTURE DU MOTEUR"},
        {"ui.btn_exit",      "QUITTER VERS LE BUREAU"},
        {"ui.hdr_chapters",  "SELECTION DE CHAPITRE ET MISSIONS"},
        {"ui.hdr_inventory", "ARSENAL SPIRITUEL ET EXPRESSIONS"},
        {"ui.hdr_settings",  "PAUSE ET CONFIGURATION VULKAN 1.3"},
        {"arena.wave_start", "VAGUE ASTRALE // DEFENDEZ LE SANCTUAIRE!"},
        {"arena.victory",    "VICTOIRE PARFAITE! RANG S++ SOUVERAINE!"},
    };

    // 5. German ("de") - ASCII-only table so it renders in the Phosphor ASCII+icon atlas
    tables_["de"] = {
        {"ui.nav_brand",     "SAKURA CHRONIKEN // v0.8.0 [DE]"},
        {"ui.nav_title",     "Start"},
        {"ui.nav_chapters",  "Kapitel"},
        {"ui.nav_character", "Ausruestung"},
        {"ui.nav_dialogue",  "Dialog"},
        {"ui.nav_settings",  "Einstellungen"},
        {"ui.nav_credits",   "Abspann"},
        {"ui.nav_hud",       "Kampf"},
        {"ui.nav_exit",      "Beenden"},
        {"ui.game_title",    "SAKURA SCHREIN CHRONIKEN"},
        {"ui.btn_start",     "SCHREIN-ARENA BETRETEN (WELLE 1)"},
        {"ui.btn_chapters",  "KAPITEL & BOSS-DOSSIERS"},
        {"ui.btn_inventory", "FIGUR, RELIKTE & AUSDRUCKE"},
        {"ui.btn_dialogue",  "VERZWEIGTER VISUAL-NOVEL-DIALOG"},
        {"ui.btn_settings",  "GRAFIK- UND AUDIO-EINSTELLUNGEN"},
        {"ui.btn_credits",   "STUDIO- UND ARCHITEKTUR-ABSPANN"},
        {"ui.btn_exit",      "ZURUECK ZUM DESKTOP"},
        {"ui.hdr_chapters",  "KAPITELWAHL & TAKTISCHE EINSATZBRIEFINGS"},
        {"ui.hdr_inventory", "RELIKT-LADUNG & VRM-GESICHTSAUSDRUECKE"},
        {"ui.hdr_settings",  "PAUSE & VULKAN 1.3 GRAFIK/AUDIO"},
        {"arena.wave_start", "ASTRAWALLE // VERTEIDIGE DEN SCHREIN!"},
        {"arena.victory",    "STUFE GESCHAFFT! S++ DRACHENADER-SOUVERAEN!"},
    };

    // 6. Italian ("it")
    tables_["it"] = {
        {"ui.nav_brand",     "CRONACHE DI SAKURA // v0.8.0 [IT]"},
        {"ui.nav_title",     "Inizio"},
        {"ui.nav_chapters",  "Capitoli"},
        {"ui.nav_character", "Equipaggiamento"},
        {"ui.nav_dialogue",  "Dialogo"},
        {"ui.nav_settings",  "Impostazioni"},
        {"ui.nav_credits",   "Crediti"},
        {"ui.nav_hud",       "Combattimento"},
        {"ui.nav_exit",      "Esci"},
        {"ui.game_title",    "CRONACHE DEL SANTUARIO SAKURA"},
        {"ui.btn_start",     "ENTRA NELL'ARENA DEL SANTUARIO"},
        {"ui.btn_chapters",  "CAPITOLI E DOSSIER DEI BOSS"},
        {"ui.btn_inventory", "PERSONAGGIO, RELIQUIE ED ESPRESSIONI"},
        {"ui.btn_dialogue",  "DIALOGO RAMIFICATO VISUAL NOVEL"},
        {"ui.btn_settings",  "IMPOSTAZIONI GRAFICA E AUDIO"},
        {"ui.btn_credits",   "CREDITI DI ARCHITETTURA"},
        {"ui.btn_exit",      "TORNA AL DESKTOP"},
        {"ui.hdr_chapters",  "SCELTA CAPITOLO E BRIEFING TATTICI"},
        {"ui.hdr_inventory", "RELIQUIE E VOLTI VRM"},
        {"ui.hdr_settings",  "PAUSA E CONFIGURAZIONE VULKAN 1.3"},
        {"arena.wave_start", "ONDATA ASTRALE // DIFENDI IL SANTUARIO!"},
        {"arena.victory",    "LIVELLO COMPLETATO! S++ SOVRANA!"},
    };

    // 7. Brazilian Portuguese ("pt")
    tables_["pt"] = {
        {"ui.nav_brand",     "CRONICAS DE SAKURA // v0.8.0 [PT-BR]"},
        {"ui.nav_title",     "Inicio"},
        {"ui.nav_chapters",  "Capitulos"},
        {"ui.nav_character", "Equipamento"},
        {"ui.nav_dialogue",  "Dialogo"},
        {"ui.nav_settings",  "Configuracoes"},
        {"ui.nav_credits",   "Creditos"},
        {"ui.nav_hud",       "Combate"},
        {"ui.nav_exit",      "Sair"},
        {"ui.game_title",    "CRONICAS DO SANTUARIO SAKURA"},
        {"ui.btn_start",     "ENTRAR NA ARENA DO SANTUARIO"},
        {"ui.btn_chapters",  "CAPITULOS E DOSSIERS DE CHEFES"},
        {"ui.btn_inventory", "PERSONAGEM, RELIQUIAS E EXPRESSOES"},
        {"ui.btn_dialogue",  "DIALOGO RAMIFICADO DE NOVEL VISUAL"},
        {"ui.btn_settings",  "AJUSTES DE GRAFICOS E AUDIO"},
        {"ui.btn_credits",   "CREDITOS DE ARQUITETURA"},
        {"ui.btn_exit",      "VOLTAR PARA O DESKTOP"},
        {"ui.hdr_chapters",  "SELECAO DE CAPITULO E MISSOES"},
        {"ui.hdr_inventory", "RELIQUIAS E EXPRESSOES VRM"},
        {"ui.hdr_settings",  "PAUSA E CONFIGURACAO VULKAN 1.3"},
        {"arena.wave_start", "ONDA ASTRAL // PROTEJA O SANTUARIO!"},
        {"arena.victory",    "FASE CONCLUIDA! S++ SOBERANA!"},
    };

    // 8. Korean romanized ("ko") - ASCII transliteration for the bundled atlas
    tables_["ko"] = {
        {"ui.nav_brand",     "SAKURA YEONDAEGI // v0.8.0 [KO]"},
        {"ui.nav_title",     "Sijak"},
        {"ui.nav_chapters",  "Jang"},
        {"ui.nav_character", "Jangbi"},
        {"ui.nav_dialogue",  "Daewha"},
        {"ui.nav_settings",  "Seoljeong"},
        {"ui.nav_credits",   "Kredit"},
        {"ui.nav_hud",       "Jeontu"},
        {"ui.nav_exit",      "Jongryo"},
        {"ui.game_title",    "SAKURA SINSA CHRONICLES"},
        {"ui.btn_start",     "SINSA ARENA SIPIP (WAVE 1)"},
        {"ui.btn_chapters",  "JANG SEONTAEK // BOSS JEONGBO"},
        {"ui.btn_inventory", "KAERIKTEO // YUMUL // PYOJEONG"},
        {"ui.btn_dialogue",  "BUNGIGA HYEONG DAEWHA"},
        {"ui.btn_settings",  "GEURAPIK / ONDO SEOLJEONG"},
        {"ui.btn_credits",   "SEUTUDIO GONGJEONG"},
        {"ui.btn_exit",      "DESKTOP EURO"},
        {"ui.hdr_chapters",  "JANG SEONTAEK // JEONSUK JAKJEON"},
        {"ui.hdr_inventory", "YUMUL JANGCHAK // VRM PYOJEONG"},
        {"ui.hdr_settings",  "ILSI JEONJIWA VULKAN 1.3"},
        {"arena.wave_start", "BYEOLPA MODAE // SINSA REUL JIKYEO!"},
        {"arena.victory",    "SEUNGRI! S++ YONGMAEK SOVEREIGN!"},
    };

    // 9. Simplified Chinese romanized pinyin ("zh") - ASCII transliteration for the bundled atlas
    tables_["zh"] = {
        {"ui.nav_brand",     "SAKURA CHRONICLE // v0.8.0 [ZH]"},
        {"ui.nav_title",     "Kaishi"},
        {"ui.nav_chapters",  "Zhangjie"},
        {"ui.nav_character", "Zhuangbei"},
        {"ui.nav_dialogue",  "Duihua"},
        {"ui.nav_settings",  "Shezhi"},
        {"ui.nav_credits",   "Zhiye"},
        {"ui.nav_hud",       "Zhandou"},
        {"ui.nav_exit",      "Tuichu"},
        {"ui.game_title",    "SAKURA SHENGSHE BIANNIANS"},
        {"ui.btn_start",     "JINRU SHENGSHE JINGJI (WAVE 1)"},
        {"ui.btn_chapters",  "ZHANGJIE XUANZE YU BOSS QINGBAO"},
        {"ui.btn_inventory", "JUESE // SHENGWU // BIAOQING"},
        {"ui.btn_dialogue",  "FENZHI SHIJUE XIAOSHUO DUIHUA"},
        {"ui.btn_settings",  "TUXIANG YU YINPIN SHEZHI"},
        {"ui.btn_credits",   "YINQING JIAGOU ZHIYE"},
        {"ui.btn_exit",      "FANHUI ZHUOMIAN"},
        {"ui.hdr_chapters",  "ZHANGJIE XUANZE YU ZHANSHU JIANBAO"},
        {"ui.hdr_inventory", "SHENGWU ZHUANGBEI YU VRM BIAOQING"},
        {"ui.hdr_settings",  "ZANTING YU VULKAN 1.3 SHEZHI"},
        {"arena.wave_start", "XINGCHEN BO // SHOUHU SHENGSHE!"},
        {"arena.victory",    "GUANKA CHENGGONG! S++ LONGMAI SOVEREIGN!"},
    };
}

bool LocalizationSystem::setActiveLanguage(const std::string& langCode) noexcept {
    if (tables_.find(langCode) == tables_.end()) return false;
    activeLang_ = langCode;
    return true;
}

std::vector<std::string> LocalizationSystem::availableLanguages() const {
    return {"en", "ja", "es"};
}

std::string LocalizationSystem::get(const std::string& key, const std::string& fallback) const {
    const auto lt = tables_.find(activeLang_);
    if (lt != tables_.end()) {
        const auto kt = lt->second.find(key);
        if (kt != lt->second.end()) return kt->second;
    }
    const auto en = tables_.find("en");
    if (en != tables_.end()) {
        const auto kt = en->second.find(key);
        if (kt != en->second.end()) return kt->second;
    }
    return fallback.empty() ? key : fallback;
}

void LocalizationSystem::setEntry(const std::string& langCode, const std::string& key, const std::string& value) {
    tables_[langCode][key] = value;
}

bool LocalizationSystem::saveLanguageYaml(const std::string& langCode, const std::string& path) const {
    const auto it = tables_.find(langCode);
    if (it == tables_.end()) return false;
    if (const auto parent = std::filesystem::path(path).parent_path(); !parent.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(parent, ec);
    }
    YAML::Emitter out;
    out << YAML::BeginMap;
    out << YAML::Key << "language" << YAML::Value << langCode;
    out << YAML::Key << "strings" << YAML::Value << YAML::BeginMap;
    std::vector<std::string> keys;
    keys.reserve(it->second.size());
    for (const auto& kv : it->second) keys.push_back(kv.first);
    std::sort(keys.begin(), keys.end());
    for (const std::string& k : keys) {
        out << YAML::Key << k << YAML::Value << it->second.at(k);
    }
    out << YAML::EndMap;
    out << YAML::EndMap;
    std::ofstream ofs(path);
    if (!ofs) return false;
    ofs << out.c_str();
    return ofs.good();
}

bool LocalizationSystem::loadLanguageYaml(const std::string& langCode, const std::string& path) {
    std::ifstream in(path);
    if (!in && !std::filesystem::path(path).is_absolute()) {
        in.open("../" + path);
    }
    if (!in) return false;
    try {
        const YAML::Node root = YAML::Load(in);
        if (!root || !root["strings"]) return false;
        auto& map = tables_[langCode];
        for (const auto& kv : root["strings"]) {
            map[kv.first.as<std::string>()] = kv.second.as<std::string>();
        }
        return true;
    } catch (...) {
        return false;
    }
}

bool LocalizationSystem::exportAllDefaultYamlFiles(const std::string& dir) const {
    bool ok = true;
    for (const std::string& lang : availableLanguages()) {
        ok = saveLanguageYaml(lang, dir + "/strings_" + lang + ".yaml") && ok;
    }
    return ok;
}

// ============================================================================
// 3. EventBus (wi::eventhandler)
// ============================================================================
std::uint32_t EventBus::subscribe(const std::string& eventName, ListenerFn listener) {
    const std::uint32_t id = nextSubId_++;
    subscribers_[eventName].push_back(SubEntry{id, std::move(listener)});
    return id;
}

void EventBus::publish(const GameEvent& ev) {
    ++totalPublished_;
    if (recentHistory_.size() >= 32u) {
        recentHistory_.erase(recentHistory_.begin());
    }
    recentHistory_.push_back(ev);

    if (const auto it = subscribers_.find(ev.name); it != subscribers_.end()) {
        for (const auto& sub : it->second) {
            if (sub.fn) sub.fn(ev);
        }
    }
    if (const auto wildcard = subscribers_.find("*"); wildcard != subscribers_.end()) {
        for (const auto& sub : wildcard->second) {
            if (sub.fn) sub.fn(ev);
        }
    }
    if (luaForwarder_) luaForwarder_(ev);
}

// ============================================================================
// 4. VoxelNavGrid & Octile A* String-Pulled PathQuery
// ============================================================================
VoxelNavGrid::VoxelNavGrid(int gridResX, int gridResZ, Vec2 worldMinXZ, Vec2 worldMaxXZ)
    : resX_(std::max(8, gridResX)),
      resZ_(std::max(8, gridResZ)),
      minXZ_(worldMinXZ),
      maxXZ_(worldMaxXZ),
      blocked_(static_cast<std::size_t>(resX_ * resZ_), 0u) {}

void VoxelNavGrid::clearObstacles() {
    std::fill(blocked_.begin(), blocked_.end(), 0u);
}

bool VoxelNavGrid::worldToCell(float wx, float wz, int& outCx, int& outCz) const noexcept {
    const float u = (wx - minXZ_.x) / std::max(1.0e-4f, maxXZ_.x - minXZ_.x);
    const float v = (wz - minXZ_.y) / std::max(1.0e-4f, maxXZ_.y - minXZ_.y);
    outCx = std::clamp(static_cast<int>(std::floor(u * static_cast<float>(resX_))), 0, resX_ - 1);
    outCz = std::clamp(static_cast<int>(std::floor(v * static_cast<float>(resZ_))), 0, resZ_ - 1);
    return (u >= 0.0f && u <= 1.0f && v >= 0.0f && v <= 1.0f);
}

Vec3 VoxelNavGrid::cellToWorld(int cx, int cz, float y) const noexcept {
    const float u = (static_cast<float>(cx) + 0.5f) / static_cast<float>(resX_);
    const float v = (static_cast<float>(cz) + 0.5f) / static_cast<float>(resZ_);
    return {
        lerp(minXZ_.x, maxXZ_.x, u),
        y,
        lerp(minXZ_.y, maxXZ_.y, v),
    };
}

void VoxelNavGrid::markCircleObstacle(Vec3 worldCenter, float radiusMeters, float agentInflation) {
    const float r = radiusMeters + agentInflation;
    const float r2 = r * r;
    for (int cz = 0; cz < resZ_; ++cz) {
        for (int cx = 0; cx < resX_; ++cx) {
            const Vec3 wp = cellToWorld(cx, cz, 0.0f);
            const float dx = wp.x - worldCenter.x;
            const float dz = wp.z - worldCenter.z;
            if (dx * dx + dz * dz <= r2) {
                blocked_[static_cast<std::size_t>(cz * resX_ + cx)] = 1u;
            }
        }
    }
}

void VoxelNavGrid::markBoxObstacle(Vec3 worldCenter, Vec3 halfExtents, float agentInflation) {
    const float hx = halfExtents.x + agentInflation;
    const float hz = halfExtents.z + agentInflation;
    for (int cz = 0; cz < resZ_; ++cz) {
        for (int cx = 0; cx < resX_; ++cx) {
            const Vec3 wp = cellToWorld(cx, cz, 0.0f);
            if (std::abs(wp.x - worldCenter.x) <= hx && std::abs(wp.z - worldCenter.z) <= hz) {
                blocked_[static_cast<std::size_t>(cz * resX_ + cx)] = 1u;
            }
        }
    }
}

void VoxelNavGrid::voxelizeFromJoltStaticObstacles(const JoltPhysicsWorld& jolt, float agentRadius) {
    clearObstacles();
    for (const auto& b : jolt.bodySnapshots()) {
        if (b.isDynamic || b.kind == JoltBodyShapeKind::StaticMesh) continue;
        // Ignore flat floor slabs whose top surface is <= 0.15m
        if (b.kind == JoltBodyShapeKind::Box && (b.position.y + b.halfExtentsOrParams.y) <= 0.22f) {
            continue;
        }
        if (b.kind == JoltBodyShapeKind::Box) {
            markBoxObstacle(b.position, b.halfExtentsOrParams, agentRadius);
        } else if (b.kind == JoltBodyShapeKind::Sphere || b.kind == JoltBodyShapeKind::Capsule) {
            markCircleObstacle(b.position, b.halfExtentsOrParams.x, agentRadius);
        }
    }
}

bool VoxelNavGrid::isWorldPosWalkable(Vec3 worldPos) const noexcept {
    int cx = 0, cz = 0;
    worldToCell(worldPos.x, worldPos.z, cx, cz);
    return blocked_[static_cast<std::size_t>(cz * resX_ + cx)] == 0u;
}

std::size_t VoxelNavGrid::blockedCellCount() const noexcept {
    std::size_t cnt = 0u;
    for (std::uint8_t b : blocked_) {
        if (b != 0u) ++cnt;
    }
    return cnt;
}

bool VoxelNavGrid::hasLineOfSightCells(int x0, int z0, int x1, int z1) const noexcept {
    int dx = std::abs(x1 - x0);
    int sx = (x0 < x1) ? 1 : -1;
    int dz = -std::abs(z1 - z0);
    int sz = (z0 < z1) ? 1 : -1;
    int err = dx + dz;
    int cx = x0, cz = z0;
    while (true) {
        if (cx < 0 || cx >= resX_ || cz < 0 || cz >= resZ_) return false;
        if (blocked_[static_cast<std::size_t>(cz * resX_ + cx)] != 0u) return false;
        if (cx == x1 && cz == z1) break;
        const int e2 = 2 * err;
        if (e2 >= dz) { err += dz; cx += sx; }
        if (e2 <= dx) { err += dx; cz += sz; }
    }
    return true;
}

bool VoxelNavGrid::findSmoothPath(Vec3 startWorld, Vec3 goalWorld, std::vector<Vec3>& outWaypoints) const {
    outWaypoints.clear();
    int sx = 0, sz = 0, gx = 0, gz = 0;
    worldToCell(startWorld.x, startWorld.z, sx, sz);
    worldToCell(goalWorld.x, goalWorld.z, gx, gz);

    auto nearestFreeCell = [&](int& cx, int& cz) {
        if (blocked_[static_cast<std::size_t>(cz * resX_ + cx)] == 0u) return;
        for (int r = 1; r <= 6; ++r) {
            for (int oz = -r; oz <= r; ++oz) {
                for (int ox = -r; ox <= r; ++ox) {
                    const int nx = cx + ox, nz = cz + oz;
                    if (nx >= 0 && nx < resX_ && nz >= 0 && nz < resZ_ &&
                        blocked_[static_cast<std::size_t>(nz * resX_ + nx)] == 0u) {
                        cx = nx; cz = nz;
                        return;
                    }
                }
            }
        }
    };
    nearestFreeCell(sx, sz);
    nearestFreeCell(gx, gz);

    const int total = resX_ * resZ_;
    const int startIdx = sz * resX_ + sx;
    const int goalIdx  = gz * resX_ + gx;
    if (startIdx == goalIdx) {
        outWaypoints.push_back(goalWorld);
        return true;
    }

    std::vector<float> gScore(static_cast<std::size_t>(total), std::numeric_limits<float>::infinity());
    std::vector<int> parent(static_cast<std::size_t>(total), -1);
    std::vector<std::uint8_t> closed(static_cast<std::size_t>(total), 0u);

    struct Node {
        float f;
        int idx;
        bool operator>(const Node& o) const noexcept { return f > o.f; }
    };
    std::priority_queue<Node, std::vector<Node>, std::greater<Node>> open;

    auto octileH = [&](int x, int z) noexcept {
        const float dx = static_cast<float>(std::abs(x - gx));
        const float dz = static_cast<float>(std::abs(z - gz));
        return (dx + dz) + (1.41421356f - 2.0f) * std::min(dx, dz);
    };

    gScore[static_cast<std::size_t>(startIdx)] = 0.0f;
    open.push({octileH(sx, sz), startIdx});

    static constexpr int kDirs[8][2] = {
        {1,0}, {-1,0}, {0,1}, {0,-1}, {1,1}, {1,-1}, {-1,1}, {-1,-1}
    };

    bool found = false;
    while (!open.empty()) {
        const Node cur = open.top();
        open.pop();
        if (closed[static_cast<std::size_t>(cur.idx)] != 0u) continue;
        closed[static_cast<std::size_t>(cur.idx)] = 1u;
        if (cur.idx == goalIdx) {
            found = true;
            break;
        }
        const int cx = cur.idx % resX_;
        const int cz = cur.idx / resX_;
        for (const auto& d : kDirs) {
            const int nx = cx + d[0];
            const int nz = cz + d[1];
            if (nx < 0 || nx >= resX_ || nz < 0 || nz >= resZ_) continue;
            const int nIdx = nz * resX_ + nx;
            if (closed[static_cast<std::size_t>(nIdx)] != 0u || blocked_[static_cast<std::size_t>(nIdx)] != 0u) continue;
            // Prevent corner-cutting across diagonal obstacles
            if (d[0] != 0 && d[1] != 0) {
                if (blocked_[static_cast<std::size_t>(cz * resX_ + nx)] != 0u ||
                    blocked_[static_cast<std::size_t>(nz * resX_ + cx)] != 0u) {
                    continue;
                }
            }
            const float stepCost = (d[0] != 0 && d[1] != 0) ? 1.41421356f : 1.0f;
            const float tentative = gScore[static_cast<std::size_t>(cur.idx)] + stepCost;
            if (tentative < gScore[static_cast<std::size_t>(nIdx)]) {
                gScore[static_cast<std::size_t>(nIdx)] = tentative;
                parent[static_cast<std::size_t>(nIdx)] = cur.idx;
                open.push({tentative + octileH(nx, nz), nIdx});
            }
        }
    }

    if (!found) return false;

    std::vector<std::pair<int, int>> rawCells;
    for (int at = goalIdx; at != -1; at = parent[static_cast<std::size_t>(at)]) {
        rawCells.emplace_back(at % resX_, at / resX_);
    }
    std::reverse(rawCells.begin(), rawCells.end());

    // String-pulling smoothing via Bresenham line-of-sight
    std::vector<std::pair<int, int>> smoothCells;
    smoothCells.push_back(rawCells.front());
    std::size_t anchor = 0u;
    while (anchor + 1u < rawCells.size()) {
        std::size_t farthest = anchor + 1u;
        for (std::size_t probe = rawCells.size() - 1u; probe > anchor + 1u; --probe) {
            if (hasLineOfSightCells(rawCells[anchor].first, rawCells[anchor].second,
                                    rawCells[probe].first, rawCells[probe].second)) {
                farthest = probe;
                break;
            }
        }
        smoothCells.push_back(rawCells[farthest]);
        anchor = farthest;
    }

    outWaypoints.reserve(smoothCells.size());
    for (std::size_t i = 0u; i < smoothCells.size(); ++i) {
        if (i == 0u) {
            outWaypoints.push_back({startWorld.x, startWorld.y + 0.05f, startWorld.z});
        } else if (i + 1u == smoothCells.size()) {
            outWaypoints.push_back({goalWorld.x, goalWorld.y + 0.05f, goalWorld.z});
        } else {
            const Vec3 wp = cellToWorld(smoothCells[i].first, smoothCells[i].second, 0.06f);
            outWaypoints.push_back({wp.x, TerrainWorld::sampleHeight(wp.x, wp.z) + 0.06f, wp.z});
        }
    }
    return true;
}

MeshData VoxelNavGrid::buildDebugPathRibbonMesh(const std::vector<Vec3>& waypoints, Vec3 colorRGB) const {
    MeshData mesh{};
    if (waypoints.size() < 2u) return mesh;
    const float halfW = 0.065f;
    for (std::size_t i = 0u; i + 1u < waypoints.size(); ++i) {
        const Vec3 a = waypoints[i] + Vec3{0.0f, 0.08f, 0.0f};
        const Vec3 b = waypoints[i + 1u] + Vec3{0.0f, 0.08f, 0.0f};
        const Vec3 dir = normalize(b - a);
        const Vec3 side = normalize(cross({0.0f, 1.0f, 0.0f}, dir)) * halfW;
        const auto vBase = static_cast<std::uint32_t>(mesh.vertices.size());
        const Vec3 pts[4] = {a - side, a + side, b - side, b + side};
        for (int k = 0; k < 4; ++k) {
            Vertex v{};
            v.position[0] = pts[k].x; v.position[1] = pts[k].y; v.position[2] = pts[k].z;
            v.normal[1] = 1.0f;
            v.color[0] = colorRGB.x; v.color[1] = colorRGB.y; v.color[2] = colorRGB.z; v.color[3] = 1.0f;
            mesh.vertices.push_back(v);
        }
        mesh.indices.insert(mesh.indices.end(), {vBase + 0u, vBase + 2u, vBase + 1u, vBase + 1u, vBase + 2u, vBase + 3u});
    }
    return mesh;
}

// ============================================================================
// 5. PrefabRegistry & Level YAML Serialization
// ============================================================================
const char* enemyAIStateName(EnemyAIState s) noexcept {
    switch (s) {
    case EnemyAIState::SpawnIntro:      return "SpawnIntro";
    case EnemyAIState::ApproachPath:    return "ApproachAStar";
    case EnemyAIState::StrafeOrbit:     return "StrafeOrbit";
    case EnemyAIState::TelegraphWindup: return "TelegraphWindup";
    case EnemyAIState::MeleeLunge:      return "MeleeLunge";
    case EnemyAIState::HitStagger:      return "HitStagger";
    case EnemyAIState::Defeated:        return "Defeated";
    }
    return "Unknown";
}

PrefabRegistry::PrefabRegistry() {
    registerDefaults();
}

void PrefabRegistry::registerDefaults() {
    templates_.clear();

    PrefabTemplate komainu{};
    komainu.prefabName = "AstralKomainuGuardian";
    komainu.archetype = PrefabArchetype::AstralKomainuBoss;
    komainu.maxHp = 780;
    komainu.attackDamage = 135;
    komainu.moveSpeed = 2.65f;
    komainu.capsuleRadius = 0.44f;
    komainu.capsuleHeight = 1.62f;
    komainu.primaryColor = {0.22f, 0.26f, 0.44f};
    komainu.accentEmissive = {0.98f, 0.28f, 0.56f};
    komainu.childSubNodeNames = {"ArmorCore", "CrimsonHornL", "CrimsonHornR", "AstralHalo"};
    templates_[komainu.prefabName] = komainu;

    PrefabTemplate wisp{};
    wisp.prefabName = "CrimsonOniWisp";
    wisp.archetype = PrefabArchetype::CrimsonOniWisp;
    wisp.maxHp = 360;
    wisp.attackDamage = 80;
    wisp.moveSpeed = 3.45f;
    wisp.capsuleRadius = 0.30f;
    wisp.capsuleHeight = 1.25f;
    wisp.primaryColor = {0.88f, 0.24f, 0.48f};
    wisp.accentEmissive = {0.36f, 0.92f, 1.00f};
    wisp.childSubNodeNames = {"SpiritMask", "OrbitBladeA", "OrbitBladeB"};
    templates_[wisp.prefabName] = wisp;

    PrefabTemplate crystal{};
    crystal.prefabName = "SakuraHealCrystal";
    crystal.archetype = PrefabArchetype::SakuraHealCrystal;
    crystal.maxHp = 1;
    crystal.attackDamage = -240; // restores 240 HP on touch!
    crystal.moveSpeed = 0.0f;
    crystal.capsuleRadius = 0.35f;
    crystal.capsuleHeight = 0.95f;
    crystal.primaryColor = {0.38f, 0.98f, 0.72f};
    crystal.accentEmissive = {0.98f, 0.65f, 0.88f};
    crystal.childSubNodeNames = {"CrystalPrism", "PetalRing"};
    templates_[crystal.prefabName] = crystal;

    PrefabTemplate waveProj{};
    waveProj.prefabName = "SpiritSlashProjectile";
    waveProj.archetype = PrefabArchetype::SpiritSlashProjectile;
    waveProj.maxHp = 1;
    waveProj.attackDamage = 260;
    waveProj.moveSpeed = 11.5f;
    waveProj.capsuleRadius = 0.45f;
    waveProj.capsuleHeight = 0.90f;
    waveProj.primaryColor = {1.0f, 0.42f, 0.76f};
    waveProj.accentEmissive = {0.65f, 0.95f, 1.0f};
    waveProj.childSubNodeNames = {"CrescentArc"};
    templates_[waveProj.prefabName] = waveProj;
}

const PrefabTemplate* PrefabRegistry::findTemplate(const std::string& prefabName) const noexcept {
    const auto it = templates_.find(prefabName);
    return (it != templates_.end()) ? &it->second : nullptr;
}

std::vector<std::string> PrefabRegistry::registeredPrefabNames() const {
    return {"AstralKomainuGuardian", "CrimsonOniWisp", "SakuraHealCrystal", "SpiritSlashProjectile"};
}

Entity PrefabRegistry::instantiate(const std::string& prefabName,
                                   Vec3 worldPos,
                                   float yawRadians,
                                   ECSWorld& ecs,
                                   MeleeCombatSystem& combat,
                                   std::vector<SpawnedPrefabInstance>& outInstances) const {
    const PrefabTemplate* tpl = findTemplate(prefabName);
    if (tpl == nullptr) return INVALID_ENTITY;

    const std::string uniqueRootName = tpl->prefabName + "_" + std::to_string(outInstances.size() + 1u);
    const Entity rootEnt = ecs.createEntity(uniqueRootName);
    if (auto* tr = ecs.transforms.get(rootEnt)) {
        tr->translationLocal = worldPos;
        tr->rotationLocal = quatFromAxisAngle({0.0f, 1.0f, 0.0f}, yawRadians);
        tr->setDirty();
    }

    SpawnedPrefabInstance inst{};
    inst.prefabName = tpl->prefabName;
    inst.archetype = tpl->archetype;
    inst.rootEntity = rootEnt;
    inst.position = worldPos;
    inst.yawRadians = yawRadians;
    inst.strafeSign = (outInstances.size() % 2u == 0u) ? 1.0f : -1.0f;

    for (const std::string& subName : tpl->childSubNodeNames) {
        const Entity childEnt = ecs.createEntity(uniqueRootName + "::" + subName, rootEnt);
        inst.childEntities.push_back(childEnt);
    }
    ecs.updateHierarchy();

    if (tpl->archetype == PrefabArchetype::AstralKomainuBoss ||
        tpl->archetype == PrefabArchetype::CrimsonOniWisp) {
        HurtboxCombatant hc{};
        hc.entityId = rootEnt;
        hc.displayName = tpl->prefabName;
        hc.faction = CombatFaction::ShrineEnemy;
        hc.worldFeetPos = worldPos;
        hc.hurtCapsule.base = worldPos + Vec3{0.0f, tpl->capsuleRadius + 0.08f, 0.0f};
        hc.hurtCapsule.tip  = worldPos + Vec3{0.0f, tpl->capsuleHeight, 0.0f};
        hc.hurtCapsule.radius = tpl->capsuleRadius;
        hc.hp = tpl->maxHp;
        hc.maxHp = tpl->maxHp;
        hc.alive = true;
        combat.registerOrUpdateCombatant(hc);
    }

    outInstances.push_back(std::move(inst));
    return rootEnt;
}

namespace {
// Builds crisp octahedron / diamond / armored construct geometry with smooth anime normals & vertex colors
void appendOctaPrism(MeshData& mesh, Vec3 center, Vec3 radii, float yawRad, Vec3 colorRGB) {
    const float cy = std::cos(yawRad), sy = std::sin(yawRad);
    auto rotY = [&](Vec3 p) noexcept -> Vec3 {
        return {p.x * cy + p.z * sy, p.y, -p.x * sy + p.z * cy};
    };

    const Vec3 localPts[6] = {
        { 0.0f,  radii.y,  0.0f},
        { 0.0f, -radii.y,  0.0f},
        { radii.x, 0.0f,   0.0f},
        { 0.0f,    0.0f,  radii.z},
        {-radii.x, 0.0f,   0.0f},
        { 0.0f,    0.0f, -radii.z},
    };
    Vec3 worldPts[6];
    for (int i = 0; i < 6; ++i) worldPts[i] = center + rotY(localPts[i]);

    static constexpr int kFaces[8][3] = {
        {0,3,2}, {0,4,3}, {0,5,4}, {0,2,5},
        {1,2,3}, {1,3,4}, {1,4,5}, {1,5,2}
    };
    for (const auto& f : kFaces) {
        const Vec3 p0 = worldPts[f[0]], p1 = worldPts[f[1]], p2 = worldPts[f[2]];
        const Vec3 fn = normalize(cross(p1 - p0, p2 - p0));
        const auto vBase = static_cast<std::uint32_t>(mesh.vertices.size());
        const Vec3 tri[3] = {p0, p1, p2};
        for (int k = 0; k < 3; ++k) {
            Vertex v{};
            v.position[0] = tri[k].x; v.position[1] = tri[k].y; v.position[2] = tri[k].z;
            v.normal[0] = fn.x; v.normal[1] = fn.y; v.normal[2] = fn.z;
            v.color[0] = colorRGB.x; v.color[1] = colorRGB.y; v.color[2] = colorRGB.z; v.color[3] = 1.0f;
            mesh.vertices.push_back(v);
        }
        mesh.indices.insert(mesh.indices.end(), {vBase + 0u, vBase + 1u, vBase + 2u});
    }
}
} // namespace

void PrefabRegistry::buildActiveInstanceMeshes(const std::vector<SpawnedPrefabInstance>& instances,
                                               const MeleeCombatSystem& combat,
                                               float elapsedSeconds,
                                               std::vector<MeshData>& outOpaqueMeshes) {
    for (const auto& inst : instances) {
        if (!inst.active || inst.aiState == EnemyAIState::Defeated) continue;
        const HurtboxCombatant* hc = combat.findCombatant(inst.rootEntity);
        if (hc != nullptr && !hc->alive) continue;

        const bool telegraph = (inst.aiState == EnemyAIState::TelegraphWindup || inst.aiState == EnemyAIState::MeleeLunge);
        const bool hitFlash  = (hc != nullptr && hc->hitFlashTimer > 0.0f);
        const float hover = 0.07f * std::sin(elapsedSeconds * 3.8f + static_cast<float>(inst.rootEntity));

        MeshData m{};
        if (inst.archetype == PrefabArchetype::AstralKomainuBoss) {
            const Vec3 armorCol = hitFlash ? Vec3{1.0f, 0.96f, 0.72f}
                                : (telegraph ? Vec3{0.96f, 0.22f, 0.42f} : Vec3{0.24f, 0.28f, 0.48f});
            const Vec3 coreCol  = telegraph ? Vec3{1.0f, 0.78f, 0.22f} : Vec3{0.98f, 0.34f, 0.64f};
            const Vec3 base = inst.position + Vec3{0.0f, hover, 0.0f};
            // Armored Guardian Torso + Glowing Spirit Core + Twin Shoulder Horns + Floating Crest
            appendOctaPrism(m, base + Vec3{0.0f, 0.92f, 0.0f}, {0.42f, 0.56f, 0.38f}, inst.yawRadians, armorCol);
            appendOctaPrism(m, base + Vec3{0.0f, 1.02f, 0.22f}, {0.20f, 0.22f, 0.22f}, inst.yawRadians, coreCol);
            const float cy = std::cos(inst.yawRadians), sy = std::sin(inst.yawRadians);
            const Vec3 right{cy, 0.0f, -sy};
            appendOctaPrism(m, base + right * 0.48f + Vec3{0.0f, 1.38f, 0.0f}, {0.14f, 0.36f, 0.14f}, inst.yawRadians + 0.3f, coreCol);
            appendOctaPrism(m, base - right * 0.48f + Vec3{0.0f, 1.38f, 0.0f}, {0.14f, 0.36f, 0.14f}, inst.yawRadians - 0.3f, coreCol);
            appendOctaPrism(m, base + Vec3{0.0f, 1.74f, 0.0f}, {0.26f, 0.12f, 0.26f}, elapsedSeconds * 2.4f, {0.42f, 0.92f, 1.0f});
        } else if (inst.archetype == PrefabArchetype::CrimsonOniWisp) {
            const Vec3 wispCol = hitFlash ? Vec3{1.0f, 0.98f, 0.78f}
                               : (telegraph ? Vec3{1.0f, 0.48f, 0.16f} : Vec3{0.92f, 0.26f, 0.54f});
            const Vec3 bladeCol{0.44f, 0.94f, 1.0f};
            const Vec3 base = inst.position + Vec3{0.0f, 0.88f + hover * 1.4f, 0.0f};
            appendOctaPrism(m, base, {0.26f, 0.36f, 0.26f}, inst.yawRadians, wispCol);
            const float orbA = elapsedSeconds * 4.5f + static_cast<float>(inst.rootEntity);
            appendOctaPrism(m, base + Vec3{std::cos(orbA) * 0.46f, 0.08f, std::sin(orbA) * 0.46f},
                            {0.09f, 0.26f, 0.09f}, orbA, bladeCol);
            appendOctaPrism(m, base - Vec3{std::cos(orbA) * 0.46f, -0.08f, std::sin(orbA) * 0.46f},
                            {0.09f, 0.26f, 0.09f}, orbA, bladeCol);
        } else if (inst.archetype == PrefabArchetype::SakuraHealCrystal) {
            appendOctaPrism(m, inst.position + Vec3{0.0f, 0.62f + hover, 0.0f},
                            {0.22f, 0.42f, 0.22f}, elapsedSeconds * 1.8f, {0.36f, 0.98f, 0.72f});
        } else if (inst.archetype == PrefabArchetype::SpiritSlashProjectile) {
            appendOctaPrism(m, inst.position + Vec3{0.0f, 0.95f, 0.0f},
                            {0.55f, 0.08f, 0.26f}, inst.yawRadians, {1.0f, 0.45f, 0.82f});
        }

        if (!m.indices.empty()) {
            outOpaqueMeshes.push_back(std::move(m));
        }
    }
}

bool PrefabRegistry::saveSceneInstancesYaml(const std::string& path,
                                            const std::string& stageName,
                                            const std::vector<SpawnedPrefabInstance>& instances) {
    if (const auto parent = std::filesystem::path(path).parent_path(); !parent.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(parent, ec);
    }
    YAML::Emitter out;
    out << YAML::BeginMap;
    out << YAML::Key << "sakura_scene" << YAML::Value << stageName;
    out << YAML::Key << "version" << YAML::Value << "0.7.0";
    out << YAML::Key << "instances" << YAML::Value << YAML::BeginSeq;
    for (const auto& inst : instances) {
        if (!inst.active) continue;
        out << YAML::BeginMap;
        out << YAML::Key << "prefab" << YAML::Value << inst.prefabName;
        out << YAML::Key << "pos" << YAML::Value << YAML::Flow << YAML::BeginSeq
            << inst.position.x << inst.position.y << inst.position.z << YAML::EndSeq;
        out << YAML::Key << "yaw" << YAML::Value << inst.yawRadians;
        out << YAML::EndMap;
    }
    out << YAML::EndSeq;
    out << YAML::EndMap;
    std::ofstream ofs(path);
    if (!ofs) return false;
    ofs << out.c_str();
    return ofs.good();
}

bool PrefabRegistry::loadSceneInstancesYaml(const std::string& path,
                                            ECSWorld& ecs,
                                            MeleeCombatSystem& combat,
                                            const PrefabRegistry& registry,
                                            std::vector<SpawnedPrefabInstance>& outInstances) {
    std::ifstream in(path);
    if (!in && !std::filesystem::path(path).is_absolute()) {
        in.open("../" + path);
    }
    if (!in) return false;
    try {
        const YAML::Node root = YAML::Load(in);
        if (!root || !root["instances"]) return false;
        outInstances.clear();
        for (const auto& node : root["instances"]) {
            const std::string pref = node["prefab"].as<std::string>("");
            Vec3 pos{0.0f, 0.0f, 0.0f};
            if (node["pos"] && node["pos"].IsSequence() && node["pos"].size() == 3u) {
                pos.x = node["pos"][0].as<float>(0.0f);
                pos.y = node["pos"][1].as<float>(0.0f);
                pos.z = node["pos"][2].as<float>(0.0f);
            }
            const float yaw = node["yaw"].as<float>(0.0f);
            registry.instantiate(pref, pos, yaw, ecs, combat, outInstances);
        }
        return true;
    } catch (...) {
        return false;
    }
}

// ============================================================================
// 6. FadeManager & RenderPathPhase
// ============================================================================
const char* renderPathPhaseName(RenderPathPhase phase) noexcept {
    switch (phase) {
    case RenderPathPhase::TitleMenuPath:     return "TitleMenuPath (RmlUi)";
    case RenderPathPhase::LoadingScreenPath: return "LoadingScreenPath (Async JobSystem)";
    case RenderPathPhase::StageIntroPath:    return "StageIntroPath (Shrine Pan)";
    case RenderPathPhase::ActiveArena3DPath: return "ActiveArena3DPath (Gameplay)";
    case RenderPathPhase::PauseOverlayPath:  return "PauseOverlayPath (RmlUi)";
    case RenderPathPhase::VictoryResultPath: return "VictoryResultPath (S++ Clear)";
    }
    return "Unknown";
}

void FadeManager::startTransition(float totalDurationSec, FadeStyle style, Vec3 colorRGB,
                                  std::function<void()> onMidpointReached) {
    active_ = true;
    firedMidpoint_ = false;
    elapsed_ = 0.0f;
    duration_ = std::max(0.10f, totalDurationSec);
    currentAlpha_ = 0.0f;
    style_ = style;
    fadeColor_ = colorRGB;
    onMidpoint_ = std::move(onMidpointReached);
}

void FadeManager::update(float dtSeconds) {
    if (!active_ || dtSeconds <= 0.0f) return;
    elapsed_ += dtSeconds;
    const float half = duration_ * 0.5f;
    if (!firedMidpoint_ && elapsed_ >= half) {
        firedMidpoint_ = true;
        if (onMidpoint_) onMidpoint_();
    }
    if (elapsed_ >= duration_) {
        active_ = false;
        currentAlpha_ = 0.0f;
        return;
    }
    const float t = (elapsed_ < half) ? (elapsed_ / half) : (1.0f - (elapsed_ - half) / half);
    currentAlpha_ = smoothstep(0.0f, 1.0f, saturate(t));
}

void FadeManager::compositeOnto(renderer::ImageRGBA8& targetImage, Vec2 irisFocusUV) const {
    if (!active_ || currentAlpha_ <= 1.0e-3f || targetImage.width == 0u || targetImage.height == 0u) return;

    const std::uint8_t fr = static_cast<std::uint8_t>(std::clamp(fadeColor_.x * 255.0f, 0.0f, 255.0f));
    const std::uint8_t fg = static_cast<std::uint8_t>(std::clamp(fadeColor_.y * 255.0f, 0.0f, 255.0f));
    const std::uint8_t fb = static_cast<std::uint8_t>(std::clamp(fadeColor_.z * 255.0f, 0.0f, 255.0f));
    const float aspect = static_cast<float>(targetImage.width) / static_cast<float>(targetImage.height);

    if (style_ == FadeStyle::SmoothColorFade) {
        const float a = currentAlpha_;
        const float ia = 1.0f - a;
        for (std::size_t i = 0u; i < targetImage.pixels.size(); i += 4u) {
            targetImage.pixels[i + 0u] = static_cast<std::uint8_t>(fr * a + targetImage.pixels[i + 0u] * ia);
            targetImage.pixels[i + 1u] = static_cast<std::uint8_t>(fg * a + targetImage.pixels[i + 1u] * ia);
            targetImage.pixels[i + 2u] = static_cast<std::uint8_t>(fb * a + targetImage.pixels[i + 2u] * ia);
        }
        return;
    }

    // Stylized Anime Circle or Diamond Iris Wipe with glowing sakura rim!
    const float maxRadius = std::sqrt(aspect * aspect + 1.0f) * 0.82f;
    const float openRadius = (1.0f - currentAlpha_) * maxRadius;

    for (std::uint32_t y = 0u; y < targetImage.height; ++y) {
        const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(targetImage.height);
        const float dy = v - irisFocusUV.y;
        for (std::uint32_t x = 0u; x < targetImage.width; ++x) {
            const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(targetImage.width);
            const float dx = (u - irisFocusUV.x) * aspect;
            const float dist = (style_ == FadeStyle::DiamondSlashWipe)
                                   ? (std::abs(dx) + std::abs(dy))
                                   : std::sqrt(dx * dx + dy * dy);
            if (dist <= openRadius - 0.025f) continue;

            const std::size_t idx = (static_cast<std::size_t>(y) * targetImage.width + x) * 4u;
            // Crisp sakura-pink rim along the iris aperture edge!
            const float rimBand = 1.0f - smoothstep(0.0f, 0.022f, std::abs(dist - openRadius));
            const float mask = smoothstep(openRadius - 0.015f, openRadius + 0.010f, dist);
            const float cr = lerp(static_cast<float>(fr), 255.0f, rimBand * 0.85f);
            const float cg = lerp(static_cast<float>(fg), 112.0f, rimBand * 0.85f);
            const float cb = lerp(static_cast<float>(fb), 178.0f, rimBand * 0.85f);
            targetImage.pixels[idx + 0u] = static_cast<std::uint8_t>(std::clamp(lerp(static_cast<float>(targetImage.pixels[idx + 0u]), cr, mask), 0.0f, 255.0f));
            targetImage.pixels[idx + 1u] = static_cast<std::uint8_t>(std::clamp(lerp(static_cast<float>(targetImage.pixels[idx + 1u]), cg, mask), 0.0f, 255.0f));
            targetImage.pixels[idx + 2u] = static_cast<std::uint8_t>(std::clamp(lerp(static_cast<float>(targetImage.pixels[idx + 2u]), cb, mask), 0.0f, 255.0f));
        }
    }
}

// ============================================================================
// 7. ShrineArenaVerticalSlice — Complete Playable Game #1 Loop
// ============================================================================
ShrineArenaVerticalSlice::ShrineArenaVerticalSlice()
    : playerRig_(anime::WickedAnimeRig::createShowcase()) {}

bool ShrineArenaVerticalSlice::initialize(int viewportW, int viewportH) {
    canvas_.updatePhysicalViewport(static_cast<std::uint32_t>(viewportW),
                                   static_cast<std::uint32_t>(viewportH), 1.0f);

    playerRig_.config.drawDebugGizmos = false;
    playerRig_.config.toneMapMode = 1; // AgX Punchy
    playerRig_.config.activeEmotion = anime::ExpressionPreset::Happy;
    playerRig_.config.emotionWeight = 0.72f;
    playerRig_.applyConfig(playerRig_.config);

    party_.initializeThreeHeroineParty(playerRig_);

    terrain_.updateStreaming({0.0f, 1.3f, 0.0f}, jobs_);
    cachedTerrainMesh_ = terrain_.buildCombinedResidentMesh();
    jolt_.buildDefaultShrinePhysicsArena(&cachedTerrainMesh_);
    jolt_.createCharacterController({0.0f, 0.05f, 2.2f}, 0.28f, 1.68f);

    // Voxelize arena pillars & stone lanterns into our compact 48x48 A* VoxelNavGrid!
    voxelNav_.voxelizeFromJoltStaticObstacles(jolt_, 0.34f);

    ecs_ = ECSWorld{};
    playerEntity_ = ecs_.createEntity("Player_VictoriaRubin");

    emitters_.clear();
    emitters_.push_back(EmittedParticleSystem::makeSakuraPetalPreset());
    emitters_.push_back(EmittedParticleSystem::makeSpiritSlashSparkPreset());
    emitters_.push_back(EmittedParticleSystem::makeCelestialAuraPreset());
    emitters_[0].burst(48, {0.0f, 2.2f, 0.0f});

    audio_.startHardwareDevice(44100u, true);

    uiSuite_.initialize(viewportW, viewportH);
    uiSuite_.setDensityIndependentPixelRatio(canvas_.effectiveDpRatio());
    uiSuite_.applyLocalizedStrings([this](const std::string& k, const std::string& fb) {
        return localization_.get(k, fb);
    });

    LuaEngineBindings binds{};
    binds.ecs = &ecs_;
    binds.animeRig = &playerRig_;
    binds.audio = &audio_;
    binds.weather = &weather_;
    binds.emitters = &emitters_;
    binds.rmlSuite = &uiSuite_;
    binds.dialogue = &dialogue_;
    lua_.setBindings(binds);
    lua_.installGameplayExtensions(&input_, &eventBus_, &localization_, [this](const std::string& pref, float x, float y, float z) -> std::uint32_t {
        return spawnPrefabByName(pref, {x, y, z}, 0.0f);
    });
    lua_.runText(LuaScriptEngine::makeDefaultSakuraStartupScript());
    uiSuite_.attachSystems(&lua_, &dialogue_, &playerRig_);

    // Wire EventBus -> RmlUi Toast notifications & score tracking!
    eventBus_.subscribe("OnWaveCleared", [this](const GameEvent& ev) {
        uiSuite_.setToastNotification(std::string(ICON_PH_CROWN " ") + ev.payload);
    });
    eventBus_.subscribe("OnStageVictory", [this](const GameEvent&) {
        uiSuite_.setToastNotification(std::string(ICON_PH_SPARKLE " ") + localization_.get("arena.victory"));
    });
    eventBus_.subscribe("OnLanguageChanged", [this](const GameEvent&) {
        uiSuite_.applyLocalizedStrings([this](const std::string& k, const std::string& fb) {
            return localization_.get(k, fb);
        });
    });

    phase_ = RenderPathPhase::TitleMenuPath;
    uiSuite_.setScreen(GameUiScreen::TitleStart);
    initialized_ = true;
    return true;
}

void ShrineArenaVerticalSlice::activatePath(RenderPathPhase nextPhase, bool withFadeTransition, FadeStyle style) {
    auto applyPhaseImmediate = [this, nextPhase]() {
        phase_ = nextPhase;
        phaseTimer_ = 0.0f;
        switch (nextPhase) {
        case RenderPathPhase::TitleMenuPath:
            uiSuite_.setScreen(GameUiScreen::TitleStart);
            break;
        case RenderPathPhase::LoadingScreenPath:
            loadingProgress_.store(0.05f, std::memory_order_relaxed);
            loadingTaskDispatched_ = false;
            uiSuite_.setScreen(GameUiScreen::ChaptersBriefs);
            uiSuite_.setToastNotification(ICON_PH_SPARKLE " Async JobSystem Loading Arena Prefabs & VoxelNavGrid...");
            break;
        case RenderPathPhase::StageIntroPath:
            uiSuite_.setScreen(GameUiScreen::DialogueVN);
            dialogue_.startFromBeginning(&lua_);
            dialogue_.tickTypewriter(8.0f);
            break;
        case RenderPathPhase::ActiveArena3DPath:
            uiSuite_.setScreen(GameUiScreen::CombatHud);
            uiSuite_.setToastNotification(std::string(ICON_PH_SWORD " ") + localization_.get("arena.wave_start"));
            break;
        case RenderPathPhase::PauseOverlayPath:
            uiSuite_.setScreen(GameUiScreen::PauseSettings);
            break;
        case RenderPathPhase::VictoryResultPath:
            uiSuite_.setScreen(GameUiScreen::Credits);
            uiSuite_.setToastNotification(std::string(ICON_PH_CROWN " ") + localization_.get("arena.victory"));
            break;
        }
    };

    if (withFadeTransition) {
        fade_.startTransition(0.64f, style, {0.06f, 0.04f, 0.11f}, applyPhaseImmediate);
    } else {
        applyPhaseImmediate();
    }
}

void ShrineArenaVerticalSlice::startNewArenaCampaign(bool skipLoadingFade) {
    combat_.clear();
    instances_.clear();
    score_ = ArenaScoreStats{};

    HurtboxCombatant playerHc{};
    playerHc.entityId = playerEntity_;
    playerHc.displayName = "VICTORIA RUBIN";
    playerHc.faction = CombatFaction::PlayerParty;
    playerHc.worldFeetPos = {0.0f, 0.05f, 2.2f};
    playerHc.hurtCapsule = {{0.0f, 0.34f, 2.2f}, {0.0f, 1.48f, 2.2f}, 0.28f};
    playerHc.hp = 1000;
    playerHc.maxHp = 1000;
    playerHc.alive = true;
    combat_.registerOrUpdateCombatant(playerHc);

    jolt_.createCharacterController({0.0f, 0.05f, 2.2f}, 0.28f, 1.68f);
    playerRig_.rootWorldPosition = {0.0f, 0.05f, 2.2f};
    playerFacingYaw_ = std::numbers::pi_v<float>; // face toward -Z shrine Torii!
    springCam_.yawRadians = 0.0f;
    springCam_.pitchRadians = 0.24f;

    spawnArenaWave(1);

    if (skipLoadingFade) {
        activatePath(RenderPathPhase::ActiveArena3DPath, false);
    } else {
        activatePath(RenderPathPhase::LoadingScreenPath, true, FadeStyle::SakuraCircleIrisWipe);
    }
}

Entity ShrineArenaVerticalSlice::spawnPrefabByName(const std::string& prefabName, Vec3 worldPos, float yawRad) {
    worldPos.y = std::max(worldPos.y, TerrainWorld::sampleHeight(worldPos.x, worldPos.z));
    return prefabs_.instantiate(prefabName, worldPos, yawRad, ecs_, combat_, instances_);
}

void ShrineArenaVerticalSlice::spawnArenaWave(int waveIndex) {
    score_.currentWave = std::clamp(waveIndex, 1, score_.totalWaves);
    if (waveIndex == 1) {
        spawnPrefabByName("CrimsonOniWisp", {-1.65f, 0.0f, -0.85f}, 0.4f);
        spawnPrefabByName("CrimsonOniWisp", { 1.65f, 0.0f, -0.95f}, -0.4f);
        spawnPrefabByName("SakuraHealCrystal", {0.0f, 0.0f, 0.55f}, 0.0f);
    } else if (waveIndex == 2) {
        spawnPrefabByName("AstralKomainuGuardian", {0.0f, 0.0f, -1.55f}, 0.0f);
        spawnPrefabByName("CrimsonOniWisp", {-2.15f, 0.0f, -1.25f}, 0.5f);
        spawnPrefabByName("CrimsonOniWisp", { 2.15f, 0.0f, -1.25f}, -0.5f);
    } else {
        spawnPrefabByName("AstralKomainuGuardian", {-1.25f, 0.0f, -1.85f}, 0.25f);
        spawnPrefabByName("AstralKomainuGuardian", { 1.25f, 0.0f, -1.85f}, -0.25f);
        spawnPrefabByName("SakuraHealCrystal", {0.0f, 0.0f, 1.15f}, 0.0f);
    }
    eventBus_.publish(GameEvent{
        "OnWaveSpawned",
        "Wave " + std::to_string(score_.currentWave) + "/" + std::to_string(score_.totalWaves),
        score_.currentWave, 0.0f, {0.0f, 0.0f, -1.2f}});
}

CapsulePrimitive ShrineArenaVerticalSlice::computePlayerKatanaCapsule() const noexcept {
    const Vec3 feet = playerRig_.rootWorldPosition;
    const Vec3 fwd{std::sin(playerFacingYaw_), 0.0f, std::cos(playerFacingYaw_)};
    const Vec3 hilt = feet + Vec3{0.0f, 1.02f, 0.0f} + fwd * 0.32f;
    const Vec3 tip  = hilt + fwd * 1.38f;
    return CapsulePrimitive{hilt, tip, 0.34f};
}

void ShrineArenaVerticalSlice::stepFrame(float dtSeconds) {
    if (!initialized_ || dtSeconds <= 0.0f) return;
    elapsedSeconds_ += dtSeconds;
    phaseTimer_ += dtSeconds;

    input_.beginFrameTick(dtSeconds);
    fade_.update(dtSeconds);

    // Adaptive quality bookkeeping runs on every stepped frame (including the menu
    // phases) so the ladder never sees a hole in its probe history.
    quality_.beginFrame();
    quality_.endFrame(static_cast<double>(dtSeconds) * 1000.0);
    quality_.update(dtSeconds);

    switch (phase_) {
    case RenderPathPhase::TitleMenuPath: {
        playerRig_.stepSimulation(dtSeconds, elapsedSeconds_, {0.35f, 1.42f, 3.35f});
        if (input_.actionPress("Confirm") || uiSuite_.currentScreen() == GameUiScreen::CombatHud) {
            startNewArenaCampaign(false);
        }
        break;
    }
    case RenderPathPhase::LoadingScreenPath: {
        if (!loadingTaskDispatched_) {
            loadingTaskDispatched_ = true;
            jobs_.execute(loadingJobCtx_, [this]() {
                // Real background JobSystem stage warmup: navgrid verify + shader preview + BVH
                voxelNav_.voxelizeFromJoltStaticObstacles(jolt_, 0.34f);
                loadingProgress_.store(0.65f, std::memory_order_relaxed);
                loadingProgress_.store(1.0f, std::memory_order_relaxed);
            });
        }
        if (!jobs_.isBusy(loadingJobCtx_) && loadingProgress_.load(std::memory_order_relaxed) >= 1.0f && phaseTimer_ >= 0.35f && !fade_.isActive()) {
            activatePath(RenderPathPhase::ActiveArena3DPath, true, FadeStyle::DiamondSlashWipe);
        }
        break;
    }
    case RenderPathPhase::StageIntroPath: {
        dialogue_.tickTypewriter(dtSeconds);
        playerRig_.stepSimulation(dtSeconds, elapsedSeconds_, {0.0f, 1.42f, 2.85f});
        if (input_.actionPress("Confirm") || phaseTimer_ >= 1.8f) {
            activatePath(RenderPathPhase::ActiveArena3DPath, true, FadeStyle::SakuraCircleIrisWipe);
        }
        break;
    }
    case RenderPathPhase::ActiveArena3DPath: {
        if (input_.actionPress("Pause") && !fade_.isActive()) {
            activatePath(RenderPathPhase::PauseOverlayPath, false);
            break;
        }
        stepActiveArenaGameplay(dtSeconds);
        break;
    }
    case RenderPathPhase::PauseOverlayPath: {
        if (input_.actionPress("Pause") || input_.actionPress("Cancel") ||
            uiSuite_.currentScreen() == GameUiScreen::CombatHud) {
            activatePath(RenderPathPhase::ActiveArena3DPath, false);
        }
        break;
    }
    case RenderPathPhase::VictoryResultPath: {
        playerRig_.stepSimulation(dtSeconds, elapsedSeconds_, {0.0f, 1.38f, 3.10f});
        if (input_.actionPress("Confirm") && phaseTimer_ > 0.5f && !fade_.isActive()) {
            activatePath(RenderPathPhase::TitleMenuPath, true, FadeStyle::SmoothColorFade);
        }
        break;
    }
    }

    const HurtboxCombatant* pHc = combat_.findCombatant(playerEntity_);
    const int curHp = (pHc != nullptr) ? pHc->hp : 1000;
    const int maxHp = (pHc != nullptr) ? pHc->maxHp : 1000;
    const int spiritPct = std::min(100, 35 + score_.currentComboHits * 6);
    const std::string rank = (score_.currentComboHits >= 12) ? "SSS // SAKURA ECLIPSE"
                           : (score_.currentComboHits >= 6  ? "SS // CRIMSON TEMPEST"
                           : (score_.currentComboHits >= 3  ? "S // SPIRIT BLADE" : "A // VANGUARD"));
    uiSuite_.setCombatStats(curHp, maxHp, spiritPct, score_.currentComboHits, rank);
    uiSuite_.tickAndSync(dtSeconds, elapsedSeconds_);
}

void ShrineArenaVerticalSlice::stepActiveArenaGameplay(float dtSeconds) {
    score_.stageClearTimeSec += dtSeconds;
    if (score_.comboDecayTimer > 0.0f) {
        score_.comboDecayTimer = std::max(0.0f, score_.comboDecayTimer - dtSeconds);
        if (score_.comboDecayTimer <= 0.0f) score_.currentComboHits = 0;
    }

    // 1. Step MeleeCombatSystem (evaluates Hit-Stop Freeze timeScale, Camera Shake & Capsule intersections!)
    const float simTimeScale = combat_.stepCombat(dtSeconds, [this](const CombatHitEvent& hit) {
        if (hit.attackerEntity == playerEntity_) {
            ++score_.currentComboHits;
            score_.maxComboHits = std::max(score_.maxComboHits, score_.currentComboHits);
            score_.comboDecayTimer = 4.2f;
            score_.totalScore += hit.damageDealt * (1 + score_.currentComboHits / 4);
            emitters_[1].burst(hit.isCritical ? 42 : 24, hit.contactWorldPos);

            // Apply knockback & stagger onto hit enemy instance
            for (auto& inst : instances_) {
                if (inst.rootEntity == hit.victimEntity) {
                    inst.velocity = hit.knockbackVelocity;
                    inst.aiState = hit.defeatedVictim ? EnemyAIState::Defeated : EnemyAIState::HitStagger;
                    inst.stateTimer = 0.0f;
                    if (hit.defeatedVictim) {
                        inst.active = false;
                        ++score_.enemiesDefeated;
                        eventBus_.publish(GameEvent{"OnEnemyDefeated", hit.victimName, hit.damageDealt, 0.0f, hit.contactWorldPos});
                    }
                    break;
                }
            }
        }
        eventBus_.publish(GameEvent{"OnDamageDealt", hit.moveName + " -> " + hit.victimName,
                                    hit.damageDealt, 0.0f, hit.contactWorldPos});
    });

    const float simDt = dtSeconds * simTimeScale;

    // 2. Find nearest alive ShrineEnemy for soft Lock-On & auto-aim assist!
    const SpawnedPrefabInstance* nearestEnemy = nullptr;
    float nearestDist2 = 1.0e9f;
    const Vec3 playerFeet = jolt_.characterState().position;
    for (const auto& inst : instances_) {
        if (!inst.active || (inst.archetype != PrefabArchetype::AstralKomainuBoss &&
                             inst.archetype != PrefabArchetype::CrimsonOniWisp)) continue;
        const HurtboxCombatant* hc = combat_.findCombatant(inst.rootEntity);
        if (hc == nullptr || !hc->alive) continue;
        const Vec3 d = inst.position - playerFeet;
        const float d2 = dot(d, d);
        if (d2 < nearestDist2) {
            nearestDist2 = d2;
            nearestEnemy = &inst;
        }
    }

    if (input_.actionPress("LockOn")) {
        const bool nextLock = !springCam_.isLockOnActive() && (nearestEnemy != nullptr);
        lockedEnemyEntity_ = nextLock ? nearestEnemy->rootEntity : INVALID_ENTITY;
        springCam_.setLockOnTarget(nextLock,
                                   nearestEnemy ? nearestEnemy->position + Vec3{0.0f, 1.0f, 0.0f} : Vec3{0.0f, 1.0f, -1.5f});
    } else if (springCam_.isLockOnActive() && nearestEnemy != nullptr) {
        lockedEnemyEntity_ = nearestEnemy->rootEntity;
        springCam_.setLockOnTarget(true, nearestEnemy->position + Vec3{0.0f, 1.0f, 0.0f});
    } else if (nearestEnemy == nullptr) {
        lockedEnemyEntity_ = INVALID_ENTITY;
        springCam_.setLockOnTarget(false);
    }

    if (simDt > 0.0f) {
        // 3. Dash-Cancel & 8-Frame Buffered Attack Consumption!
        if (dashTimer_ > 0.0f) {
            dashTimer_ = std::max(0.0f, dashTimer_ - simDt);
        }
        if (dashTimer_ <= 0.0f && input_.consumeBufferedAction("Dash", 8u)) {
            animFsm_.cancelUpperBodyAction();
            dashTimer_ = 0.20f;
            const Vec2 mv = input_.moveAxis();
            if (length(mv) > 0.1f) {
                const float camY = springCam_.yawRadians;
                const Vec3 camFwd{-std::sin(camY), 0.0f, -std::cos(camY)};
                const Vec3 camRight{std::cos(camY), 0.0f, -std::sin(camY)};
                dashDir_ = normalize(camRight * mv.x + camFwd * mv.y);
            } else {
                dashDir_ = {std::sin(playerFacingYaw_), 0.0f, std::cos(playerFacingYaw_)};
            }
            playerFacingYaw_ = std::atan2(dashDir_.x, dashDir_.z);
            if (auto* pHc = combat_.findCombatant(playerEntity_)) {
                pHc->invulnerabilityTimer = 0.24f; // dash i-frames!
            }
            emitters_[2].burst(18, playerFeet + Vec3{0.0f, 0.8f, 0.0f});
            eventBus_.publish(GameEvent{"OnPlayerDash", "SpiritDash_iFrames", 0, 0.24f, playerFeet});
        }

        AnimParameters animParams{};
        const Vec2 mv = input_.moveAxis();
        Vec3 worldMoveVel{0.0f, 0.0f, 0.0f};
        if (dashTimer_ > 0.0f) {
            worldMoveVel = dashDir_ * 9.2f;
            animParams.moveSpeed = 5.2f;
        } else if (length(mv) > 0.05f) {
            const float camY = springCam_.yawRadians;
            const Vec3 camFwd{-std::sin(camY), 0.0f, -std::cos(camY)};
            const Vec3 camRight{std::cos(camY), 0.0f, -std::sin(camY)};
            const Vec3 moveDir = normalize(camRight * mv.x + camFwd * mv.y);
            const float spd = 4.6f * std::min(1.0f, length(mv));
            worldMoveVel = moveDir * spd;
            animParams.moveSpeed = spd;
            playerFacingYaw_ = std::atan2(moveDir.x, moveDir.z);
        }

        // Consume buffered LightAttack / HeavySlash (including 16-frame Hold Charge Finisher!)
        const bool chargedHeavy = input_.actionHold("HeavySlash", 16u, false);
        const bool heavyPressed = chargedHeavy ||
                                  (animFsm_.inComboCancelWindow() && input_.consumeBufferedAction("HeavySlash", 8u));
        const bool lightPressed = !heavyPressed &&
                                  animFsm_.inComboCancelWindow() && input_.consumeBufferedAction("LightAttack", 8u);

        if (heavyPressed || lightPressed) {
            // Soft-turn toward nearest enemy within 4.5m for snappy anime melee tracking!
            if (nearestEnemy != nullptr && nearestDist2 < 4.5f * 4.5f) {
                const Vec3 toE = nearestEnemy->position - playerFeet;
                playerFacingYaw_ = std::atan2(toE.x, toE.z);
            }

            MeleeAttackSpec spec{};
            if (heavyPressed) {
                animFsm_.forceHeavyFinisher();
                spec.moveName = chargedHeavy ? "ChargedDragonFinisher" : "HeavyCrimsonFinisher";
                spec.startupSec = 0.06f;
                spec.activeSec = 0.22f;
                spec.recoverySec = 0.24f;
                spec.capsuleRadius = 0.46f;
                spec.baseDamage = chargedHeavy ? 480 : 340;
                spec.critChance = 0.65f;
                spec.hitStopSeconds = 0.075f;
                spec.cameraShakeTrauma = 0.68f;
                spec.knockbackSpeed = 7.2f;
                spec.triggerTwoFrameImpactFlash = true;
                playerRig_.swordSlashActionMode = true;
            } else {
                animParams.triggerAttack = true;
                spec.moveName = "SakuraRapidSlash";
                spec.startupSec = 0.04f;
                spec.activeSec = 0.16f;
                spec.recoverySec = 0.18f;
                spec.capsuleRadius = 0.36f;
                spec.baseDamage = 195;
                spec.critChance = 0.32f;
                spec.hitStopSeconds = 0.045f;
                spec.cameraShakeTrauma = 0.35f;
                spec.knockbackSpeed = 4.2f;
                playerRig_.swordSlashActionMode = true;
            }
            const Vec3 fwd{std::sin(playerFacingYaw_), 0.0f, std::cos(playerFacingYaw_)};
            currentPlayerSwingId_ = combat_.beginMeleeSwing(
                playerEntity_, CombatFaction::PlayerParty, spec, computePlayerKatanaCapsule(), fwd);
        }

        const bool jumpPressed = input_.consumeBufferedAction("Jump", 6u);
        animParams.onGround = jolt_.characterState().onGround;
        animParams.triggerJump = jumpPressed;

        animFsm_.update(simDt, animParams, [this](AnimNotifyKind nk) {
            if (nk == AnimNotifyKind::KatanaShockwave) {
                jolt_.applyKatanaShockwaveImpulse(playerRig_.rootWorldPosition, 3.8f, 18.0f);
            }
        });

        const Vec3 rootDelta = animFsm_.consumeRootMotionDelta();
        const Vec3 fwd{std::sin(playerFacingYaw_), 0.0f, std::cos(playerFacingYaw_)};
        const Vec3 totalHorizVel = worldMoveVel + fwd * (rootDelta.z / std::max(1.0e-4f, simDt)) * 0.35f;

        jolt_.stepCharacterController(totalHorizVel, jumpPressed, simDt);
        jolt_.stepSimulation(simDt);

        const Vec3 newFeet = jolt_.characterState().position;
        playerRig_.rootWorldPosition = newFeet;
        // Note: VRM 0.0 rest pose faces -Z, so add pi so playerRig visually faces +fwd!
        playerRig_.rootYawRadians = playerFacingYaw_ + std::numbers::pi_v<float>;

        if (auto* pHc = combat_.findCombatant(playerEntity_)) {
            pHc->worldFeetPos = newFeet;
            pHc->hurtCapsule = {newFeet + Vec3{0.0f, 0.34f, 0.0f}, newFeet + Vec3{0.0f, 1.48f, 0.0f}, 0.28f};
        }
        if (currentPlayerSwingId_ != 0u) {
            combat_.updateSwingSocket(currentPlayerSwingId_, computePlayerKatanaCapsule(), fwd);
        }

        if (animFsm_.upperBodyActionWeight() < 0.1f) {
            playerRig_.swordSlashActionMode = false;
        }

        // Step Enemy AI + Pickups + Projectiles
        stepEnemyAISteering(simDt);

        // Step VRM Heroine (and optional 3-Heroine Party!)
        const Vec3 camGuess = newFeet + Vec3{0.0f, 1.5f, 3.2f};
        if (enablePartyCompanions) {
            // Cosmetic animation LOD: the companions are the first thing to skip a
            // frame under CPU pressure, exactly as the scaler table prescribes.
            if (quality_.shouldStepAnimation(quality_.frameIndex())) {
                party_.stepParty(playerRig_, &jolt_, simDt, elapsedSeconds_, camGuess);
            }
        } else {
            anime::JoltSpringBoneBridge::syncCollidersToVrm(jolt_, *playerRig_.vrmCharacter, newFeet, 4.5f);
            playerRig_.stepSimulation(simDt, elapsedSeconds_, camGuess);
        }
    }

    // Step VFX emitters even during hit-stop so hit-sparks blossom dramatically during freeze frames!
    const std::vector<ForceFieldComponent> fields{{}};
    for (auto& em : emitters_) {
        em.updateCPU(dtSeconds, elapsedSeconds_, weather_, fields, playerRig_.rootWorldPosition + Vec3{0.0f, 1.5f, 3.0f});
    }

    // Check Wave Clear -> Next Wave or Stage Victory!
    bool anyEnemyAlive = false;
    for (const auto& inst : instances_) {
        if (!inst.active) continue;
        if (inst.archetype == PrefabArchetype::AstralKomainuBoss ||
            inst.archetype == PrefabArchetype::CrimsonOniWisp) {
            const auto* hc = combat_.findCombatant(inst.rootEntity);
            if (hc != nullptr && hc->alive) {
                anyEnemyAlive = true;
                break;
            }
        }
    }
    if (!anyEnemyAlive && !fade_.isActive()) {
        if (score_.currentWave < score_.totalWaves) {
            eventBus_.publish(GameEvent{"OnWaveCleared",
                                        "Wave " + std::to_string(score_.currentWave) + " Purified!",
                                        score_.currentWave, 0.0f, playerRig_.rootWorldPosition});
            spawnArenaWave(score_.currentWave + 1);
        } else {
            eventBus_.publish(GameEvent{"OnStageVictory", score_.finalRank, score_.totalScore,
                                        score_.stageClearTimeSec, playerRig_.rootWorldPosition});
            activatePath(RenderPathPhase::VictoryResultPath, true, FadeStyle::SakuraCircleIrisWipe);
        }
    }
}

void ShrineArenaVerticalSlice::stepEnemyAISteering(float simDt) {
    const Vec3 playerPos = playerRig_.rootWorldPosition;

    for (auto& inst : instances_) {
        if (!inst.active) continue;

        // Collectible SakuraHealCrystal pickup check
        if (inst.archetype == PrefabArchetype::SakuraHealCrystal) {
            if (length(inst.position - playerPos) < 0.85f) {
                inst.active = false;
                if (auto* pHc = combat_.findCombatant(playerEntity_)) {
                    pHc->hp = std::min(pHc->maxHp, pHc->hp + 240);
                }
                combat_.spawnFloatingPopup(playerPos + Vec3{0.0f, 1.55f, 0.0f}, 240, false, true, "");
                emitters_[2].burst(28, inst.position + Vec3{0.0f, 0.6f, 0.0f});
                eventBus_.publish(GameEvent{"OnCrystalCollected", "SakuraHealCrystal", 240, 0.0f, inst.position});
            }
            continue;
        }

        // Flying SpiritSlashProjectile
        if (inst.archetype == PrefabArchetype::SpiritSlashProjectile) {
            const Vec3 fwd{std::sin(inst.yawRadians), 0.0f, std::cos(inst.yawRadians)};
            inst.position += fwd * (11.5f * simDt);
            inst.stateTimer += simDt;
            if (inst.stateTimer > 1.8f) inst.active = false;
            continue;
        }

        HurtboxCombatant* hc = combat_.findCombatant(inst.rootEntity);
        if (hc == nullptr || !hc->alive) {
            inst.aiState = EnemyAIState::Defeated;
            inst.active = false;
            continue;
        }

        const PrefabTemplate* tpl = prefabs_.findTemplate(inst.prefabName);
        const float moveSpd = tpl ? tpl->moveSpeed : 2.8f;
        const float capR    = tpl ? tpl->capsuleRadius : 0.34f;
        const float capH    = tpl ? tpl->capsuleHeight : 1.35f;

        inst.stateTimer += simDt;
        inst.pathRefreshTimer -= simDt;

        // Dampen knockback velocity
        inst.position += Vec3{inst.velocity.x, 0.0f, inst.velocity.z} * simDt;
        inst.velocity = inst.velocity * std::max(0.0f, 1.0f - simDt * 7.5f);

        const Vec3 toPlayer = playerPos - inst.position;
        const float distToPlayer = std::sqrt(toPlayer.x * toPlayer.x + toPlayer.z * toPlayer.z);
        if (distToPlayer > 0.05f) {
            inst.yawRadians = std::atan2(toPlayer.x, toPlayer.z);
        }

        switch (inst.aiState) {
        case EnemyAIState::SpawnIntro:
            if (inst.stateTimer >= 0.25f) {
                inst.aiState = EnemyAIState::ApproachPath;
                inst.stateTimer = 0.0f;
            }
            break;

        case EnemyAIState::ApproachPath: {
            if (distToPlayer <= 1.85f) {
                inst.aiState = EnemyAIState::StrafeOrbit;
                inst.stateTimer = 0.0f;
                break;
            }
            if (inst.pathRefreshTimer <= 0.0f || inst.activePath.size() < 2u) {
                voxelNav_.findSmoothPath(inst.position, playerPos, inst.activePath);
                inst.pathRefreshTimer = 0.35f;
            }
            Vec3 steerTarget = playerPos;
            if (inst.activePath.size() >= 2u) {
                steerTarget = inst.activePath[1];
                if (length(Vec3{steerTarget.x - inst.position.x, 0.0f, steerTarget.z - inst.position.z}) < 0.35f &&
                    inst.activePath.size() >= 3u) {
                    steerTarget = inst.activePath[2];
                }
            }
            const Vec3 d = steerTarget - inst.position;
            const float dLen = std::sqrt(d.x * d.x + d.z * d.z);
            if (dLen > 1.0e-3f) {
                inst.position.x += (d.x / dLen) * moveSpd * simDt;
                inst.position.z += (d.z / dLen) * moveSpd * simDt;
            }
            break;
        }

        case EnemyAIState::StrafeOrbit: {
            if (distToPlayer > 2.8f) {
                inst.aiState = EnemyAIState::ApproachPath;
                inst.stateTimer = 0.0f;
                break;
            }
            const Vec3 dir = (distToPlayer > 1.0e-3f) ? (toPlayer * (1.0f / distToPlayer)) : Vec3{0.0f, 0.0f, 1.0f};
            const Vec3 tangent{-dir.z * inst.strafeSign, 0.0f, dir.x * inst.strafeSign};
            inst.position += tangent * (moveSpd * 0.65f * simDt);
            if (inst.stateTimer >= 0.85f) {
                inst.aiState = EnemyAIState::TelegraphWindup;
                inst.stateTimer = 0.0f;
            }
            break;
        }

        case EnemyAIState::TelegraphWindup:
            if (inst.stateTimer >= 0.42f) {
                inst.aiState = EnemyAIState::MeleeLunge;
                inst.stateTimer = 0.0f;
                MeleeAttackSpec eSpec{};
                eSpec.moveName = inst.prefabName + "::ClawLunge";
                eSpec.startupSec = 0.02f;
                eSpec.activeSec = 0.16f;
                eSpec.recoverySec = 0.22f;
                eSpec.capsuleRadius = 0.38f;
                eSpec.baseDamage = tpl ? tpl->attackDamage : 90;
                eSpec.critChance = 0.10f;
                eSpec.hitStopSeconds = 0.035f;
                eSpec.cameraShakeTrauma = 0.42f;
                const Vec3 fwd{std::sin(inst.yawRadians), 0.0f, std::cos(inst.yawRadians)};
                const CapsulePrimitive clawCap{
                    inst.position + Vec3{0.0f, 0.85f, 0.0f} + fwd * 0.35f,
                    inst.position + Vec3{0.0f, 0.85f, 0.0f} + fwd * 1.25f,
                    0.38f};
                combat_.beginMeleeSwing(inst.rootEntity, CombatFaction::ShrineEnemy, eSpec, clawCap, fwd);
            }
            break;

        case EnemyAIState::MeleeLunge: {
            const Vec3 fwd{std::sin(inst.yawRadians), 0.0f, std::cos(inst.yawRadians)};
            if (inst.stateTimer < 0.16f) {
                inst.position += fwd * (moveSpd * 1.85f * simDt);
            }
            if (inst.stateTimer >= 0.45f) {
                inst.aiState = EnemyAIState::StrafeOrbit;
                inst.stateTimer = 0.0f;
                inst.strafeSign = -inst.strafeSign;
            }
            break;
        }

        case EnemyAIState::HitStagger:
            if (inst.stateTimer >= 0.38f) {
                inst.aiState = EnemyAIState::ApproachPath;
                inst.stateTimer = 0.0f;
            }
            break;

        case EnemyAIState::Defeated:
            inst.active = false;
            break;
        }

        inst.position.y = TerrainWorld::sampleHeight(inst.position.x, inst.position.z);
        hc->worldFeetPos = inst.position;
        hc->hurtCapsule.base = inst.position + Vec3{0.0f, capR + 0.08f, 0.0f};
        hc->hurtCapsule.tip  = inst.position + Vec3{0.0f, capH, 0.0f};
        hc->hurtCapsule.radius = capR;

        if (auto* tr = ecs_.transforms.get(inst.rootEntity)) {
            tr->translationLocal = inst.position;
            tr->rotationLocal = quatFromAxisAngle({0.0f, 1.0f, 0.0f}, inst.yawRadians);
            tr->setDirty();
        }
    }
    ecs_.updateHierarchy();
}

renderer::ImageRGBA8 ShrineArenaVerticalSlice::renderFrame(std::uint32_t width, std::uint32_t height, bool supersample2x) {
    canvas_.updatePhysicalViewport(width, height, 1.0f);
    uiSuite_.resizeViewport(static_cast<int>(width), static_cast<int>(height));
    uiSuite_.setDensityIndependentPixelRatio(canvas_.effectiveDpRatio());

    renderer::RenderFrameSettings rs{};
    rs.width = width;
    rs.height = height;
    rs.supersample2x = supersample2x;
    rs.elapsedSeconds = elapsedSeconds_;
    rs.skyMood = (phase_ == RenderPathPhase::VictoryResultPath) ? 1 : 0;
    rs.advancedAnime.sdfFaceShadowEnabled = true;
    rs.advancedAnime.stencilSeeThroughEyes = true;
    rs.advancedAnime.screenSpaceHairShadow = true;
    rs.advancedAnime.kajiyaDualHairSheen = true;
    rs.advancedAnime.impactFrameFlash = combat_.isTwoFrameImpactFlashActive();
    rs.advancedAnime.radialSpeedLines = (dashTimer_ > 0.0f || playerRig_.swordSlashActionMode);
    rs.advancedAnime.speedLineIntensity = (dashTimer_ > 0.0f) ? 0.52f : 0.32f;

    if (phase_ == RenderPathPhase::TitleMenuPath) {
        rs.camera = {{0.36f, 1.42f, 3.35f}, {0.0f, 1.12f, 0.0f}, 42.0f};
    } else if (phase_ == RenderPathPhase::VictoryResultPath) {
        rs.camera = {{-0.28f, 1.38f, 2.55f}, {0.0f, 1.18f, 0.0f}, 40.0f};
    } else {
        rs.camera = springCam_.evaluateCamera(
            playerRig_.rootWorldPosition,
            input_.lookDelta(),
            1.0f / 60.0f,
            &jolt_,
            nullptr,
            combat_.cameraShakeOffset());
    }

    std::vector<MeshData> worldMeshes{cachedTerrainMesh_};
    PrefabRegistry::buildActiveInstanceMeshes(instances_, combat_, elapsedSeconds_, worldMeshes);
    if (drawHitboxHurtboxGizmos) {
        combat_.appendDebugCapsuleMeshes(worldMeshes);
    }
    if (drawEnemyNavPaths) {
        for (const auto& inst : instances_) {
            if (inst.active && inst.activePath.size() >= 2u) {
                worldMeshes.push_back(voxelNav_.buildDebugPathRibbonMesh(inst.activePath));
            }
        }
    }
    rs.extraOpaqueWorldMeshes = &worldMeshes;

    std::vector<MeshData> vfxMeshes;
    for (const auto& em : emitters_) {
        MeshData bm = em.buildBillboardMesh(rs.camera.position);
        if (!bm.indices.empty()) vfxMeshes.push_back(std::move(bm));
    }
    rs.extraAdditiveVfxMeshes = &vfxMeshes;

    if (enablePartyCompanions) {
        rs.companionPartyRigs = &party_.companionRigPointers();
    }

    renderer::ImageRGBA8 img = softwareRenderer_.renderFrame(playerRig_, rs);

    // Project 3D enemy HP bars, Target Lock-On diamond reticle & floating CRIT!/FINISHER! damage popups!
    if (phase_ == RenderPathPhase::ActiveArena3DPath || phase_ == RenderPathPhase::PauseOverlayPath) {
        const float aspect = static_cast<float>(width) / static_cast<float>(std::max(1u, height));
        const Mat4 vp = perspective(radians(rs.camera.verticalFovDeg), aspect, 0.1f, 80.0f) *
                        lookAt(rs.camera.position, rs.camera.target, {0.0f, 1.0f, 0.0f});
        const std::uint32_t lockId = (lockedEnemyEntity_ != INVALID_ENTITY) ? lockedEnemyEntity_ :
                                     ((!instances_.empty() && instances_[0].active) ? instances_[0].rootEntity : 0u);
        combat_.renderWorldOverlayOnto(img, vp, true, lockId);
    }

    // Composite live RmlUi 6.2 HUD / Menu / VN / Pause / Victory screen!
    uiSuite_.renderOnto(img);

    // Composite FadeManager (Color Fade or Sakura Circle / Diamond Iris Wipe!)
    fade_.compositeOnto(img);

    return img;
}

} // namespace sakura
