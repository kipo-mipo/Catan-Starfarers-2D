#pragma once
#include "CombatRules.hpp"
#include "MatchPlayerState.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include <map>

enum class EncounterChoiceKind { Option, Resources, Resource, UpgradeGain, UpgradeLoss, Ship, Player, Combat, Continue };
enum class EncounterEffectKind { GainResources, PayResources, TransferResource, Fame, GainUpgrade, LoseUpgrade, RestrictShip, NoEffect };
enum class EncounterCondition { Always, CombatWon, CombatLost, Faster, NotFaster };
struct EncounterEffect
{
    EncounterEffectKind kind = EncounterEffectKind::NoEffect;
    int amount = 0;
    int resource = -1; // -1 means the committed resource selection.
};
struct EncounterBranch
{
    int option = 0;
    std::string label, outcome;
    EncounterCondition condition = EncounterCondition::Always;
    std::vector<EncounterEffect> effects;
    int next = -1; // -1 is a revealed result awaiting Continue.
};
struct EncounterNode
{
    EncounterChoiceKind choice = EncounterChoiceKind::Option;
    std::string prompt;
    int amount = 0; // Payment quantity, or a physical Booster speed comparison.
    int adversaryOffset = -1;
    std::vector<EncounterBranch> branches;
};
struct EncounterDefinition
{
    int id = 0;
    std::string title, introduction;
    bool global = false;
    std::vector<EncounterNode> nodes;
};
inline constexpr const char* prototypeEncounterLabel = "Prototype Encounters - Not Official 2019 Card Text";
const std::vector<EncounterDefinition>& prototypeEncounters();
const EncounterDefinition& encounterDefinition(int);
int maximumEncounterActions(int playerCount);
void validateEncounterDefinitions(const std::vector<EncounterDefinition>&);

// Client intent only. No outcome, combat strength, ball, or resource reward fields.
struct EncounterDecision
{
    std::uint64_t encounter = 0;
    std::uint32_t step = 0;
    EncounterChoiceKind kind = EncounterChoiceKind::Option;
    int value = 0;
    ResourceHand cards{}; // Only a private payment selection; never copied to public history.
};
struct EncounterDelta
{
    int player = 0, resources = 0, fame = 0;
    std::array<int, 3> equipment{};
    std::uint32_t restrictedShip = 0;
    bool operator==(const EncounterDelta&) const = default;
};
struct EncounterRecord
{
    std::uint64_t revision = 0;
    int actor = 0, node = 0, value = 0;
    EncounterChoiceKind kind = EncounterChoiceKind::Option;
    std::string outcome;
    std::optional<CombatResult> combat;
    std::vector<EncounterDelta> effects;
    bool operator==(const EncounterRecord&) const = default;
};
struct EncounterProgress
{
    std::uint64_t id = 0;
    int card = 0;
    std::vector<int> pilots, actors;
    std::vector<int> initialChoices;
    int participant = 0, node = 0;
    bool complete = false;
    std::vector<EncounterRecord> history; // One card only; bounded by its acyclic definition.
    std::map<int, MatchPlayerState> before; // Public effect provenance, never private hands.
    bool active() const { return id && !complete; }
    bool choosingInitial() const { return initialChoices.size() < actors.size() && !encounterDefinition(card).global; }
    int decisionPlayer() const;
    bool operator==(const EncounterProgress&) const = default;
};

class EncounterDeck
{
public:
    explicit EncounterDeck(std::uint32_t seed);
    int draw();
    void discard();
    std::optional<int> current() const { return current_; }
    std::size_t remaining() const { return draw_.size(); }
    std::size_t discarded() const { return discard_.size(); }
    std::mt19937& random() { return random_; }
private:
    friend struct RecoveryCodec;
    std::mt19937 random_;
    std::vector<int> draw_, discard_;
    std::optional<int> current_;
};
