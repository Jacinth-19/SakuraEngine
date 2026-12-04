#pragma once

#include "sakura/anime/WickedAnimeSystems.hpp"
#include "sakura/engine/LuaScripting.hpp"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace sakura {

enum class DialogueNodeType : std::uint32_t {
    Start = 0,
    Speech = 1,
    Choice = 2,
    Condition = 3,
    Action = 4,
    End = 5,
};

struct DialogueChoicePin {
    std::uint32_t outPinId{0u};
    std::string choiceText;
    std::string conditionKey;      // optional variable/flag requirement (e.g. "has_hairpin")
    std::string luaOnSelect;       // optional Lua snippet executed when player clicks choice
    int affectionDelta{0};
};

struct DialogueNode {
    std::uint32_t id{0u};
    DialogueNodeType type{DialogueNodeType::Speech};
    std::string title{"Speech Node"};
    std::string speaker{"VICTORIA RUBIN"};
    std::string speakerRole{"Crimson Shrine Vanguard"};
    anime::ExpressionPreset emotion{anime::ExpressionPreset::Happy};
    std::string voiceClipId{"Voice_SakuraHeroine.wav"};
    std::string cameraShot{"PortraitClose"};
    std::string text;

    // Condition node fields
    std::string conditionKey;
    int conditionMinValue{1};

    // Action node fields
    std::string luaScript;
    std::string setFlagKey;
    int setFlagValue{1};
    std::string grantItemId;

    // Visual editor layout & ImNodes pins
    float posX{80.0f};
    float posY{120.0f};
    std::uint32_t inPinId{0u};
    std::vector<std::uint32_t> outPinIds; // [0]=Next (Speech/Start/Action), [0]=True/[1]=False (Condition)
    std::vector<DialogueChoicePin> choices; // Choice node branching pins
};

struct DialogueLink {
    std::uint32_t id{0u};
    std::uint32_t fromNodeId{0u};
    std::uint32_t fromPinId{0u};
    std::uint32_t toNodeId{0u};
    std::uint32_t toPinId{0u};
};

struct ActiveDialogueView {
    bool active{false};
    bool waitingForChoice{false};
    bool finished{false};
    std::uint32_t currentNodeId{0u};
    std::string speaker;
    std::string speakerRole;
    std::string fullText;
    std::string visibleText; // typewriter reveal slice
    anime::ExpressionPreset emotion{anime::ExpressionPreset::Neutral};
    std::string cameraShot{"PortraitClose"};
    std::vector<std::string> availableChoices;
    std::vector<std::size_t> rawChoiceIndices;
    int victoriaAffection{10};
};

class DialogueGraphSystem {
public:
    std::string graphTitle{"Shrine_Chronicles_Act1"};

    void clear();

    std::uint32_t addNode(DialogueNodeType type, float x, float y, const std::string& title = {});
    std::uint32_t addChoiceOption(std::uint32_t choiceNodeId, const std::string& text,
                                  const std::string& conditionKey = {}, const std::string& luaOnSelect = {},
                                  int affectionDelta = 0);
    bool connectPins(std::uint32_t fromPinId, std::uint32_t toPinId);
    bool connectNodes(std::uint32_t fromNodeId, std::size_t outSlotIndex, std::uint32_t toNodeId);
    bool removeLinkById(std::uint32_t linkId);

    // Runtime execution & branching
    void startFromBeginning(LuaScriptEngine* lua = nullptr);
    void jumpToNode(std::uint32_t nodeId, LuaScriptEngine* lua = nullptr);
    void tickTypewriter(float dt) noexcept;
    void advance(LuaScriptEngine* lua = nullptr);
    bool selectChoice(std::size_t visibleChoiceIndex, LuaScriptEngine* lua = nullptr);

    void setVariable(const std::string& key, int value) { variables_[key] = value; }
    int getVariable(const std::string& key, int fallback = 0) const noexcept;
    const std::unordered_map<std::string, int>& variables() const noexcept { return variables_; }

    ActiveDialogueView currentView() const;

    const std::vector<DialogueNode>& nodes() const noexcept { return nodes_; }
    std::vector<DialogueNode>& nodesMut() noexcept { return nodes_; }
    const std::vector<DialogueLink>& links() const noexcept { return links_; }
    const DialogueNode* findNode(std::uint32_t id) const noexcept;
    DialogueNode* findNodeMut(std::uint32_t id) noexcept;

    // Default rich multi-branch campaign graph
    static DialogueGraphSystem createShrineChroniclesPreset();

    // YAML Serialization (yaml-cpp)
    std::string toYaml() const;
    bool fromYaml(const std::string& yamlText);
    bool saveToFile(const std::string& path) const;
    bool loadFromFile(const std::string& path);

private:
    std::uint32_t allocateId() noexcept { return nextId_++; }
    std::uint32_t findTargetNodeForPin(std::uint32_t outPinId) const noexcept;
    void enterNode(std::uint32_t nodeId, LuaScriptEngine* lua, int guardDepth = 0);

    std::vector<DialogueNode> nodes_;
    std::vector<DialogueLink> links_;
    std::unordered_map<std::string, int> variables_{
        {"has_hairpin", 1},
        {"torii_wards_ready", 1},
        {"affection_victoria", 12},
    };

    std::uint32_t nextId_{100u};
    std::uint32_t activeNodeId_{0u};
    bool isRunning_{false};
    bool isEnded_{false};
    float typewriterChars_{0.0f};
    float charsPerSecond_{58.0f};
};

} // namespace sakura
