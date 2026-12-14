#include "MatchTurnController.hpp"
#include <algorithm>
#include <istream>
#include <ostream>
#include <stdexcept>

namespace {
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
constexpr int index(FriendshipUse use) { return static_cast<int>(use); }
}
std::optional<FriendshipCardEntitlement> MatchTurnController::pendingFriendship(const StartingColonyDraft& state) const
{
    for (const auto& entitlement : state.boardState().friendshipCardEntitlements())
        if (!entitlement.claimed) return entitlement;
    return {};
}
bool MatchTurnController::used(int player, FriendshipUse use) const
{
    const auto it = friendshipUsage_.find(player);
    return it != friendshipUsage_.end() && it->second.turn[index(use)] == number_;
}
void MatchTurnController::recordUse(int player, FriendshipUse use, std::uint64_t revision)
{
    auto& usage = friendshipUsage_[player];
    require(!used(player,use), "Friendship ability already used this turn.");
    ++usage.count[index(use)]; usage.turn[index(use)] = number_; usage.revision[index(use)] = revision;
}
int MatchTurnController::tradeRate(const StartingColonyDraft& state, int player, ResourceCard resource) const
{ return supplyTradeRate(resource,state.boardState(),player,used(player,FriendshipUse::Goods)); }
std::string MatchTurnController::fameRejection(const StartingColonyDraft& state, int player) const
{
    if (phase_ != TurnPhase::TradeAndBuild || decisionPlayer() != player || pendingFriendship(state)) return "Wait for your Trade & Build opportunity.";
    if (!FriendshipCardRules::count(state.boardState(),player,FriendshipAbility::FameForSale)) return "Fame for Sale is not owned.";
    if (used(player,FriendshipUse::Fame)) return "Fame for Sale already used this turn.";
    const auto* hand = state.privateHand(player);
    if (!hand || (*hand)[static_cast<int>(ResourceCard::Goods)] < 1) return "Fame for Sale requires 1 Goods.";
    return {};
}
std::vector<int> MatchTurnController::helpingTargets(const StartingColonyDraft& state, int player) const
{
    std::vector<int> targets;
    if (phase_ != TurnPhase::TradeAndBuild || decisionPlayer() != player || pendingFriendship(state)
        || !FriendshipCardRules::count(state.boardState(),player,FriendshipAbility::HelpingHand)
        || used(player,FriendshipUse::Helping)) return targets;
    int higher = 0;
    for (const auto& [id, opponent] : state.players())
        if (id != player && state.setupVictoryPoints(id) > state.setupVictoryPoints(player)) {
            ++higher;
            if (opponent.resourceCount) targets.push_back(id);
        }
    if (higher < 2) targets.clear();
    return targets;
}
std::uint64_t MatchTurnController::cardActionCount(const BoardState& board) const
{
    std::uint64_t result = FriendshipCardRules::claimCount(board);
    for (const auto& [id, usage] : friendshipUsage_) for (int i = 1; i < 4; ++i) result += usage.count[i];
    return result;
}
void MatchTurnController::applyFriendship(const TurnRequest& request, int sender, StartingColonyDraft& state, HostResourceReserve& reserve)
{
    if (request.action == TurnAction::ClaimFriendshipCard) {
        const auto pending = pendingFriendship(state);
        require(pending && pending->ownerPlayerId == sender && phase_ == TurnPhase::Flight && sender == decisionPlayer(), "No card choice for this player.");
        const auto available = FriendshipCardRules::available(state.boardState(),pending->civilization);
        require(std::find(available.begin(),available.end(),*request.friendshipCard) != available.end(), "Card is unavailable or belongs to another civilization.");
        auto& station = state.board_.tradeStations_.at(pending->dock);
        station.friendshipCard = request.friendshipCard; station.friendshipCardClaimed = true; station.claimRevision = state.revision() + 1;
        if (flight_.result) flight_.speeds[sender] = effectiveShipSpeed(flight_.result->baseSpeed,state.players().at(sender))
            + FriendshipCardRules::speedBonus(state.boardState(),sender);
    } else if (request.action == TurnAction::BuyFame) {
        const auto error = fameRejection(state,sender);
        if (!error.empty()) throw std::runtime_error(error);
        ResourceHand payment{}; payment[static_cast<int>(ResourceCard::Goods)] = 1;
        --state.privateHands_.at(sender)[static_cast<int>(ResourceCard::Goods)]; reserve.returnSupply(payment);
        ++state.players_.at(sender).fameMedalPieces;
        recordUse(sender,FriendshipUse::Fame,state.revision()+1);
    } else if (request.action == TurnAction::HelpingHand) {
        const auto eligible = helpingTargets(state,sender);
        require(!request.helpingTargets.empty() && request.helpingTargets.size() <= 2, "Choose one or two opponents.");
        std::set<int> unique;
        for (int id : request.helpingTargets)
            require(unique.insert(id).second && std::find(eligible.begin(),eligible.end(),id) != eligible.end(), "Invalid Helping Hand target.");
        // The enclosing transaction copies the private RNG as well as all hands.
        for (int id : request.helpingTargets) {
            auto& victim = state.privateHands_.at(id);
            const auto resource = static_cast<int>(reserve.randomCard(victim));
            --victim[resource]; ++state.privateHands_.at(sender)[resource];
        }
        recordUse(sender,FriendshipUse::Helping,state.revision()+1);
        friendshipUsage_.at(sender).helpingTargets = request.helpingTargets;
    } else {
        require(phase_ == TurnPhase::ResolvingProduction && step_ == ProductionStep::GalacticRelief
            && report_.relief.contains(sender) && report_.relief.at(sender) == 0, "No Galactic Relief decision for this player.");
        if (request.reliefResource) {
            const int i = static_cast<int>(*request.reliefResource);
            require(reserve.supply()[i] > 0,"That supply pile is empty.");
            ResourceHand received{}; received[i] = 1; reserve.takeSupply(received); ++state.privateHands_.at(sender)[i];
        }
        report_.relief.at(sender) = request.reliefResource ? 1 : 2;
        recordUse(sender,FriendshipUse::Relief,state.revision()+1);
        if (!handSize(reserve.supply())) for (auto& [id, status] : report_.relief) if (!status) status = 2;
        if (std::none_of(report_.relief.begin(),report_.relief.end(),[](const auto& e) { return e.second == 0; })) finishProduction(state,reserve);
    }
}
void MatchTurnController::writeFriendship(std::ostream& out) const
{
    for (int id : order_) {
        const auto it = friendshipUsage_.find(id);
        const FriendshipUsage usage = it == friendshipUsage_.end() ? FriendshipUsage{} : it->second;
        for (int i=0;i<4;++i) out << ' ' << usage.count[i] << ' ' << usage.turn[i] << ' ' << usage.revision[i];
        out << ' ' << usage.helpingTargets.size();
        for (int target : usage.helpingTargets) out << ' ' << target;
        const auto relief = report_.relief.find(id);
        out << ' ' << (relief == report_.relief.end() ? -1 : relief->second);
        const auto bonus = report_.friendshipBonuses.find(id);
        for (int i=0;i<5;++i) out << ' ' << (bonus == report_.friendshipBonuses.end() ? 0 : bonus->second[i]);
    }
}
void MatchTurnController::readFriendship(std::istream& in, const StartingColonyDraft& state)
{
    const auto read = [&](int low, int high) { int n; require(bool(in>>n) && n>=low && n<=high,"Invalid Friendship Card state."); return n; };
    constexpr FriendshipAbility abilities[]{FriendshipAbility::GoodsExchange,FriendshipAbility::FameForSale,FriendshipAbility::HelpingHand,FriendshipAbility::GalacticRelief};
    std::set<std::uint64_t> revisions;
    for (const auto& record : encounter_.history) revisions.insert(record.revision);
    for (const auto& move:flight_.moves) revisions.insert(move.revision);
    if(flight_.shakeRevision) revisions.insert(flight_.shakeRevision);
    if(flight_.acknowledgmentRevision) revisions.insert(flight_.acknowledgmentRevision);
    for(const auto& [ship,revision]:flight_.stopped) revisions.insert(revision);
    for(const auto& [node,settlement]:state.boardState().settlements()) if(settlement.founding) revisions.insert(settlement.founding->revision);
    for(const auto& [dock,station]:state.boardState().tradeStations()) revisions.insert(station.foundingRevision);
    for (const auto& [node, settlement] : state.boardState().settlements())
        if (settlement.upgrade) require(revisions.insert(settlement.upgrade->revision).second, "Reused Spaceport revision.");
    // Docking is itself a Flight move; claims must have their own revision.
    int unclaimed=0;
    for(const auto& [dock,station]:state.boardState().tradeStations()) if(!station.friendshipCard) {
        ++unclaimed; require(station.foundingRevision==state.revision(),"Pending card choice is not the latest action.");
    }
    require(unclaimed<=1,"Multiple mandatory station choices outstanding.");
    for (const auto& [dock, station] : state.boardState().tradeStations()) if (station.friendshipCard) {
        require(revisions.insert(station.claimRevision).second,"Duplicate claim revision.");
        if (station.foundedTurn == number_) require(phase_ == TurnPhase::Flight,"Claim before Flight.");
    }
    for (int id : order_) {
        FriendshipUsage usage;
        for (int i=0;i<4;++i) {
            usage.count[i]=read(0,number_); usage.turn[i]=read(0,number_);
            usage.revision[i]=read(0,static_cast<int>(state.revision()));
            require((usage.count[i] == 0) == (usage.turn[i] == 0) && (usage.count[i] == 0) == (usage.revision[i] == 0)
                && usage.count[i] <= usage.turn[i],"Invalid ability usage progression.");
            if (!usage.count[i]) continue;
            require(revisions.insert(usage.revision[i]).second
                && FriendshipCardRules::count(state.boardState(),id,abilities[i],usage.revision[i]-1),"Use without prior card ownership.");
            int acquiredTurn=number_;
            for(const auto& [dock,station]:state.boardState().tradeStations())
                if(station.ship.ownerPlayerId==id && station.friendshipCard && FriendshipCardRules::definition(*station.friendshipCard)->ability==abilities[i])
                    acquiredTurn=std::min(acquiredTurn,station.foundedTurn);
            const int seat=static_cast<int>(std::find(order_.begin(),order_.end(),id)-order_.begin());
            const int seats=static_cast<int>(order_.size());
            const auto appearances=[&](int through,int offset) { return through<offset ? 0 : 1+(through-offset)/seats; };
            int allowed=usage.turn[i]-acquiredTurn;
            if(i!=3) {
                const int firstOffset=seat+1,secondOffset=(seat-3+seats)%seats+1;
                allowed=appearances(usage.turn[i],firstOffset)-appearances(acquiredTurn,firstOffset);
                if(pilot2()) allowed+=appearances(usage.turn[i],secondOffset)-appearances(acquiredTurn,secondOffset);
            }
            require(usage.count[i]<=allowed,"Ability count exceeds eligible turns since acquisition.");
            if (i != 3) {
                const int first=order_[(usage.turn[i]-1)%order_.size()];
                const int second=pilot2()?order_[(usage.turn[i]+2)%order_.size()]:0;
                require(id==first || id==second,"Ability used by inactive player.");
                if(usage.turn[i]==number_ && phase_==TurnPhase::Flight && flight_.shakeRevision) require(usage.revision[i]<flight_.shakeRevision,"Trade ability used after Flight began.");
                if (usage.turn[i]==number_) require(phase_>=TurnPhase::TradeAndBuild && (id==pilot1() || phase_==TurnPhase::Flight || pilotStage_==1),"Ability before Trade & Build.");
            }
        }
        const int targets=read(0,2);
        std::set<int> unique;
        for(int i=0;i<targets;++i) { const int target=read(1,6); require(target!=id && state.players().contains(target) && unique.insert(target).second,"Invalid Helping Hand targets."); usage.helpingTargets.push_back(target); }
        require((targets>0)==(usage.count[2]>0),"Missing Helping Hand targets.");
        if (usage != FriendshipUsage{}) friendshipUsage_.emplace(id,usage);
        const int relief=read(-1,2); if(relief>=0) report_.relief[id]=relief;
        ResourceHand bonus{}; for(int& n:bonus) n=read(0,1);
        for(int i=0;i<5;++i) if(bonus[i]) {
            const auto ability=static_cast<FriendshipAbility>(static_cast<int>(FriendshipAbility::OreProduction)+i);
            bool owned=false;
            for(const auto& [dock,station]:state.boardState().tradeStations())
                if(station.ship.ownerPlayerId==id && station.foundedTurn<number_ && station.friendshipCard
                    && FriendshipCardRules::definition(*station.friendshipCard)->ability==ability) owned=true;
            require(owned && total()!=0 && total()!=7 && report_.claims.contains(id) && report_.claims.at(id)[i]>1,"Invalid Green Folk production bonus.");
        }
        if(handSize(bonus)) report_.friendshipBonuses[id]=bonus;
        require(state.players().at(id).fameMedalPieces == (state.order().size() <= 4 ? 1 : 3) + usage.count[1] + state.players().at(id).encounterFame,"Fame disagrees with purchases.");
    }
    std::uint64_t goodsUses=0;
    for(const auto& [id,usage]:friendshipUsage_) goodsUses+=usage.count[0];
    require(goodsUses<=transactions_,"Merchant uses exceed supply transactions.");
    for(int id:order_) {
        bool reliefOwned=false;
        for(const auto& [dock,station]:state.boardState().tradeStations())
            if(station.ship.ownerPlayerId==id && station.foundedTurn<number_ && station.friendshipCard
                && FriendshipCardRules::definition(*station.friendshipCard)->ability==FriendshipAbility::GalacticRelief) reliefOwned=true;
        if(used(id,FriendshipUse::Relief)) require(report_.relief.contains(id) && report_.relief.at(id)!=0,"Relief use without resolved decision.");
        const bool eligible=total()!=0 && total()!=7 && reliefOwned && (!report_.awarded.contains(id) || handSize(report_.awarded.at(id))==0);
        require(eligible==report_.relief.contains(id),"Missing or invented Galactic Relief entitlement.");
    }
    bool pending=false;
    for(const auto& [id,status]:report_.relief) {
        require(total()!=7 && total()!=0 && FriendshipCardRules::count(state.boardState(),id,FriendshipAbility::GalacticRelief)
            && (!report_.awarded.contains(id) || handSize(report_.awarded.at(id))==0),"Invalid relief eligibility.");
        if(status==0) pending=true;
        if(status==1) require(used(id,FriendshipUse::Relief),"Relief award without action.");
    }
    require(pending == (step_==ProductionStep::GalacticRelief),"Invalid pending relief.");
    const auto pendingCard=pendingFriendship(state);
    if(pendingCard) require(phase_==TurnPhase::Flight && pendingCard->ownerPlayerId==decisionPlayer()
        && state.boardState().tradeStations().at(pendingCard->dock).foundedTurn==number_,"Unresolved card choice bypassed.");
}
