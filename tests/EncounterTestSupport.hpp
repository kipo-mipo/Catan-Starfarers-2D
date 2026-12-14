#pragma once
#include "MatchTurnController.hpp"
#include <algorithm>
// A legal, conservative response for regression fixtures. Uses real host actions.
inline TurnRequest encounterTestRequest(const MatchTurnController& turn,const StartingColonyDraft& state,int preferred=-1)
{
    auto choices=turn.encounterChoices(state);
    if(choices.empty()) throw std::runtime_error("No legal encounter response in fixture.");
    int value=choices.front().first;
    for(const auto& c:choices) if(c.first==preferred) value=preferred;
    // Preserve Boosters when an equipment-loss regression permits another module.
    if(turn.encounterDecision().kind==EncounterChoiceKind::UpgradeLoss && choices.size()>1) value=choices.back().first;
    TurnRequest request{TurnAction::ChooseEncounter}; request.encounterChoice=turn.encounterDecision(value);
    if(request.encounterChoice->kind==EncounterChoiceKind::Resources) {
        int left=encounterDefinition(turn.encounter().card).nodes.at(turn.encounter().node).amount;
        const auto* hand=state.privateHand(turn.decisionPlayer());
        if(!hand) throw std::runtime_error("Payment fixture needs recipient hand.");
        for(int i=0;i<5;++i) { request.encounterChoice->cards[i]=std::min(left,hand->at(i)); left-=request.encounterChoice->cards[i]; }
    }
    return request;
}
inline void resolveTestEncounter(MatchTurnController& turn,StartingColonyDraft& state,HostResourceReserve& reserve,
    const board::BoardTopology& topology,SectorContentsView setup)
{
    while(turn.encounter().active() && !turn.winner(state)) {
        std::string error;
        if(!turn.apply(encounterTestRequest(turn,state),turn.decisionPlayer(),state,reserve,topology,setup,error)) throw std::runtime_error(error);
    }
}
