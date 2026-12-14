#include "EncounterRules.hpp"
#include <algorithm>
#include <set>
#include <stdexcept>

namespace {
using K = EncounterChoiceKind;
using E = EncounterEffectKind;
using C = EncounterCondition;
EncounterBranch branch(int id, const char* label, const char* result, std::vector<EncounterEffect> effects = {}, int next = -1, C condition = C::Always)
{ return {id,label,result,condition,std::move(effects),next}; }
}
const std::vector<EncounterDefinition>& prototypeEncounters()
{
    static const std::vector<EncounterDefinition> cards{
        {1,"Relay Repair","A silent relay flashes a request for help.",false,{
            {K::Option,"Investigate the relay?",0,-1,{
                branch(0,"Pass by","You leave the relay behind."),
                branch(1,"Investigate","Your repair restores a navigation beacon. +1 fame.",{{E::Fame,1}})}}}},
        {2,"Research Tender","A research vessel requests supplies.",false,{
            {K::Option,"Offer 0, 1, or 2 resource cards.",0,-1,{
                branch(0,"Offer 0","The vessel continues its search."),
                branch(1,"Offer 1","Choose one card to pay to the supply.",{},1),
                branch(2,"Offer 2","Choose two cards to pay to the supply.",{},2)}},
            {K::Resources,"Select 1 resource to pay.",1,-1,{branch(0,"Pay","A small contribution earns +1 fame.",{{E::PayResources,1},{E::Fame,1}})}},
            {K::Resources,"Select 2 resources to pay.",2,-1,{branch(0,"Pay","Your generous contribution earns +2 fame.",{{E::PayResources,2},{E::Fame,2}})}}}},
        {3,"Supply Capsule","An intact capsule drifts across your route.",false,{
            {K::Option,"Open the capsule?",0,-1,{branch(0,"Leave it","The capsule drifts away."),branch(1,"Open it","Choose one available resource.",{},1)}},
            {K::Resource,"Choose a resource from the ordinary supply.",1,-1,{branch(0,"Receive","A supply card was recovered.",{{E::GainResources,1}})}}}},
        {4,"Foundry Courier","A courier offers a surplus module.",false,{
            {K::Option,"Accept the module?",0,-1,{branch(0,"Decline","The courier departs."),branch(1,"Accept","Choose one free physical upgrade.",{},1)}},
            {K::UpgradeGain,"Choose one upgrade below its cap.",1,-1,{branch(0,"Install","Your module has been installed.",{{E::GainUpgrade,1}})}}}},
        {5,"False Beacon","A beacon asks you to endorse its route.",false,{
            {K::Option,"Endorse the unverified route?",0,-1,{branch(0,"Decline","You withhold the endorsement."),branch(1,"Endorse","The route was false. Lose up to 2 ordinary fame pieces.",{{E::Fame,-2}})}}}},
        {6,"Patrol Challenge","An unmarked patrol blocks your passage.",false,{
            {K::Option,"Attempt escape or stand your ground?",0,-2,{
                branch(0,"Attempt escape","Your physical Boosters outpace the patrol.",{},-1,C::Faster),
                branch(0,"Attempt escape","The patrol catches up. Prepare for combat.",{},1,C::NotFaster),
                branch(1,"Stand your ground","Prepare for combat.",{},1)}},
            {K::Combat,"Confirm host-generated combat rolls.",0,-2,{
                branch(0,"Fight","Victory! +1 fame. Choose a free upgrade.",{{E::Fame,1}},2,C::CombatWon),
                branch(0,"Fight","Defeat. Remove one physical upgrade.",{},3,C::CombatLost)}},
            {K::UpgradeGain,"Choose your free upgrade.",1,-1,{branch(0,"Install","The salvage module is installed.",{{E::GainUpgrade,1}})}},
            {K::UpgradeLoss,"Choose one physical upgrade to remove.",1,-1,{branch(0,"Remove","The damaged module is removed.",{{E::LoseUpgrade,1}})}}}},
        {7,"Tethered Cargo","A cargo tether has tangled with your fleet.",false,{
            {K::Option,"Attempt to salvage the cargo?",0,-1,{branch(0,"Cut loose","The tether drifts away."),branch(1,"Salvage","Recover 1 Ore if available. One ship must wait this Flight.",{{E::GainResources,1,0}},1)}},
            {K::Ship,"Choose a ship that cannot move this Flight.",0,-1,{branch(0,"Restrict","This ship must wait until a later Flight.",{{E::RestrictShip,1}})}}}},
        {8,"Static Storm","A static storm strikes every mothership.",true,{
            {K::UpgradeLoss,"Each player removes one physical upgrade, in seating order.",1,-1,{branch(0,"Remove","Storm damage resolved.",{{E::LoseUpgrade,1}})}}}},
        {9,"Quiet Aurora","A pale aurora sweeps across the stars.",false,{
            {K::Option,"Pause to observe the lights?",0,-1,{branch(0,"Keep course","The lights fade. No gameplay effect."),branch(1,"Observe","A peaceful moment. No gameplay effect.")}}}},
        {10,"Salvage Writ","A clerk offers a disputed salvage claim.",false,{
            {K::Option,"Exercise the claim?",0,-1,{branch(0,"Decline","The clerk closes the file."),branch(1,"Claim","Choose an opponent with a resource card.",{},1)}},
            {K::Player,"Take one random card from a chosen opponent.",1,-1,{branch(0,"Take","One random resource changes hands, if available.",{{E::TransferResource,1}})}}}}
    };
    static const bool validated = (validateEncounterDefinitions(cards),true);
    (void)validated;
    return cards;
}
const EncounterDefinition& encounterDefinition(int id)
{
    for (const auto& card : prototypeEncounters()) if (card.id == id) return card;
    throw std::invalid_argument("Unknown prototype encounter card.");
}
void validateEncounterDefinitions(const std::vector<EncounterDefinition>& cards)
{
    std::set<int> ids;
    for (const auto& card : cards) {
        if (card.id <= 0 || !ids.insert(card.id).second || card.nodes.empty() || card.nodes.size() > 8)
            throw std::invalid_argument("Invalid encounter definition.");
        if (card.title.empty() || card.title.size()>64 || card.introduction.empty() || card.introduction.size()>256
            || (!card.global && card.nodes.front().choice!=K::Option)) throw std::invalid_argument("Invalid encounter presentation/initial choice.");
        for (int i=0;i<static_cast<int>(card.nodes.size());++i) {
            const auto& node=card.nodes[i];
            if (static_cast<int>(node.choice)<0 || static_cast<int>(node.choice)>8 || node.prompt.empty() || node.prompt.size()>256
                || node.adversaryOffset==0 || std::abs(node.adversaryOffset)>2 || node.branches.empty() || node.branches.size()>8) throw std::invalid_argument("Missing encounter branches.");
            for (const auto& b : node.branches) {
                if (b.option<0 || b.next < -1 || (b.next!=-1 && (b.next<=i || b.next>=static_cast<int>(card.nodes.size()))) || b.effects.size()>4)
                    throw std::invalid_argument("Encounter branches must form a bounded forward graph.");
                if (b.label.empty() || b.label.size()>64 || b.outcome.empty() || b.outcome.size()>200
                    || static_cast<int>(b.condition)<0 || static_cast<int>(b.condition)>4)
                    throw std::invalid_argument("Invalid encounter branch.");
                if ((b.condition==C::CombatWon || b.condition==C::CombatLost) && node.choice!=K::Combat)
                    throw std::invalid_argument("Combat conditions need a combat decision.");
                for (const auto& effect:b.effects) {
                    if (static_cast<int>(effect.kind)<0 || static_cast<int>(effect.kind)>7 || effect.amount < -2 || effect.amount > 2
                        || effect.resource < -1 || effect.resource > 4)
                        throw std::invalid_argument("Invalid prototype effect.");
                    const bool kindMatches = effect.kind==E::Fame || effect.kind==E::NoEffect
                        || (effect.kind==E::GainResources && (effect.resource>=0 || node.choice==K::Resource))
                        || (effect.kind==E::PayResources && node.choice==K::Resources && effect.amount==node.amount)
                        || (effect.kind==E::TransferResource && node.choice==K::Player)
                        || (effect.kind==E::GainUpgrade && node.choice==K::UpgradeGain)
                        || (effect.kind==E::LoseUpgrade && node.choice==K::UpgradeLoss)
                        || (effect.kind==E::RestrictShip && node.choice==K::Ship);
                    if (!kindMatches) throw std::invalid_argument("Effect requires a matching typed decision.");
                }
            }
        }
    }
}
int EncounterProgress::decisionPlayer() const
{
    if (!active()) return 0;
    return choosingInitial() ? actors.at(initialChoices.size()) : actors.at(participant);
}
EncounterDeck::EncounterDeck(std::uint32_t seed) : random_(seed)
{
    for (const auto& card : prototypeEncounters()) draw_.push_back(card.id);
    std::shuffle(draw_.begin(),draw_.end(),random_);
}
int EncounterDeck::draw()
{
    if (current_) throw std::logic_error("An encounter card is already active.");
    if (draw_.empty()) {
        draw_.swap(discard_);
        if (draw_.empty()) throw std::logic_error("Encounter deck has no cards.");
        std::shuffle(draw_.begin(),draw_.end(),random_);
    }
    current_=draw_.back(); draw_.pop_back(); return *current_;
}
void EncounterDeck::discard()
{
    if (!current_) throw std::logic_error("No active encounter to discard.");
    discard_.push_back(*current_); current_.reset();
}

int maximumEncounterActions(int playerCount)
{
    int maximum=0;
    for(const auto& card:prototypeEncounters()) {
        const int actors=card.global?playerCount:(playerCount>=5?2:1);
        maximum=std::max(maximum,actors*(static_cast<int>(card.nodes.size())+2));
    }
    return maximum;
}
