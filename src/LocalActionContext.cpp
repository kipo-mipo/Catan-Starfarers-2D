#include "LocalActionContext.hpp"

LocalActionContext LocalActionContext::query(const StartingColonyDraft& state, const MatchTurnController* turn,
    int local, bool pending, const board::BoardTopology* topology, std::optional<SectorContentsView> setup)
{
    LocalActionContext result;
    if (turn && turn->winner(state))
    {
        result.activity = "Game over: Player " + std::to_string(turn->winner(state)) + " wins!";
        return result;
    }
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
    if (turn->encounter().active()) {
        result.encounter = own && !turn->automaticAction(state);
        result.activity = "resolve the encounter";
        return result;
    }
    if (const auto choice = turn->pendingFriendship(state)) {
        result.decisionPlayer = choice->ownerPlayerId;
        result.friendshipChoice = local == choice->ownerPlayerId && !pending;
        result.activity = "choose a Friendship Card";
        return result;
    }
    if (turn->step() == ProductionStep::GalacticRelief) {
        result.relief = !pending && turn->report().relief.contains(local) && turn->report().relief.at(local) == 0;
        result.decisionPlayer = 0;
        for (const auto& [id,status] : turn->report().relief) if (!status) { result.decisionPlayer = id; break; }
        result.activity = "choose a Galactic Relief resource";
        return result;
    }
    switch (turn->phase())
    {
    case TurnPhase::AwaitingProductionRoll: result.activity = "rolling production dice"; break;
    case TurnPhase::TradeAndBuild:
        result.tradeAndBuild = own && state.privateHand(local);
        result.activity = "finish Trade & Build";
        if (!pending && state.privateHand(local) && turn->tradingPermission() == TradingPermission::SupplyAndPlayers)
        {
            const auto& trade = turn->pendingTrade();
            result.offerTrade = own && !trade;
            result.manageTrade = own && trade && trade->active == local;
            result.finalizeTrade = result.manageTrade && trade->agreed();
            result.respondTrade = turn->mayRespond(local, TurnAction::AcceptPlayerTrade);
            result.withdrawTrade = turn->mayRespond(local, TurnAction::WithdrawPlayerTrade);
        }
        break;
    case TurnPhase::Flight:
        result.activity = "finish Flight";
        if (turn->shakeRequired(state)) result.activity = "shaking the mothership";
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
    if (activity=="rolling production dice" || activity=="shaking the mothership") return name+" is "+activity+".";
    if (respondTrade) return name + " has sent you a trade offer.";
    if (withdrawTrade) return "Waiting for " + name + " to finalize the trade...";
    if (relief) return "GALACTIC RELIEF - choose one resource or decline.";
    if (discard) return "YOU MUST DISCARD - choose the required cards.";
    if (!decisionPlayer)
        return discardComplete ? "Discard complete. Waiting for the remaining players..." : activity;
    if (local == decisionPlayer) return "YOUR TURN - " + activity + ".";
    return "Waiting for " + name + " to " + activity + "...";
}

std::string LocalActionContext::shipRejection(const StartingColonyDraft& state, int local, ShipType type, board::VertexCoord node)
{
    if (state.phase() == MatchSetupPhase::StartingShips)
    {
        if (auto reason = shipStockRejection(type, state.boardState(), local); !reason.empty()) return reason;
        return state.shipRejection(local, type, node);
    }
    const auto* hand = state.privateHand(local);
    if (!hand) return "Waiting for hand.";
    return state.constructionRejection(local, {type,node}, *hand);
}

bool LocalActionContext::canLaunch(const StartingColonyDraft& state, int local, board::VertexCoord node)
{
    return shipRejection(state,local,ShipType::Colony,node).empty()
        || shipRejection(state,local,ShipType::Trade,node).empty();
}
