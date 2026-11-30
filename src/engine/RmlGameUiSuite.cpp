#include "sakura/engine/RmlGameUiSuite.hpp"
#include "sakura/editor/PhosphorIcons.hpp"
#include "sakura/engine/LuaScripting.hpp"

#include <RmlUi/Core.h>
#include <RmlUi/Core/DataModelHandle.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace sakura {

namespace {
const char* expressionLabel(anime::ExpressionPreset p) noexcept {
    switch (p) {
    case anime::ExpressionPreset::Happy:     return ICON_PH_SPARKLE " Happy";
    case anime::ExpressionPreset::Angry:     return ICON_PH_FLAME " Angry";
    case anime::ExpressionPreset::Sad:       return ICON_PH_MOON " Sad";
    case anime::ExpressionPreset::Relaxed:   return ICON_PH_FLOWER_LOTUS " Relaxed";
    case anime::ExpressionPreset::Surprised: return ICON_PH_LIGHTNING " Surprised";
    default:                                 return ICON_PH_STAR_FOUR " Neutral";
    }
}
} // namespace

struct RmlGameUiSuite::Impl {
    Rml::Context* context{nullptr};
    Rml::ElementDocument* document{nullptr};
    Rml::DataModelHandle modelHandle{};
    std::string contextName;
    std::string dbYamlPath{"assets/config/game_ui_suite.yaml"};

    LuaScriptEngine* lua{nullptr};
    DialogueGraphSystem* dialogue{nullptr};
    anime::WickedAnimeRig* rig{nullptr};

    GameSuiteDatabase db{GameSuiteDatabase::createDefault()};
    GameUiScreen activeScreen{GameUiScreen::CombatHud};
    std::size_t selectedChapter{0u};
    anime::ExpressionPreset activeExpr{anime::ExpressionPreset::Happy};

    // Animated Combat HUD backing state
    int hp{840};
    int maxHp{1000};
    float hpTrailPercent{96.0f}; // white/gold trailing damage bar smoothly decays toward current hp%
    int spirit{88};
    int comboHits{18};
    Rml::String comboRank{"SSS // SAKURA ECLIPSE"};
    float toastTimer{0.0f};
    std::uint32_t luaDispatchedCount{0u};
    bool exitConfirmedFlag{false};

    // Bound RmlUi DataModel variables
    int screenId{0};
    Rml::String navBrand{ICON_PH_FLOWER_LOTUS " SAKURA CHRONICLES // v0.6.0"};
    Rml::String lblNavTitle{ICON_PH_CROWN " Title"};
    Rml::String lblNavChapters{ICON_PH_BOOK_OPEN " Chapters"};
    Rml::String lblNavInventory{ICON_PH_BACKPACK " Character"};
    Rml::String lblNavDialogue{ICON_PH_CHAT_CIRCLE_DOTS " Dialogue"};
    Rml::String lblNavSettings{ICON_PH_SLIDERS_HORIZONTAL " Settings"};
    Rml::String lblNavCredits{ICON_PH_STAR_FOUR " Credits"};
    Rml::String lblNavHud{ICON_PH_SWORD " HUD"};
    Rml::String lblNavExit{ICON_PH_POWER " Exit"};

    bool showToast{false}; // only true once a real message arrives (see setToastNotification)
    Rml::String toastMessage{ICON_PH_SPARKLE " Lua 5.4 <-> RmlUi 6.2 Two-Way DataModel Active"};

    Rml::String heroineName{ICON_PH_SWORD " VICTORIA RUBIN"};
    Rml::String heroineExprBadge{ICON_PH_SPARKLE " Happy"};
    Rml::String hpFillPct{"84%"};
    Rml::String hpTrailPct{"96%"};
    Rml::String spiritFillPct{"88%"};
    int totalAtk{420};
    int totalDef{210};
    int totalSpirit{168};

    Rml::String gameTitle{"SAKURA SHRINE CHRONICLES"};
    Rml::String versionBadge{"SakuraEngine v0.10.0 // Vulkan 1.3 + VMA + BC7"};
    Rml::String btnStartGame{ICON_PH_PLAY "  START NEW SHRINE CHRONICLE"};
    Rml::String btnOpenChapters{ICON_PH_BOOK_OPEN "  CHAPTERS & MISSION BRIEFS"};
    Rml::String btnOpenInventory{ICON_PH_BACKPACK "  CHARACTER, RELICS & EXPRESSIONS"};
    Rml::String btnOpenDialogue{ICON_PH_CHAT_CIRCLE_DOTS "  VISUAL-NOVEL BRANCHING DIALOGUE"};
    Rml::String btnOpenSettings{ICON_PH_SLIDERS_HORIZONTAL "  GRAPHICS & AUDIO SETTINGS"};
    Rml::String btnOpenCredits{ICON_PH_CROWN "  STUDIO & ARCHITECTURE CREDITS"};
    Rml::String btnOpenExit{ICON_PH_SIGN_OUT "  EXIT TO DESKTOP"};

    Rml::String hdrChapters{ICON_PH_BOOK_OPEN " CHAPTER SELECT & TACTICAL MISSION BRIEFS"};
    Rml::String chCode{"ACT I // CH.01"};
    Rml::String chTitle{"Vermilion Torii Highlands"};
    Rml::String chSubtitle{"Awakening of the Crimson Spirit Blade"};
    Rml::String chBoss{"Astral Komainu (Lv.48)"};
    Rml::String chWeather{"Sakura Twilight // Wind 1.8 m/s"};
    Rml::String chReward{"+1,800 Spirit Crysts | Celestial Hairpin"};
    Rml::String chObjective{"Purify the three Torii wards and stabilize the Dragon Vein leyline."};

    Rml::String hdrSettings{ICON_PH_SLIDERS_HORIZONTAL " PAUSE & GRAPHICS / AUDIO SETTINGS"};
    Rml::String optBindless{"ON"};
    Rml::String optCsm{"ON (4 Splits)"};
    Rml::String optDdgi{"ON (256 Probes)"};
    Rml::String optVrs{"ON (16x16)"};
    Rml::String optHdr10{"SDR sRGB"};
    Rml::String optTonemap{"AgX Punchy"};
    int volMaster{92};
    int volBgm{78};
    int volVoice{96};
    int volSfx{85};

    Rml::String hdrInventory{ICON_PH_BACKPACK " CHARACTER, RELIC LOADOUT & VRM EXPRESSIONS"};
    Rml::String eq0{"EQUIPPED"};
    Rml::String eq1{"STANDBY"};
    Rml::String eq2{"STANDBY"};
    Rml::String eq3{"EQUIPPED"};
    Rml::String eq4{"EQUIPPED"};

    bool vnHasChoices{false};
    int vnChoiceCount{0};
    Rml::String vnChoice0{};
    Rml::String vnChoice1{};
    Rml::String vnChoice2{};
    Rml::String vnSpeaker{"VICTORIA RUBIN"};
    Rml::String vnRole{"Crimson Shrine Vanguard"};
    Rml::String vnAffectionBadge{ICON_PH_HEART " Bond Lv.12"};
    // Shown when no DialogueGraphSystem is attached (standalone suite preview / captures).
    Rml::String vnText{
        "\"The torii gate answers only to those who still remember the shrine's name. "
        "Say it with me, and the vermilion path will open.\""};
    Rml::String dialogueGraphName{"Shrine_Chronicles_Act1_Branching"};

    Rml::String hdrCredits{ICON_PH_CROWN " SAKURA ENGINE v0.10.0 // ARCHITECTURE CREDITS"};
    Rml::String hdrExit{ICON_PH_WARNING_DIAMOND " CONFIRM SHRINE CHRONICLE EXIT"};

    RmlUiRenderStats lastStats{};

    ~Impl() {
        if (context != nullptr) {
            if (modelHandle) {
                context->RemoveDataModel("sakura_suite");
            }
            Rml::RemoveContext(contextName);
            context = nullptr;
        }
    }

    void refreshDerivedFields() {
        screenId = static_cast<int>(activeScreen);
        gameTitle = db.gameTitle;
        versionBadge = db.versionBadge;
        heroineExprBadge = expressionLabel(activeExpr);

        const float targetHpPct = 100.0f * static_cast<float>(std::clamp(hp, 0, std::max(1, maxHp))) /
                                  static_cast<float>(std::max(1, maxHp));
        hpFillPct = std::to_string(static_cast<int>(std::round(targetHpPct))) + "%";
        hpTrailPct = std::to_string(static_cast<int>(std::round(std::max(targetHpPct, hpTrailPercent)))) + "%";
        spiritFillPct = std::to_string(std::clamp(spirit, 0, 100)) + "%";

        // Chapters
        if (!db.chapters.empty()) {
            const auto& ch = db.chapters[std::min(selectedChapter, db.chapters.size() - 1u)];
            chCode = ch.chapterCode;
            chTitle = ch.title;
            chSubtitle = ch.subtitle;
            chBoss = ch.bossIntel;
            chWeather = ch.weatherTime;
            chReward = ch.clearReward;
            chObjective = ch.objectiveBrief;
        }

        // Settings
        optBindless = db.settings.vulkan13Bindless ? (ICON_PH_CHECK_CIRCLE " ENABLED") : "DISABLED";
        optCsm      = db.settings.fourCascadeCSM ? (ICON_PH_CHECK_CIRCLE " 4-CASCADE") : "OFF";
        optDdgi     = db.settings.ddgiIrradianceProbes ? (ICON_PH_CHECK_CIRCLE " 256 PROBES") : "OFF";
        optVrs      = db.settings.adaptiveVRS ? (ICON_PH_CHECK_CIRCLE " 16x16 TILE") : "1x1 FULL";
        optHdr10    = db.settings.hdr10ST2084PQ ? (ICON_PH_SUN " HDR10 1000n") : "SDR sRGB";
        optTonemap  = (db.settings.toneMapperIndex == 0) ? "ACES Filmic"
                    : (db.settings.toneMapperIndex == 1) ? "AgX Anime"
                                                         : "ST.2084 PQ";
        volMaster = db.settings.masterVolume;
        volBgm    = db.settings.bgmVolume;
        volVoice  = db.settings.voiceVolume;
        volSfx    = db.settings.sfxVolume;

        // Inventory totals
        int atk = 200, def = 84, sp = 85;
        auto eqLabel = [&](std::size_t idx) -> Rml::String {
            if (idx >= db.inventory.size()) return "N/A";
            return db.inventory[idx].equipped ? (ICON_PH_CHECK_CIRCLE " EQUIPPED") : "EQUIP";
        };
        for (const auto& it : db.inventory) {
            if (it.equipped) {
                atk += it.attackBonus;
                def += it.defenseBonus;
                sp  += it.spiritBonus;
            }
        }
        totalAtk = atk;
        totalDef = def;
        totalSpirit = sp;
        eq0 = eqLabel(0u);
        eq1 = eqLabel(1u);
        eq2 = eqLabel(2u);
        eq3 = eqLabel(3u);
        eq4 = eqLabel(4u);

        // Visual-Novel Branching Dialogue sync
        if (dialogue != nullptr) {
            dialogueGraphName = dialogue->graphTitle;
            const ActiveDialogueView v = dialogue->currentView();
            vnAffectionBadge = Rml::String(ICON_PH_HEART " Victoria Bond: ") + std::to_string(v.victoriaAffection);
            if (v.active) {
                vnSpeaker = ICON_PH_CHAT_CIRCLE_DOTS " " + v.speaker;
                vnRole = v.speakerRole;
                vnText = v.visibleText;
                vnHasChoices = v.waitingForChoice && !v.availableChoices.empty();
                vnChoiceCount = static_cast<int>(v.availableChoices.size());
                vnChoice0 = (vnChoiceCount >= 1) ? (ICON_PH_CARET_RIGHT " " + v.availableChoices[0]) : "";
                vnChoice1 = (vnChoiceCount >= 2) ? (ICON_PH_CARET_RIGHT " " + v.availableChoices[1]) : "";
                vnChoice2 = (vnChoiceCount >= 3) ? (ICON_PH_CARET_RIGHT " " + v.availableChoices[2]) : "";
            } else {
                vnHasChoices = false;
                vnChoiceCount = 0;
                vnText = "\"All shrine branches resolved! Click here to replay the branching chronicle.\"";
            }
        }
    }
};

RmlGameUiSuite::RmlGameUiSuite() : impl_(std::make_unique<Impl>()) {}
RmlGameUiSuite::~RmlGameUiSuite() = default;

const char* RmlGameUiSuite::screenName(GameUiScreen s) noexcept {
    switch (s) {
    case GameUiScreen::CombatHud:          return "CombatHud";
    case GameUiScreen::TitleStart:         return "TitleStart";
    case GameUiScreen::ChaptersBriefs:     return "ChaptersBriefs";
    case GameUiScreen::PauseSettings:      return "PauseSettings";
    case GameUiScreen::CharacterInventory: return "CharacterInventory";
    case GameUiScreen::DialogueVN:         return "DialogueVN";
    case GameUiScreen::Credits:            return "Credits";
    case GameUiScreen::ExitConfirm:        return "ExitConfirm";
    }
    return "CombatHud";
}

bool RmlGameUiSuite::initialize(int width, int height, const std::string& suiteRmlPath, const std::string& gameDbYamlPath) {
    if (!RmlUiSystem::ensureGlobalRuntimeInitialized(0.0)) return false;

    impl_->dbYamlPath = gameDbYamlPath;
    if (std::filesystem::exists(gameDbYamlPath)) {
        YamlAssetSerializer::loadGameDatabaseFile(gameDbYamlPath, impl_->db);
    } else {
        impl_->db = GameSuiteDatabase::createDefault();
        YamlAssetSerializer::saveGameDatabaseFile(gameDbYamlPath, impl_->db);
    }

    if (impl_->context != nullptr) {
        if (impl_->modelHandle) impl_->context->RemoveDataModel("sakura_suite");
        Rml::RemoveContext(impl_->contextName);
        impl_->context = nullptr;
    }

    impl_->contextName = "sakura_suite_ctx_" + std::to_string(RmlUiSystem::nextContextId());
    impl_->context = Rml::CreateContext(impl_->contextName, Rml::Vector2i(std::max(64, width), std::max(64, height)));
    if (impl_->context == nullptr) return false;

    if (Rml::DataModelConstructor ctor = impl_->context->CreateDataModel("sakura_suite")) {
        ctor.Bind("screen_id",          &impl_->screenId);
        ctor.Bind("nav_brand",          &impl_->navBrand);
        ctor.Bind("lbl_nav_title",      &impl_->lblNavTitle);
        ctor.Bind("lbl_nav_chapters",   &impl_->lblNavChapters);
        ctor.Bind("lbl_nav_inventory",  &impl_->lblNavInventory);
        ctor.Bind("lbl_nav_dialogue",   &impl_->lblNavDialogue);
        ctor.Bind("lbl_nav_settings",   &impl_->lblNavSettings);
        ctor.Bind("lbl_nav_credits",    &impl_->lblNavCredits);
        ctor.Bind("lbl_nav_hud",        &impl_->lblNavHud);
        ctor.Bind("lbl_nav_exit",       &impl_->lblNavExit);

        ctor.Bind("show_toast",         &impl_->showToast);
        ctor.Bind("toast_message",      &impl_->toastMessage);

        ctor.Bind("heroine_name",       &impl_->heroineName);
        ctor.Bind("heroine_expr_badge", &impl_->heroineExprBadge);
        ctor.Bind("hp",                 &impl_->hp);
        ctor.Bind("max_hp",             &impl_->maxHp);
        ctor.Bind("hp_fill_pct",        &impl_->hpFillPct);
        ctor.Bind("hp_trail_pct",       &impl_->hpTrailPct);
        ctor.Bind("spirit",             &impl_->spirit);
        ctor.Bind("spirit_fill_pct",    &impl_->spiritFillPct);
        ctor.Bind("combo_hits",         &impl_->comboHits);
        ctor.Bind("combo_rank",         &impl_->comboRank);
        ctor.Bind("total_atk",          &impl_->totalAtk);
        ctor.Bind("total_def",          &impl_->totalDef);
        ctor.Bind("total_spirit",       &impl_->totalSpirit);

        ctor.Bind("game_title",         &impl_->gameTitle);
        ctor.Bind("version_badge",      &impl_->versionBadge);
        ctor.Bind("btn_start_game",     &impl_->btnStartGame);
        ctor.Bind("btn_open_chapters",  &impl_->btnOpenChapters);
        ctor.Bind("btn_open_inventory", &impl_->btnOpenInventory);
        ctor.Bind("btn_open_dialogue",  &impl_->btnOpenDialogue);
        ctor.Bind("btn_open_settings",  &impl_->btnOpenSettings);
        ctor.Bind("btn_open_credits",   &impl_->btnOpenCredits);
        ctor.Bind("btn_open_exit",      &impl_->btnOpenExit);

        ctor.Bind("hdr_chapters",       &impl_->hdrChapters);
        ctor.Bind("ch_code",            &impl_->chCode);
        ctor.Bind("ch_title",           &impl_->chTitle);
        ctor.Bind("ch_subtitle",        &impl_->chSubtitle);
        ctor.Bind("ch_boss",            &impl_->chBoss);
        ctor.Bind("ch_weather",         &impl_->chWeather);
        ctor.Bind("ch_reward",          &impl_->chReward);
        ctor.Bind("ch_objective",       &impl_->chObjective);

        ctor.Bind("hdr_settings",       &impl_->hdrSettings);
        ctor.Bind("opt_bindless",       &impl_->optBindless);
        ctor.Bind("opt_csm",            &impl_->optCsm);
        ctor.Bind("opt_ddgi",           &impl_->optDdgi);
        ctor.Bind("opt_vrs",            &impl_->optVrs);
        ctor.Bind("opt_hdr10",          &impl_->optHdr10);
        ctor.Bind("opt_tonemap",        &impl_->optTonemap);
        ctor.Bind("vol_master",         &impl_->volMaster);
        ctor.Bind("vol_bgm",            &impl_->volBgm);
        ctor.Bind("vol_voice",          &impl_->volVoice);
        ctor.Bind("vol_sfx",            &impl_->volSfx);

        ctor.Bind("hdr_inventory",      &impl_->hdrInventory);
        ctor.Bind("eq_0",               &impl_->eq0);
        ctor.Bind("eq_1",               &impl_->eq1);
        ctor.Bind("eq_2",               &impl_->eq2);
        ctor.Bind("eq_3",               &impl_->eq3);
        ctor.Bind("eq_4",               &impl_->eq4);

        ctor.Bind("vn_has_choices",     &impl_->vnHasChoices);
        ctor.Bind("vn_choice_count",    &impl_->vnChoiceCount);
        ctor.Bind("vn_choice_0",        &impl_->vnChoice0);
        ctor.Bind("vn_choice_1",        &impl_->vnChoice1);
        ctor.Bind("vn_choice_2",        &impl_->vnChoice2);
        ctor.Bind("vn_speaker",         &impl_->vnSpeaker);
        ctor.Bind("vn_role",            &impl_->vnRole);
        ctor.Bind("vn_affection_badge", &impl_->vnAffectionBadge);
        ctor.Bind("vn_text",            &impl_->vnText);
        ctor.Bind("dialogue_graph_name",&impl_->dialogueGraphName);

        ctor.Bind("hdr_credits",        &impl_->hdrCredits);
        ctor.Bind("hdr_exit",           &impl_->hdrExit);

        ctor.BindEventCallback(
            "ui_cmd",
            [this](Rml::DataModelHandle /*handle*/, Rml::Event& /*ev*/, const Rml::VariantList& args) {
                if (!args.empty()) {
                    this->dispatchAction(args[0].Get<Rml::String>());
                }
            });

        impl_->modelHandle = ctor.GetModelHandle();
    }

    const char* kCandidates[] = {
        suiteRmlPath.c_str(),
        "assets/ui/sakura_suite.rml",
        "../assets/ui/sakura_suite.rml",
        "/home/user/SakuraEngine/assets/ui/sakura_suite.rml",
    };
    for (const char* path : kCandidates) {
        if (std::filesystem::exists(path)) {
            impl_->document = impl_->context->LoadDocument(path);
            if (impl_->document != nullptr) break;
        }
    }
    if (impl_->document == nullptr) return false;

    impl_->document->Show();
    impl_->refreshDerivedFields();
    if (impl_->modelHandle) impl_->modelHandle.DirtyAllVariables();
    impl_->context->Update();
    return true;
}

void RmlGameUiSuite::attachSystems(LuaScriptEngine* lua, DialogueGraphSystem* dialogue, anime::WickedAnimeRig* rig) noexcept {
    impl_->lua = lua;
    impl_->dialogue = dialogue;
    impl_->rig = rig;
    impl_->refreshDerivedFields();
    if (impl_->modelHandle) impl_->modelHandle.DirtyAllVariables();
    if (impl_->context != nullptr) impl_->context->Update();
}

void RmlGameUiSuite::resizeViewport(int width, int height) {
    if (impl_->context != nullptr) {
        impl_->context->SetDimensions(Rml::Vector2i(std::max(64, width), std::max(64, height)));
        impl_->context->Update();
    }
}

void RmlGameUiSuite::setScreen(GameUiScreen screen) {
    impl_->activeScreen = screen;
    if (screen == GameUiScreen::DialogueVN && impl_->dialogue != nullptr && !impl_->dialogue->currentView().active) {
        impl_->dialogue->startFromBeginning(impl_->lua);
    }
    tickAndSync(0.0f, 0.0f);
}

bool RmlGameUiSuite::setScreenByName(const std::string& name) {
    if (name == "CombatHud" || name == "HUD" || name == "Combat") { setScreen(GameUiScreen::CombatHud); return true; }
    if (name == "TitleStart" || name == "Title" || name == "Start") { setScreen(GameUiScreen::TitleStart); return true; }
    if (name == "ChaptersBriefs" || name == "Chapters") { setScreen(GameUiScreen::ChaptersBriefs); return true; }
    if (name == "PauseSettings" || name == "Settings" || name == "Pause") { setScreen(GameUiScreen::PauseSettings); return true; }
    if (name == "CharacterInventory" || name == "Inventory" || name == "Character") { setScreen(GameUiScreen::CharacterInventory); return true; }
    if (name == "DialogueVN" || name == "Dialogue" || name == "VN") { setScreen(GameUiScreen::DialogueVN); return true; }
    if (name == "Credits") { setScreen(GameUiScreen::Credits); return true; }
    if (name == "ExitConfirm" || name == "Exit") { setScreen(GameUiScreen::ExitConfirm); return true; }
    return false;
}

GameUiScreen RmlGameUiSuite::currentScreen() const noexcept { return impl_->activeScreen; }

bool RmlGameUiSuite::dispatchAction(const std::string& actionCmd) {
    bool handled = true;
    if (actionCmd.rfind("screen:", 0) == 0) {
        handled = setScreenByName(actionCmd.substr(7));
    } else if (actionCmd == "start_chronicle" || actionCmd == "deploy_chapter") {
        setScreen(GameUiScreen::CombatHud);
        setToastNotification("Deployed 3-Heroine Party to " + impl_->chTitle);
    } else if (actionCmd.rfind("chapter:", 0) == 0) {
        selectChapter(static_cast<std::size_t>(std::max(0, std::atoi(actionCmd.c_str() + 8))));
    } else if (actionCmd == "toggle:bindless") {
        impl_->db.settings.vulkan13Bindless = !impl_->db.settings.vulkan13Bindless;
    } else if (actionCmd == "toggle:csm") {
        impl_->db.settings.fourCascadeCSM = !impl_->db.settings.fourCascadeCSM;
    } else if (actionCmd == "toggle:ddgi") {
        impl_->db.settings.ddgiIrradianceProbes = !impl_->db.settings.ddgiIrradianceProbes;
    } else if (actionCmd == "toggle:vrs") {
        impl_->db.settings.adaptiveVRS = !impl_->db.settings.adaptiveVRS;
    } else if (actionCmd == "toggle:hdr10") {
        impl_->db.settings.hdr10ST2084PQ = !impl_->db.settings.hdr10ST2084PQ;
    } else if (actionCmd == "cycle:tonemap") {
        impl_->db.settings.toneMapperIndex = (impl_->db.settings.toneMapperIndex + 1) % 3;
    } else if (actionCmd == "save_yaml") {
        saveDatabaseYaml(impl_->dbYamlPath);
        setToastNotification("Saved Settings & Inventory to " + impl_->dbYamlPath);
    } else if (actionCmd.rfind("equip:", 0) == 0) {
        toggleEquipItem(actionCmd.substr(6));
    } else if (actionCmd.rfind("expr:", 0) == 0) {
        const std::string e = actionCmd.substr(5);
        if (e == "Happy") selectExpressionPreset(anime::ExpressionPreset::Happy);
        else if (e == "Angry") selectExpressionPreset(anime::ExpressionPreset::Angry);
        else if (e == "Sad") selectExpressionPreset(anime::ExpressionPreset::Sad);
        else if (e == "Relaxed") selectExpressionPreset(anime::ExpressionPreset::Relaxed);
        else if (e == "Surprised") selectExpressionPreset(anime::ExpressionPreset::Surprised);
        else selectExpressionPreset(anime::ExpressionPreset::Neutral);
    } else if (actionCmd == "vn_advance") {
        if (impl_->dialogue != nullptr) {
            if (!impl_->dialogue->currentView().active) impl_->dialogue->startFromBeginning(impl_->lua);
            else impl_->dialogue->advance(impl_->lua);
        }
    } else if (actionCmd.rfind("vn_choice:", 0) == 0) {
        const int idx = std::atoi(actionCmd.c_str() + 10);
        if (impl_->dialogue != nullptr && idx >= 0) {
            impl_->dialogue->selectChoice(static_cast<std::size_t>(idx), impl_->lua);
        }
    } else if (actionCmd == "save_and_title") {
        saveDatabaseYaml(impl_->dbYamlPath);
        setScreen(GameUiScreen::TitleStart);
    } else if (actionCmd == "confirm_exit") {
        impl_->exitConfirmedFlag = true;
        setToastNotification("Exit Confirmed — Session Ready to Close");
    } else {
        handled = false;
    }

    if (impl_->lua != nullptr) {
        ++impl_->luaDispatchedCount;
        impl_->lua->invokeRmlEventCallback("ui_cmd", actionCmd);
    }

    impl_->refreshDerivedFields();
    if (impl_->modelHandle) impl_->modelHandle.DirtyAllVariables();
    if (impl_->context != nullptr) impl_->context->Update();
    return handled;
}

void RmlGameUiSuite::setCombatStats(int hp, int maxHp, int spirit, int comboHits, const std::string& comboRank) {
    const float prevPct = 100.0f * static_cast<float>(std::clamp(impl_->hp, 0, std::max(1, impl_->maxHp))) /
                          static_cast<float>(std::max(1, impl_->maxHp));
    impl_->maxHp = std::max(1, maxHp);
    impl_->hp = std::clamp(hp, 0, impl_->maxHp);
    const float newPct = 100.0f * static_cast<float>(impl_->hp) / static_cast<float>(impl_->maxHp);
    if (newPct < prevPct) {
        impl_->hpTrailPercent = std::max(impl_->hpTrailPercent, prevPct);
    } else {
        impl_->hpTrailPercent = newPct;
    }
    impl_->spirit = std::clamp(spirit, 0, 100);
    impl_->comboHits = std::max(0, comboHits);
    if (!comboRank.empty()) impl_->comboRank = comboRank;
}

void RmlGameUiSuite::setToastNotification(const std::string& message) {
    impl_->toastMessage = Rml::String(ICON_PH_SPARKLE " ") + message;
    impl_->showToast = !message.empty();
    impl_->toastTimer = 4.5f;
}

int RmlGameUiSuite::getStatValue(const std::string& key) const noexcept {
    if (key == "hp") return impl_->hp;
    if (key == "max_hp") return impl_->maxHp;
    if (key == "spirit") return impl_->spirit;
    if (key == "combo") return impl_->comboHits;
    if (key == "atk") return impl_->totalAtk;
    if (key == "def") return impl_->totalDef;
    if (key == "chapter") return static_cast<int>(impl_->selectedChapter);
    return 0;
}

void RmlGameUiSuite::setStatValue(const std::string& key, int val) {
    if (key == "hp") setCombatStats(val, impl_->maxHp, impl_->spirit, impl_->comboHits);
    else if (key == "max_hp") setCombatStats(impl_->hp, val, impl_->spirit, impl_->comboHits);
    else if (key == "spirit") impl_->spirit = std::clamp(val, 0, 100);
    else if (key == "combo") impl_->comboHits = std::max(0, val);
    else if (key == "chapter") selectChapter(static_cast<std::size_t>(std::max(0, val)));
    impl_->refreshDerivedFields();
    if (impl_->modelHandle) impl_->modelHandle.DirtyAllVariables();
    if (impl_->context != nullptr) impl_->context->Update();
}

void RmlGameUiSuite::selectChapter(std::size_t index) {
    if (!impl_->db.chapters.empty()) {
        impl_->selectedChapter = std::min(index, impl_->db.chapters.size() - 1u);
    }
    impl_->refreshDerivedFields();
}

std::size_t RmlGameUiSuite::selectedChapterIndex() const noexcept { return impl_->selectedChapter; }

bool RmlGameUiSuite::toggleEquipItem(const std::string& itemId) {
    for (auto& it : impl_->db.inventory) {
        if (it.id == itemId) {
            it.equipped = !it.equipped;
            impl_->refreshDerivedFields();
            return true;
        }
    }
    return false;
}

void RmlGameUiSuite::selectExpressionPreset(anime::ExpressionPreset preset) {
    impl_->activeExpr = preset;
    if (impl_->rig != nullptr) {
        impl_->rig->expressions.clearEmotionWeights();
        if (preset != anime::ExpressionPreset::Neutral) {
            impl_->rig->expressions.setWeight(preset, 0.92f);
        }
    }
    impl_->refreshDerivedFields();
}

void RmlGameUiSuite::tickAndSync(float dt, float elapsedSeconds) {
    RmlUiSystem::ensureGlobalRuntimeInitialized(static_cast<double>(elapsedSeconds));

    // Smoothly decay white trailing damage bar toward current HP%
    const float targetHpPct = 100.0f * static_cast<float>(impl_->hp) / static_cast<float>(std::max(1, impl_->maxHp));
    if (impl_->hpTrailPercent > targetHpPct) {
        impl_->hpTrailPercent = std::max(targetHpPct, impl_->hpTrailPercent - dt * 24.0f);
    } else {
        impl_->hpTrailPercent = targetHpPct;
    }

    if (impl_->toastTimer > 0.0f && dt > 0.0f) {
        impl_->toastTimer = std::max(0.0f, impl_->toastTimer - dt);
    }
    if (impl_->dialogue != nullptr && dt > 0.0f) {
        impl_->dialogue->tickTypewriter(dt);
    }

    impl_->refreshDerivedFields();
    if (impl_->modelHandle) impl_->modelHandle.DirtyAllVariables();
    if (impl_->context != nullptr) impl_->context->Update();
}

void RmlGameUiSuite::processMouseMove(int x, int y) {
    if (impl_->context != nullptr) impl_->context->ProcessMouseMove(x, y, 0);
}

void RmlGameUiSuite::processMouseButtonDown(int buttonIndex) {
    if (impl_->context != nullptr) impl_->context->ProcessMouseButtonDown(buttonIndex, 0);
}

void RmlGameUiSuite::processMouseButtonUp(int buttonIndex) {
    if (impl_->context != nullptr) impl_->context->ProcessMouseButtonUp(buttonIndex, 0);
}

void RmlGameUiSuite::renderOnto(renderer::ImageRGBA8& targetImage) {
    if (impl_->context == nullptr) return;
    RmlUiSystem::renderExternalContextOnto(impl_->context, targetImage, impl_->lastStats);
}

void RmlGameUiSuite::captureGpuDrawStream(RmlGpuDrawStream& outStream, std::uint32_t fbWidth, std::uint32_t fbHeight) {
    if (impl_->context == nullptr) {
        outStream.clear();
        return;
    }
    RmlUiSystem::captureExternalContextGpuStream(impl_->context, outStream, fbWidth, fbHeight, impl_->lastStats);
}

void RmlGameUiSuite::setDensityIndependentPixelRatio(float dpRatio) {
    if (impl_->context != nullptr) {
        impl_->context->SetDensityIndependentPixelRatio(std::clamp(dpRatio, 0.5f, 4.0f));
        impl_->context->Update();
    }
}

void RmlGameUiSuite::applyLocalizedStrings(
    const std::function<std::string(const std::string& key, const std::string& fallback)>& tr) {
    if (!tr) return;
    impl_->navBrand         = Rml::String(ICON_PH_FLOWER_LOTUS " ") + tr("ui.nav_brand", "SAKURA CHRONICLES // v0.10.0");
    impl_->lblNavTitle      = Rml::String(ICON_PH_CROWN " ") + tr("ui.nav_title", "Title");
    impl_->lblNavChapters   = Rml::String(ICON_PH_BOOK_OPEN " ") + tr("ui.nav_chapters", "Chapters");
    impl_->lblNavInventory  = Rml::String(ICON_PH_BACKPACK " ") + tr("ui.nav_character", "Character");
    impl_->lblNavDialogue   = Rml::String(ICON_PH_CHAT_CIRCLE_DOTS " ") + tr("ui.nav_dialogue", "Dialogue");
    impl_->lblNavSettings   = Rml::String(ICON_PH_SLIDERS_HORIZONTAL " ") + tr("ui.nav_settings", "Settings");
    impl_->lblNavCredits    = Rml::String(ICON_PH_STAR_FOUR " ") + tr("ui.nav_credits", "Credits");
    impl_->lblNavHud        = Rml::String(ICON_PH_SWORD " ") + tr("ui.nav_hud", "HUD");
    impl_->lblNavExit       = Rml::String(ICON_PH_POWER " ") + tr("ui.nav_exit", "Exit");

    impl_->gameTitle        = tr("ui.game_title", "SAKURA SHRINE CHRONICLES");
    // refreshDerivedFields() re-reads the persisted default each tick, so the localized
    // title has to be written back into the database or it is immediately overwritten.
    impl_->db.gameTitle     = impl_->gameTitle;
    impl_->btnStartGame     = Rml::String(ICON_PH_PLAY "  ") + tr("ui.btn_start", "START NEW SHRINE CHRONICLE");
    impl_->btnOpenChapters  = Rml::String(ICON_PH_BOOK_OPEN "  ") + tr("ui.btn_chapters", "CHAPTERS & MISSION BRIEFS");
    impl_->btnOpenInventory = Rml::String(ICON_PH_BACKPACK "  ") + tr("ui.btn_inventory", "CHARACTER, RELICS & EXPRESSIONS");
    impl_->btnOpenDialogue  = Rml::String(ICON_PH_CHAT_CIRCLE_DOTS "  ") + tr("ui.btn_dialogue", "VISUAL-NOVEL BRANCHING DIALOGUE");
    impl_->btnOpenSettings  = Rml::String(ICON_PH_SLIDERS_HORIZONTAL "  ") + tr("ui.btn_settings", "GRAPHICS & AUDIO SETTINGS");
    impl_->btnOpenCredits   = Rml::String(ICON_PH_CROWN "  ") + tr("ui.btn_credits", "STUDIO & ARCHITECTURE CREDITS");
    impl_->btnOpenExit      = Rml::String(ICON_PH_SIGN_OUT "  ") + tr("ui.btn_exit", "EXIT TO DESKTOP");

    impl_->hdrChapters      = Rml::String(ICON_PH_BOOK_OPEN " ") + tr("ui.hdr_chapters", "CHAPTER SELECT & TACTICAL MISSION BRIEFS");
    impl_->hdrInventory     = Rml::String(ICON_PH_BACKPACK " ") + tr("ui.hdr_inventory", "CHARACTER, RELIC LOADOUT & VRM EXPRESSIONS");
    impl_->hdrSettings      = Rml::String(ICON_PH_SLIDERS_HORIZONTAL " ") + tr("ui.hdr_settings", "PAUSE & GRAPHICS / AUDIO SETTINGS");

    if (impl_->modelHandle) impl_->modelHandle.DirtyAllVariables();
    if (impl_->context != nullptr) impl_->context->Update();
}

const GameSuiteDatabase& RmlGameUiSuite::database() const noexcept { return impl_->db; }
GameSuiteDatabase& RmlGameUiSuite::databaseMut() noexcept { return impl_->db; }

bool RmlGameUiSuite::saveDatabaseYaml(const std::string& path) const {
    return YamlAssetSerializer::saveGameDatabaseFile(path, impl_->db);
}

RmlUiRenderStats RmlGameUiSuite::stats() const noexcept { return impl_->lastStats; }
std::uint32_t RmlGameUiSuite::luaDispatchedEventsCount() const noexcept { return impl_->luaDispatchedCount; }
bool RmlGameUiSuite::exitConfirmed() const noexcept { return impl_->exitConfirmedFlag; }

} // namespace sakura
