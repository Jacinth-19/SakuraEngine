#include "sakura/engine/DialogueSystem.hpp"

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace sakura {

namespace {
const char* emotionToName(anime::ExpressionPreset e) noexcept {
    switch (e) {
    case anime::ExpressionPreset::Happy:     return "Happy";
    case anime::ExpressionPreset::Angry:     return "Angry";
    case anime::ExpressionPreset::Sad:       return "Sad";
    case anime::ExpressionPreset::Relaxed:   return "Relaxed";
    case anime::ExpressionPreset::Surprised: return "Surprised";
    default:                                 return "Neutral";
    }
}

anime::ExpressionPreset emotionFromName(const std::string& s) noexcept {
    if (s == "Happy") return anime::ExpressionPreset::Happy;
    if (s == "Angry") return anime::ExpressionPreset::Angry;
    if (s == "Sad") return anime::ExpressionPreset::Sad;
    if (s == "Relaxed") return anime::ExpressionPreset::Relaxed;
    if (s == "Surprised") return anime::ExpressionPreset::Surprised;
    return anime::ExpressionPreset::Neutral;
}

const char* nodeTypeToName(DialogueNodeType t) noexcept {
    switch (t) {
    case DialogueNodeType::Start:     return "Start";
    case DialogueNodeType::Speech:    return "Speech";
    case DialogueNodeType::Choice:    return "Choice";
    case DialogueNodeType::Condition: return "Condition";
    case DialogueNodeType::Action:    return "Action";
    default:                          return "End";
    }
}

DialogueNodeType nodeTypeFromName(const std::string& s) noexcept {
    if (s == "Start") return DialogueNodeType::Start;
    if (s == "Speech") return DialogueNodeType::Speech;
    if (s == "Choice") return DialogueNodeType::Choice;
    if (s == "Condition") return DialogueNodeType::Condition;
    if (s == "Action") return DialogueNodeType::Action;
    return DialogueNodeType::End;
}
} // namespace

void DialogueGraphSystem::clear() {
    nodes_.clear();
    links_.clear();
    nextId_ = 100u;
    activeNodeId_ = 0u;
    isRunning_ = false;
    isEnded_ = false;
    typewriterChars_ = 0.0f;
}

std::uint32_t DialogueGraphSystem::addNode(DialogueNodeType type, float x, float y, const std::string& title) {
    DialogueNode n{};
    n.id = allocateId();
    n.type = type;
    n.posX = x;
    n.posY = y;
    n.inPinId = (type == DialogueNodeType::Start) ? 0u : allocateId();

    switch (type) {
    case DialogueNodeType::Start:
        n.title = title.empty() ? "Dialogue Entry" : title;
        n.outPinIds.push_back(allocateId());
        break;
    case DialogueNodeType::Speech:
        n.title = title.empty() ? "Character Speech" : title;
        n.outPinIds.push_back(allocateId());
        break;
    case DialogueNodeType::Choice:
        n.title = title.empty() ? "Player Branch Choice" : title;
        break;
    case DialogueNodeType::Condition:
        n.title = title.empty() ? "Branch Condition" : title;
        n.outPinIds.push_back(allocateId()); // [0] = True
        n.outPinIds.push_back(allocateId()); // [1] = False
        break;
    case DialogueNodeType::Action:
        n.title = title.empty() ? "Lua / Shrine Action" : title;
        n.outPinIds.push_back(allocateId());
        break;
    case DialogueNodeType::End:
        n.title = title.empty() ? "Dialogue Complete" : title;
        break;
    }

    nodes_.push_back(std::move(n));
    return nodes_.back().id;
}

std::uint32_t DialogueGraphSystem::addChoiceOption(
    std::uint32_t choiceNodeId, const std::string& text,
    const std::string& conditionKey, const std::string& luaOnSelect, int affectionDelta) {
    DialogueNode* n = findNodeMut(choiceNodeId);
    if (n == nullptr || n->type != DialogueNodeType::Choice) return 0u;

    DialogueChoicePin cp{};
    cp.outPinId = allocateId();
    cp.choiceText = text;
    cp.conditionKey = conditionKey;
    cp.luaOnSelect = luaOnSelect;
    cp.affectionDelta = affectionDelta;
    n->choices.push_back(cp);
    return cp.outPinId;
}

bool DialogueGraphSystem::connectPins(std::uint32_t fromPinId, std::uint32_t toPinId) {
    if (fromPinId == 0u || toPinId == 0u) return false;
    std::uint32_t fromNode = 0u, toNode = 0u;
    for (const DialogueNode& n : nodes_) {
        if (n.inPinId == toPinId) toNode = n.id;
        for (std::uint32_t op : n.outPinIds) {
            if (op == fromPinId) fromNode = n.id;
        }
        for (const auto& ch : n.choices) {
            if (ch.outPinId == fromPinId) fromNode = n.id;
        }
    }
    if (fromNode == 0u || toNode == 0u || fromNode == toNode) return false;

    // Replace existing outgoing link from the same output pin so branching stays deterministic
    links_.erase(std::remove_if(links_.begin(), links_.end(),
                                [fromPinId](const DialogueLink& l) { return l.fromPinId == fromPinId; }),
                 links_.end());

    DialogueLink lnk{};
    lnk.id = allocateId();
    lnk.fromNodeId = fromNode;
    lnk.fromPinId = fromPinId;
    lnk.toNodeId = toNode;
    lnk.toPinId = toPinId;
    links_.push_back(lnk);
    return true;
}

bool DialogueGraphSystem::connectNodes(std::uint32_t fromNodeId, std::size_t outSlotIndex, std::uint32_t toNodeId) {
    const DialogueNode* src = findNode(fromNodeId);
    const DialogueNode* dst = findNode(toNodeId);
    if (src == nullptr || dst == nullptr || dst->inPinId == 0u) return false;

    std::uint32_t outPin = 0u;
    if (src->type == DialogueNodeType::Choice) {
        if (outSlotIndex < src->choices.size()) outPin = src->choices[outSlotIndex].outPinId;
    } else {
        if (outSlotIndex < src->outPinIds.size()) outPin = src->outPinIds[outSlotIndex];
    }
    return connectPins(outPin, dst->inPinId);
}

bool DialogueGraphSystem::removeLinkById(std::uint32_t linkId) {
    for (auto it = links_.begin(); it != links_.end(); ++it) {
        if (it->id == linkId) {
            links_.erase(it);
            return true;
        }
    }
    return false;
}

const DialogueNode* DialogueGraphSystem::findNode(std::uint32_t id) const noexcept {
    for (const DialogueNode& n : nodes_) {
        if (n.id == id) return &n;
    }
    return nullptr;
}

DialogueNode* DialogueGraphSystem::findNodeMut(std::uint32_t id) noexcept {
    for (DialogueNode& n : nodes_) {
        if (n.id == id) return &n;
    }
    return nullptr;
}

std::uint32_t DialogueGraphSystem::findTargetNodeForPin(std::uint32_t outPinId) const noexcept {
    for (const DialogueLink& l : links_) {
        if (l.fromPinId == outPinId) return l.toNodeId;
    }
    return 0u;
}

int DialogueGraphSystem::getVariable(const std::string& key, int fallback) const noexcept {
    const auto it = variables_.find(key);
    return (it != variables_.end()) ? it->second : fallback;
}

void DialogueGraphSystem::startFromBeginning(LuaScriptEngine* lua) {
    isEnded_ = false;
    for (const DialogueNode& n : nodes_) {
        if (n.type == DialogueNodeType::Start) {
            enterNode(n.id, lua, 0);
            return;
        }
    }
    if (!nodes_.empty()) {
        enterNode(nodes_.front().id, lua, 0);
    }
}

void DialogueGraphSystem::jumpToNode(std::uint32_t nodeId, LuaScriptEngine* lua) {
    isEnded_ = false;
    enterNode(nodeId, lua, 0);
}

void DialogueGraphSystem::enterNode(std::uint32_t nodeId, LuaScriptEngine* lua, int guardDepth) {
    if (guardDepth > 24 || nodeId == 0u) {
        isRunning_ = false;
        isEnded_ = true;
        return;
    }
    const DialogueNode* n = findNode(nodeId);
    if (n == nullptr) {
        isRunning_ = false;
        isEnded_ = true;
        return;
    }

    activeNodeId_ = nodeId;
    isRunning_ = true;

    switch (n->type) {
    case DialogueNodeType::Start: {
        const std::uint32_t next = n->outPinIds.empty() ? 0u : findTargetNodeForPin(n->outPinIds[0]);
        enterNode(next, lua, guardDepth + 1);
        return;
    }
    case DialogueNodeType::Condition: {
        const int curVal = getVariable(n->conditionKey, 0);
        const bool pass = (curVal >= n->conditionMinValue);
        const std::size_t branchIdx = pass ? 0u : 1u;
        const std::uint32_t next = (branchIdx < n->outPinIds.size()) ? findTargetNodeForPin(n->outPinIds[branchIdx]) : 0u;
        enterNode(next, lua, guardDepth + 1);
        return;
    }
    case DialogueNodeType::Action: {
        if (!n->setFlagKey.empty()) {
            variables_[n->setFlagKey] = n->setFlagValue;
        }
        if (lua != nullptr && !n->luaScript.empty()) {
            lua->runText(n->luaScript, "=dialogue_action");
        }
        const std::uint32_t next = n->outPinIds.empty() ? 0u : findTargetNodeForPin(n->outPinIds[0]);
        enterNode(next, lua, guardDepth + 1);
        return;
    }
    case DialogueNodeType::End: {
        isRunning_ = false;
        isEnded_ = true;
        return;
    }
    case DialogueNodeType::Speech:
    case DialogueNodeType::Choice: {
        // Reveal full first sentence immediately in screenshots / fast clicks while keeping smooth typewriter tick
        typewriterChars_ = static_cast<float>(n->text.size());
        return;
    }
    }
}

void DialogueGraphSystem::tickTypewriter(float dt) noexcept {
    const DialogueNode* n = findNode(activeNodeId_);
    if (n == nullptr) return;
    typewriterChars_ = std::min(static_cast<float>(n->text.size()), typewriterChars_ + dt * charsPerSecond_);
}

void DialogueGraphSystem::advance(LuaScriptEngine* lua) {
    if (!isRunning_) return;
    const DialogueNode* n = findNode(activeNodeId_);
    if (n == nullptr) return;

    if (typewriterChars_ < static_cast<float>(n->text.size())) {
        typewriterChars_ = static_cast<float>(n->text.size());
        return;
    }
    if (n->type == DialogueNodeType::Speech) {
        const std::uint32_t next = n->outPinIds.empty() ? 0u : findTargetNodeForPin(n->outPinIds[0]);
        enterNode(next, lua, 0);
    }
}

bool DialogueGraphSystem::selectChoice(std::size_t visibleChoiceIndex, LuaScriptEngine* lua) {
    if (!isRunning_) return false;
    const DialogueNode* n = findNode(activeNodeId_);
    if (n == nullptr || n->type != DialogueNodeType::Choice) return false;

    ActiveDialogueView view = currentView();
    if (visibleChoiceIndex >= view.rawChoiceIndices.size()) return false;
    const std::size_t rawIdx = view.rawChoiceIndices[visibleChoiceIndex];
    const DialogueChoicePin& ch = n->choices[rawIdx];

    if (ch.affectionDelta != 0) {
        variables_["affection_victoria"] = getVariable("affection_victoria", 10) + ch.affectionDelta;
    }
    if (lua != nullptr && !ch.luaOnSelect.empty()) {
        lua->runText(ch.luaOnSelect, "=dialogue_choice");
    }

    const std::uint32_t next = findTargetNodeForPin(ch.outPinId);
    enterNode(next, lua, 0);
    return true;
}

ActiveDialogueView DialogueGraphSystem::currentView() const {
    ActiveDialogueView v{};
    v.victoriaAffection = getVariable("affection_victoria", 12);
    v.finished = isEnded_;
    const DialogueNode* n = findNode(activeNodeId_);
    if (!isRunning_ || n == nullptr) return v;

    v.active = true;
    v.currentNodeId = n->id;
    v.speaker = n->speaker;
    v.speakerRole = n->speakerRole;
    v.fullText = n->text;
    const std::size_t visLen = std::min(n->text.size(), static_cast<std::size_t>(std::max(0.0f, typewriterChars_)));
    v.visibleText = n->text.substr(0u, visLen);
    v.emotion = n->emotion;
    v.cameraShot = n->cameraShot;

    if (n->type == DialogueNodeType::Choice) {
        v.waitingForChoice = true;
        for (std::size_t i = 0u; i < n->choices.size(); ++i) {
            const auto& c = n->choices[i];
            if (!c.conditionKey.empty() && getVariable(c.conditionKey, 0) <= 0) {
                continue;
            }
            v.availableChoices.push_back(c.choiceText);
            v.rawChoiceIndices.push_back(i);
        }
    }
    return v;
}

DialogueGraphSystem DialogueGraphSystem::createShrineChroniclesPreset() {
    DialogueGraphSystem g{};
    g.graphTitle = "Shrine_Chronicles_Act1_Branching";

    const std::uint32_t nStart = g.addNode(DialogueNodeType::Start, 10.0f, 18.0f, "Act I: Arrival");

    const std::uint32_t nOpen = g.addNode(DialogueNodeType::Speech, 178.0f, 18.0f, "Victoria Greeting");
    if (auto* n = g.findNodeMut(nOpen)) {
        n->speaker = "VICTORIA RUBIN";
        n->speakerRole = "Crimson Shrine Vanguard";
        n->emotion = anime::ExpressionPreset::Happy;
        n->cameraShot = "PortraitClose";
        n->text = "\"The three Vermilion Torii wards are resonating! Kaguya and Homura have taken the flanks — how shall our party strike the Astral Komainu?\"";
    }

    const std::uint32_t nChoice = g.addNode(DialogueNodeType::Choice, 10.0f, 206.0f, "Tactical Shrine Branch");
    if (auto* n = g.findNodeMut(nChoice)) {
        n->speaker = "VICTORIA RUBIN";
        n->speakerRole = "Tactical Resonance Decision";
        n->emotion = anime::ExpressionPreset::Surprised;
        n->cameraShot = "HeroThreeQuarter";
        n->text = "\"Choose our formation before the Eclipse Leyline surges! Each path channels a different Dragon-Vein blessing:\"";
    }
    g.addChoiceOption(nChoice, "Crimson Spirit Slash (+25 SP)",
                      "", "SetEmotion('Happy'); BurstParticles(1, 36); backlog_post('[Dialogue->Lua] Activated Crimson Overdrive!')", +5);
    g.addChoiceOption(nChoice, "Kaguya Frost Ward [Hairpin]",
                      "has_hairpin", "SetEmotion('Relaxed'); backlog_post('[Dialogue->Lua] Kaguya Frost Barrier Raised!')", +8);
    g.addChoiceOption(nChoice, "Homura Solar Vanguard Blitz!",
                      "", "SetEmotion('Angry'); BurstParticles(0, 42); backlog_post('[Dialogue->Lua] Solar Vanguard Blitz!')", +3);

    const std::uint32_t nActBlade = g.addNode(DialogueNodeType::Action, 456.0f, 24.0f, "Lua: Empower Katana");
    if (auto* n = g.findNodeMut(nActBlade)) {
        n->setFlagKey = "crimson_overdrive";
        n->setFlagValue = 1;
        n->luaScript = "ui_notify('Dragon-Vein Blessing: Spirit Burst +25%!')";
    }

    const std::uint32_t nCondRelic = g.addNode(DialogueNodeType::Condition, 456.0f, 194.0f, "Check Shrine Wards");
    if (auto* n = g.findNodeMut(nCondRelic)) {
        n->conditionKey = "torii_wards_ready";
        n->conditionMinValue = 1;
    }

    const std::uint32_t nHomura = g.addNode(DialogueNodeType::Speech, 456.0f, 352.0f, "Homura Vanguard Reply");
    if (auto* n = g.findNodeMut(nHomura)) {
        n->speaker = "HOMURA CRIMSON";
        n->speakerRole = "Solar Halberd Captain";
        n->emotion = anime::ExpressionPreset::Angry;
        n->cameraShot = "ActionSlash";
        n->text = "\"Hah! Stand back and watch my Solar Naginata shatter their Jolt barrier in a single shockwave!\"";
    }

    const std::uint32_t nKaguya = g.addNode(DialogueNodeType::Speech, 738.0f, 58.0f, "Kaguya Resonance Reply");
    if (auto* n = g.findNodeMut(nKaguya)) {
        n->speaker = "KAGUYA AZURE";
        n->speakerRole = "Frost Mirror Onmyoji";
        n->emotion = anime::ExpressionPreset::Relaxed;
        n->cameraShot = "PartyWide";
        n->text = "\"Celestial Hairpin verified. I've woven an eight-fold frost prism around Victoria's blade — strike without hesitation!\"";
    }

    const std::uint32_t nEnd = g.addNode(DialogueNodeType::End, 760.0f, 310.0f, "Return to Shrine Combat");

    g.connectNodes(nStart, 0u, nOpen);
    g.connectNodes(nOpen, 0u, nChoice);
    g.connectNodes(nChoice, 0u, nActBlade);
    g.connectNodes(nChoice, 1u, nCondRelic);
    g.connectNodes(nChoice, 2u, nHomura);
    g.connectNodes(nActBlade, 0u, nKaguya);
    g.connectNodes(nCondRelic, 0u, nKaguya);
    g.connectNodes(nCondRelic, 1u, nHomura);
    g.connectNodes(nKaguya, 0u, nEnd);
    g.connectNodes(nHomura, 0u, nEnd);

    // Start positioned right on the Choice node or Speech node when requested; default start runs from nStart -> nOpen
    g.startFromBeginning(nullptr);
    return g;
}

std::string DialogueGraphSystem::toYaml() const {
    YAML::Emitter out;
    out << YAML::BeginMap;
    out << YAML::Key << "dialogue_graph" << YAML::Value << graphTitle;
    out << YAML::Key << "version" << YAML::Value << "0.6.0";

    out << YAML::Key << "variables" << YAML::Value << YAML::BeginMap;
    for (const auto& [k, val] : variables_) {
        out << YAML::Key << k << YAML::Value << val;
    }
    out << YAML::EndMap;

    out << YAML::Key << "nodes" << YAML::Value << YAML::BeginSeq;
    for (const DialogueNode& n : nodes_) {
        out << YAML::BeginMap;
        out << YAML::Key << "id" << YAML::Value << n.id;
        out << YAML::Key << "type" << YAML::Value << nodeTypeToName(n.type);
        out << YAML::Key << "title" << YAML::Value << n.title;
        out << YAML::Key << "pos" << YAML::Value << YAML::Flow << YAML::BeginSeq << n.posX << n.posY << YAML::EndSeq;
        out << YAML::Key << "in_pin" << YAML::Value << n.inPinId;
        out << YAML::Key << "out_pins" << YAML::Value << YAML::Flow << n.outPinIds;

        if (n.type == DialogueNodeType::Speech || n.type == DialogueNodeType::Choice) {
            out << YAML::Key << "speaker" << YAML::Value << n.speaker;
            out << YAML::Key << "speaker_role" << YAML::Value << n.speakerRole;
            out << YAML::Key << "emotion" << YAML::Value << emotionToName(n.emotion);
            out << YAML::Key << "camera_shot" << YAML::Value << n.cameraShot;
            out << YAML::Key << "text" << YAML::Value << n.text;
        }
        if (n.type == DialogueNodeType::Condition) {
            out << YAML::Key << "condition_key" << YAML::Value << n.conditionKey;
            out << YAML::Key << "condition_min" << YAML::Value << n.conditionMinValue;
        }
        if (n.type == DialogueNodeType::Action) {
            out << YAML::Key << "set_flag_key" << YAML::Value << n.setFlagKey;
            out << YAML::Key << "set_flag_val" << YAML::Value << n.setFlagValue;
            out << YAML::Key << "lua_script" << YAML::Value << n.luaScript;
        }
        if (!n.choices.empty()) {
            out << YAML::Key << "choices" << YAML::Value << YAML::BeginSeq;
            for (const auto& c : n.choices) {
                out << YAML::BeginMap;
                out << YAML::Key << "pin" << YAML::Value << c.outPinId;
                out << YAML::Key << "text" << YAML::Value << c.choiceText;
                out << YAML::Key << "condition" << YAML::Value << c.conditionKey;
                out << YAML::Key << "lua" << YAML::Value << c.luaOnSelect;
                out << YAML::Key << "affection" << YAML::Value << c.affectionDelta;
                out << YAML::EndMap;
            }
            out << YAML::EndSeq;
        }
        out << YAML::EndMap;
    }
    out << YAML::EndSeq;

    out << YAML::Key << "links" << YAML::Value << YAML::BeginSeq;
    for (const DialogueLink& l : links_) {
        out << YAML::BeginMap;
        out << YAML::Key << "id" << YAML::Value << l.id;
        out << YAML::Key << "from_node" << YAML::Value << l.fromNodeId;
        out << YAML::Key << "from_pin" << YAML::Value << l.fromPinId;
        out << YAML::Key << "to_node" << YAML::Value << l.toNodeId;
        out << YAML::Key << "to_pin" << YAML::Value << l.toPinId;
        out << YAML::EndMap;
    }
    out << YAML::EndSeq;

    out << YAML::EndMap;
    return std::string(out.c_str()) + "\n";
}

bool DialogueGraphSystem::fromYaml(const std::string& yamlText) {
    try {
        const YAML::Node root = YAML::Load(yamlText);
        if (!root || !root["nodes"]) return false;
        clear();
        if (root["dialogue_graph"]) graphTitle = root["dialogue_graph"].as<std::string>();

        if (const YAML::Node vars = root["variables"]; vars && vars.IsMap()) {
            variables_.clear();
            for (const auto& kv : vars) {
                variables_[kv.first.as<std::string>()] = kv.second.as<int>(0);
            }
        }

        std::uint32_t maxSeenId = 100u;
        for (const YAML::Node& yn : root["nodes"]) {
            DialogueNode n{};
            n.id = yn["id"].as<std::uint32_t>(allocateId());
            n.type = nodeTypeFromName(yn["type"].as<std::string>("Speech"));
            n.title = yn["title"].as<std::string>("Node");
            if (yn["pos"] && yn["pos"].size() >= 2u) {
                n.posX = yn["pos"][0].as<float>(80.0f);
                n.posY = yn["pos"][1].as<float>(120.0f);
            }
            n.inPinId = yn["in_pin"].as<std::uint32_t>(0u);
            if (yn["out_pins"] && yn["out_pins"].IsSequence()) {
                for (const auto& op : yn["out_pins"]) {
                    const auto pid = op.as<std::uint32_t>(0u);
                    n.outPinIds.push_back(pid);
                    maxSeenId = std::max(maxSeenId, pid);
                }
            }
            n.speaker = yn["speaker"].as<std::string>("VICTORIA RUBIN");
            n.speakerRole = yn["speaker_role"].as<std::string>("");
            n.emotion = emotionFromName(yn["emotion"].as<std::string>("Neutral"));
            n.cameraShot = yn["camera_shot"].as<std::string>("PortraitClose");
            n.text = yn["text"].as<std::string>("");
            n.conditionKey = yn["condition_key"].as<std::string>("");
            n.conditionMinValue = yn["condition_min"].as<int>(1);
            n.setFlagKey = yn["set_flag_key"].as<std::string>("");
            n.setFlagValue = yn["set_flag_val"].as<int>(1);
            n.luaScript = yn["lua_script"].as<std::string>("");

            if (yn["choices"] && yn["choices"].IsSequence()) {
                for (const YAML::Node& yc : yn["choices"]) {
                    DialogueChoicePin cp{};
                    cp.outPinId = yc["pin"].as<std::uint32_t>(allocateId());
                    cp.choiceText = yc["text"].as<std::string>("");
                    cp.conditionKey = yc["condition"].as<std::string>("");
                    cp.luaOnSelect = yc["lua"].as<std::string>("");
                    cp.affectionDelta = yc["affection"].as<int>(0);
                    maxSeenId = std::max(maxSeenId, cp.outPinId);
                    n.choices.push_back(std::move(cp));
                }
            }

            maxSeenId = std::max({maxSeenId, n.id, n.inPinId});
            nodes_.push_back(std::move(n));
        }

        if (root["links"] && root["links"].IsSequence()) {
            for (const YAML::Node& yl : root["links"]) {
                DialogueLink l{};
                l.id = yl["id"].as<std::uint32_t>(maxSeenId + 1u);
                l.fromNodeId = yl["from_node"].as<std::uint32_t>(0u);
                l.fromPinId = yl["from_pin"].as<std::uint32_t>(0u);
                l.toNodeId = yl["to_node"].as<std::uint32_t>(0u);
                l.toPinId = yl["to_pin"].as<std::uint32_t>(0u);
                maxSeenId = std::max(maxSeenId, l.id);
                links_.push_back(l);
            }
        }
        nextId_ = maxSeenId + 1u;
        startFromBeginning(nullptr);
        return true;
    } catch (...) {
        return false;
    }
}

bool DialogueGraphSystem::saveToFile(const std::string& path) const {
    const std::filesystem::path fp(path);
    if (fp.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(fp.parent_path(), ec);
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    const std::string text = toYaml();
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    return static_cast<bool>(out);
}

bool DialogueGraphSystem::loadFromFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    return fromYaml(ss.str());
}

} // namespace sakura
