#include "LocalActionContext.hpp"

LocalActionContext LocalActionContext::query(const StartingColonyDraft& state, const MatchTurnController* turn,
    int local, bool pending, const board::BoardTopology* topology, std::optional<SectorContentsView> setup)
{
    LocalActionContext result;
    result.pending = pending;
    result.decisionPlayer = turn ? turn->decisionPlayer() : state.activePlayer();
    const bool own = local > 0 && local == result.decisionPlayer && !pending;
    if (!turn)
    {
        switch (state.phase())
        {
        case MatchSetupPhase::StartingColonies: result.activity = "select a starting colony"; result.setupPlacement = own; break;
        case MatchSetupPhase::StartingSpaceports: result.activity = "choose a spaceport"; result.setupPlacement = own; break;
        case MatchSetupPhase::StartingShips: result.activity = "deploy a starting ship"; result.setupPlacement = result.setupShips = own; break;
        case MatchSetupPhase::StartingMothershipUpgrades: result.activity = "select a mothership upgrade"; result.setupBonus = own; break;
        default: result.activity = "Waiting for synchronized starting resources..."; break;
        }
        return result;
    }
    switch (turn->phase())
    {
    case TurnPhase::AwaitingProductionRoll: result.roll = own; result.activity = "roll the dice"; break;
    case TurnPhase::TradeAndBuild: result.tradeAndBuild = own && state.privateHand(local); result.activity = "finish Trade & Build"; break;
    case TurnPhase::Flight:
        result.activity = "finish Flight";
        result.shake = own && turn->shakeRequired(state);
        result.encounter = own && turn->flight().encounter == EncounterState::EncounterPending;
        result.movement = own && turn->flight().result && !result.encounter;
        result.finishFlight = own && topology && setup && turn->finishFlightRejection(state, *topology, *setup).empty();
        break;
    case TurnPhase::ResolvingProduction:
        // A required response is authorized independently of the active pilot.
        result.discard = !pending && turn->pendingDiscards().contains(local) && state.privateHand(local);
        result.steal = own && turn->step() == ProductionStep::Steal;
        result.discardComplete = turn->step() == ProductionStep::Discards && turn->report().discarded.contains(local);
        result.activity = turn->step() == ProductionStep::Discards ? "Waiting for the remaining players to discard..."
            : turn->step() == ProductionStep::Steal ? "choose a steal target" : "Waiting for reserve resolution...";
        break;
    }
    return result;
}
std::string LocalActionContext::message(const std::string& name, int local) const
{
    if (pending) return "Waiting for host confirmation...";
    if (discard) return "YOU MUST DISCARD - choose the required cards.";
    if (!decisionPlayer)
        return discardComplete ? "Discard complete. Waiting for the remaining players..." : activity;
    if (local == decisionPlayer) return "YOUR TURN - " + activity + ".";
    return "Waiting for " + name + " to " + activity + "...";
}
