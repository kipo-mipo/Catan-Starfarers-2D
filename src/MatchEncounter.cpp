#include "MatchTurnController.hpp"
#include <algorithm>
#include <iomanip>
#include <istream>
#include <ostream>
#include <stdexcept>

namespace {
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
using K = EncounterChoiceKind;
using E = EncounterEffectKind;
using C = EncounterCondition;
constexpr int privateResourceSelection = -2;
int adversaryFor(const std::vector<int>& order, int actor, int offset)
{
    const int other = encounterNeighbor(order, actor, offset);
    // Prototype role policy: a two-seat second-neighbor role uses the other
    // player, rather than making the pilot represent both sides of one fight.
    return other == actor ? encounterNeighbor(order, actor, offset < 0 ? -1 : 1) : other;
}
const EncounterNode& nodeFor(const EncounterProgress& e)
{ return encounterDefinition(e.card).nodes.at(e.choosingInitial() ? 0 : e.node); }
std::vector<int> requiredActors(const EncounterDefinition& definition, const std::vector<int>& pilots,
    const std::vector<int>& order, const std::map<int, MatchPlayerState>& players)
{
    if (!definition.global) return pilots;
    std::vector<int> actors;
    for (int id : order) {
        // A mothership with no physical modules is unaffected by global damage.
        // It must not block everyone else waiting for a meaningless response.
        if (definition.nodes.front().choice == K::UpgradeLoss
            && std::accumulate(players.at(id).equipment.begin(), players.at(id).equipment.end(), 0) == 0) continue;
        actors.push_back(id);
    }
    return actors;
}
int nodeLimit(const EncounterDefinition& d, int players)
{ return players * (static_cast<int>(d.nodes.size()) + 2); }
}
void MatchTurnController::beginEncounter(StartingColonyDraft& state)
{
    require(!encounter_.id, "This Flight already drew an encounter.");
    encounter_.id = flight_.shakeRevision;
    encounter_.card = encounterDeck_.draw();
    if (encounterCycle_.size() == prototypeEncounters().size()) encounterCycle_.clear();
    require(std::find(encounterCycle_.begin(), encounterCycle_.end(), encounter_.card) == encounterCycle_.end(), "Duplicate physical encounter card.");
    encounterCycle_.push_back(encounter_.card); ++encounterDraws_;
    for (int id : {pilot1(), pilot2()})
        if (id && state.boardState().shipCount(id)) encounter_.pilots.push_back(id);
    require(!encounter_.pilots.empty(), "A pilot without ships cannot encounter.");
    encounter_.before = state.players();
    encounter_.actors = requiredActors(encounterDefinition(encounter_.card), encounter_.pilots, order_, encounter_.before);
    if (encounter_.actors.empty()) {
        encounter_.complete = true;
        flight_.encounter = EncounterState::Complete;
        flight_.acknowledgmentRevision = flight_.shakeRevision;
        encounterDeck_.discard();
    }
}
EncounterDecision MatchTurnController::encounterDecision(int value) const
{
    require(encounter_.active(), "No active encounter.");
    return {encounter_.id, static_cast<std::uint32_t>(encounter_.history.size()),
        !encounter_.choosingInitial() && encounter_.node == -1 ? K::Continue : nodeFor(encounter_).choice, value, {}};
}
std::vector<std::pair<int, std::string>> MatchTurnController::encounterChoices(const StartingColonyDraft& state) const
{
    std::vector<std::pair<int,std::string>> result;
    if (!encounter_.active() || winner(state)) return result;
    if (!encounter_.choosingInitial() && encounter_.node == -1) return {{0,"Continue"}};
    const auto& node = nodeFor(encounter_);
    const int actor = encounter_.decisionPlayer();
    const auto& player = state.players().at(actor);
    switch (node.choice) {
    case K::Option:
        for (const auto& b : node.branches) {
            if (b.next >= 0) {
                const auto& next = encounterDefinition(encounter_.card).nodes[b.next];
                if (next.choice == K::Resources && player.resourceCount < next.amount) continue;
            }
            if (std::none_of(result.begin(),result.end(),[&](const auto& p) { return p.first == b.option; })) result.emplace_back(b.option,b.label);
        }
        break;
    case K::Resources: result.emplace_back(0,"Confirm payment"); break;
    case K::Resource:
        for (int i=0;i<5;++i) if (supply_[i] >= node.amount) result.emplace_back(i,resourceName(static_cast<ResourceCard>(i)));
        break;
    case K::UpgradeGain: case K::UpgradeLoss:
        for (int i=0;i<3;++i) if (node.choice == K::UpgradeGain ? player.equipment[i] < equipmentCaps[i] : player.equipment[i] > 0)
            result.emplace_back(i,upgradeName(static_cast<ShipUpgrade>(i)));
        break;
    case K::Ship:
        for (const auto& [id,ship] : state.boardState().ships()) if (ship.ownerPlayerId == actor)
            result.emplace_back(static_cast<int>(id),"Ship #"+std::to_string(id));
        break;
    case K::Player:
        for (int id : order_) if (id != actor && state.players().at(id).resourceCount) result.emplace_back(id,"Player #"+std::to_string(id));
        break;
    case K::Combat: result.emplace_back(0,"Roll combat"); break;
    case K::Continue: result.emplace_back(0,"Continue"); break;
    }
    if (result.empty()) result.emplace_back(-1,"Continue - no eligible choice");
    return result;
}
bool MatchTurnController::encounterRestricted(std::uint32_t ship) const
{
    for (const auto& record : encounter_.history) for (const auto& effect : record.effects)
        if (effect.restrictedShip == ship) return true;
    return false;
}
void MatchTurnController::resolveEncounterNode(int value, const ResourceHand& cards, StartingColonyDraft& state,
    HostResourceReserve& reserve, EncounterRecord& record)
{
    const auto& node = encounterDefinition(encounter_.card).nodes.at(encounter_.node);
    const int actor = encounter_.actors.at(encounter_.participant);
    auto& player = state.players_.at(actor);
    const int adversary = adversaryFor(order_,actor,node.adversaryOffset);
    if (node.choice == K::Combat)
        record.combat = rollCombat(encounterDeck_.random(),actor,adversary,player.equipment[2],
            FriendshipCardRules::cannonBonus(state.boardState(),actor),state.players_.at(adversary).equipment[2],
            FriendshipCardRules::cannonBonus(state.boardState(),adversary));
    const auto matches = [&](const EncounterBranch& b) {
        if (node.choice == K::Option && b.option != value) return false;
        switch (b.condition) {
        case C::Always: return true;
        case C::CombatWon: return record.combat && record.combat->won();
        case C::CombatLost: return record.combat && !record.combat->won();
        case C::Faster: return player.equipment[0] > state.players_.at(adversary).equipment[0];
        case C::NotFaster: return player.equipment[0] <= state.players_.at(adversary).equipment[0];
        }
        return false;
    };
    const auto branch = std::find_if(node.branches.begin(),node.branches.end(),matches);
    require(branch != node.branches.end(), "No matching encounter branch.");
    record.outcome = branch->outcome;
    EncounterDelta delta; delta.player = actor;
    for (const auto& effect : branch->effects) {
        auto& hand = state.privateHands_.at(actor);
        switch (effect.kind) {
        case E::PayResources:
            require(handSize(cards) == effect.amount, "Select the exact offer quantity.");
            for (int i=0;i<5;++i) require(cards[i]>=0 && cards[i]<=hand[i], "Offer exceeds your private hand.");
            reserve.returnSupply(cards);
            for (int i=0;i<5;++i) hand[i] -= cards[i];
            delta.resources -= effect.amount;
            break;
        case E::GainResources: {
            const int resource = effect.resource >= 0 ? effect.resource : value;
            // Prototype policy: a specific award is capped by the available supply.
            // Selected awards offer only fulfillable quantities. Empty choices do nothing.
            if (resource < 0) { record.outcome = "No resource is available; no award."; break; }
            ResourceHand gain{}; gain.at(resource) = std::min(effect.amount,reserve.supply().at(resource));
            reserve.takeSupply(gain); hand.at(resource) += gain.at(resource); delta.resources += gain.at(resource);
            if (!gain.at(resource)) record.outcome += " Supply empty: no card awarded.";
            break;
        }
        case E::Fame: {
            const int change = std::max(-player.fameMedalPieces,effect.amount);
            player.fameMedalPieces += change; delta.fame += change;
            break;
        }
        case E::GainUpgrade: case E::LoseUpgrade:
            if (value >= 0) {
                const int change = effect.kind == E::GainUpgrade ? 1 : -1;
                require(value<3 && player.equipment[value]+change>=0 && player.equipment[value]+change<=equipmentCaps[value], "Illegal physical upgrade.");
                player.equipment[value] += change; delta.equipment[value] += change;
                if (change < 0) ++player.encounterEquipmentLost[value];
            } else record.outcome = "No eligible physical upgrade; no equipment change.";
            break;
        case E::RestrictShip:
            if (value >= 0) {
                const auto* ship = state.boardState().findShip(value);
                require(ship && ship->ownerPlayerId == actor, "Choose your own active ship.");
                delta.restrictedShip = static_cast<std::uint32_t>(value);
            } else record.outcome = "No active ship; no movement restriction.";
            break;
        case E::TransferResource:
            if (value >= 0) {
                require(value != actor && state.players_.contains(value), "Choose another player.");
                auto& victim = state.privateHands_.at(value);
                // Encounter RNG is independent even for a random private transfer.
                const int selection = std::uniform_int_distribution<int>(0,handSize(victim)-1)(encounterDeck_.random());
                int index=selection, resource=0;
                while (index >= victim[resource]) index -= victim[resource++];
                --victim[resource]; ++hand[resource]; ++delta.resources;
                --state.players_.at(value).encounterResources;
                record.effects.push_back({value,-1});
            } else record.outcome = "No opponent has a card; no transfer.";
            break;
        case E::NoEffect: break;
        }
    }
    player.encounterFame += delta.fame; player.encounterResources += delta.resources;
    for (int i=0;i<3;++i) player.encounterEquipment[i] += delta.equipment[i];
    if (delta.resources || delta.fame || delta.equipment != std::array<int,3>{} || delta.restrictedShip) record.effects.push_back(delta);
    encounter_.node = branch->next;
    // A global off-turn reward cannot win for a nonpilot. Pilots win in encounter order.
    if (std::find(encounter_.pilots.begin(),encounter_.pilots.end(),actor)!=encounter_.pilots.end()
        && state.setupVictoryPoints(actor)>=state.settings_.victoryPointsToWin) encounterWinner_=actor;
}
void MatchTurnController::applyEncounter(const EncounterDecision& decision, int sender, StartingColonyDraft& state, HostResourceReserve& reserve)
{
    require(phase_ == TurnPhase::Flight && encounter_.active() && sender == encounter_.decisionPlayer(), "Wrong encounter actor or phase.");
    require(decision.encounter == encounter_.id && decision.step == encounter_.history.size(), "Stale or repeated encounter decision.");
    require(decision.kind == encounterDecision().kind, "Wrong encounter decision kind.");
    const auto choices = encounterChoices(state);
    require(std::any_of(choices.begin(),choices.end(),[&](const auto& c) { return c.first==decision.value; }), "Illegal encounter selection.");
    EncounterRecord record{state.revision()+1,sender,encounter_.choosingInitial()?0:encounter_.node,decision.value,decision.kind};
    // The host resolves the exact selection, but public history retains only its count.
    if (decision.kind == K::Resource && decision.value >= 0) record.value = privateResourceSelection;
    const auto supplyBefore = reserve.supply();
    if (encounter_.choosingInitial()) {
        encounter_.initialChoices.push_back(decision.value);
        record.outcome = "Initial choice committed.";
        if (!encounter_.choosingInitial()) resolveEncounterNode(encounter_.initialChoices[0],{},state,reserve,record);
    } else if (encounter_.node == -1) {
        ++encounter_.participant;
        if (encounter_.participant == static_cast<int>(encounter_.actors.size())) {
            encounter_.complete = true;
            flight_.encounter = EncounterState::Complete;
            flight_.acknowledgmentRevision = state.revision()+1;
            encounterDeck_.discard(); record.outcome = "Encounter complete. Resume Flight.";
        } else {
            encounter_.node = 0;
            if (!encounterDefinition(encounter_.card).global)
                resolveEncounterNode(encounter_.initialChoices[encounter_.participant],{},state,reserve,record);
            else record.outcome = "The next player resolves the global event.";
        }
    } else resolveEncounterNode(decision.value,decision.cards,state,reserve,record);
    for (int i=0;i<5;++i) encounterSupply_[i] += reserve.supply()[i]-supplyBefore[i];
    for (int id : {pilot1(),pilot2()}) if (id) flight_.speeds[id] = effectiveShipSpeed(flight_.result->baseSpeed,state.players_.at(id))
        + FriendshipCardRules::speedBonus(state.boardState(),id);
    encounter_.history.push_back(std::move(record)); ++flightActions_;
}

void MatchTurnController::writeEncounter(std::ostream& out) const
{
    out << ' ' << encounterDraws_ << ' ' << encounterCycle_.size();
    for (int id : encounterCycle_) out << ' ' << id;
    out << ' ' << encounterWinner_;
    for (int n : encounterSupply_) out << ' ' << n;
    const auto& e = encounter_;
    out << ' ' << e.id;
    if (!e.id) return;
    out << ' ' << e.card << ' ' << e.participant << ' ' << e.node << ' ' << e.complete;
    for (const auto* list : {&e.pilots,&e.actors,&e.initialChoices}) {
        out << ' ' << list->size(); for (int id : *list) out << ' ' << id;
    }
    for (int id : order_) {
        const auto& p = e.before.at(id);
        for (int n : p.equipment) out << ' ' << n;
        out << ' ' << p.resourceCount << ' ' << p.fameMedalPieces;
        for (int n : p.encounterEquipment) out << ' ' << n;
        for (int n : p.encounterEquipmentLost) out << ' ' << n;
        out << ' ' << p.encounterFame << ' ' << p.encounterResources;
    }
    out << ' ' << e.history.size();
    for (const auto& r : e.history) {
        out << ' ' << r.revision << ' ' << r.actor << ' ' << r.node << ' ' << r.value << ' ' << static_cast<int>(r.kind)
            << ' ' << std::quoted(r.outcome) << ' ' << bool(r.combat);
        if (r.combat) {
            out << ' ' << r.combat->pilot << ' ' << r.combat->adversary;
            for (const auto* roll : {&r.combat->active,&r.combat->opposing})
                out << ' ' << static_cast<int>(roll->balls.first) << ' ' << static_cast<int>(roll->balls.second) << ' ' << roll->cannons << ' ' << roll->scientist;
        }
        out << ' ' << r.effects.size();
        for (const auto& d : r.effects) {
            out << ' ' << d.player << ' ' << d.resources << ' ' << d.fame;
            for (int n : d.equipment) out << ' ' << n;
            out << ' ' << d.restrictedShip;
        }
    }
}

void MatchTurnController::readEncounter(std::istream& in, const StartingColonyDraft& state)
{
    const auto read = [&](int low,int high) { int n=0; require(bool(in>>n)&&n>=low&&n<=high,"Invalid encounter snapshot field."); return n; };
    encounterDraws_=read(0,number_);
    const int cycle=read(0,static_cast<int>(prototypeEncounters().size()));
    require(cycle == (encounterDraws_ ? (encounterDraws_-1)%prototypeEncounters().size()+1 : 0),"Invalid encounter recycle progress.");
    std::set<int> cards;
    for(int i=0;i<cycle;++i) { const int id=read(1,static_cast<int>(prototypeEncounters().size())); encounterDefinition(id); require(cards.insert(id).second,"Repeated physical card before recycle."); encounterCycle_.push_back(id); }
    encounterWinner_=read(0,6);
    require(!encounterWinner_ || state.players().contains(encounterWinner_),"Unknown encounter winner.");
    for(int& n:encounterSupply_) n=read(-2*static_cast<int>(state.revision()),2*static_cast<int>(state.revision()));
    int netResources=0;
    for(const auto& [id,p]:state.players()) {
        netResources+=p.encounterResources;
        require(std::abs(p.encounterFame)<=2*static_cast<int>(encounterDraws_) && std::abs(p.encounterResources)<=2*static_cast<int>(encounterDraws_), "Encounter accounting exceeds draws.");
        for(int n:p.encounterEquipment) require(std::abs(n)<=static_cast<int>(encounterDraws_), "Equipment accounting exceeds draws.");
        for(int n:p.encounterEquipmentLost) require(n>=0 && n<=static_cast<int>(encounterDraws_), "Equipment losses exceed draws.");
    }
    require(handSize(encounterSupply_)==-netResources, "Encounter resources do not conserve cards.");
    auto& e=encounter_;
    e.id=read(0,static_cast<int>(state.revision()));
    if(!e.id) { require(!encounterWinner_,"Winner without encounter."); return; }
    e.card=read(1,static_cast<int>(prototypeEncounters().size()));
    require(!encounterCycle_.empty() && encounterCycle_.back()==e.card,"Encounter differs from drawn card.");
    const auto& definition=encounterDefinition(e.card);
    e.participant=read(0,static_cast<int>(order_.size())); e.node=read(-1,static_cast<int>(definition.nodes.size())-1); e.complete=read(0,1)!=0;
    const int pilots=read(1,pilot2()?2:1);
    for(int i=0;i<pilots;++i) e.pilots.push_back(read(1,6));
    const int actors=read(definition.global?0:1,static_cast<int>(order_.size()));
    for(int i=0;i<actors;++i) e.actors.push_back(read(1,6));
    const int choices=read(0,definition.global?0:actors);
    for(int i=0;i<choices;++i) e.initialChoices.push_back(read(0,7));
    for(int id:order_) {
        auto& p=e.before[id]; p.playerId=id; p.bonus=state.players().at(id).bonus;
        for(int i=0;i<3;++i) p.equipment[i]=read(0,equipmentCaps[i]);
        p.resourceCount=read(0,140); p.fameMedalPieces=read(0,20000000);
        for(int& n:p.encounterEquipment) n=read(-2*static_cast<int>(e.id),2*static_cast<int>(e.id));
        for(int& n:p.encounterEquipmentLost) n=read(0,static_cast<int>(encounterDraws_));
        p.encounterFame=read(-2*static_cast<int>(e.id),2*static_cast<int>(e.id));
        p.encounterResources=read(-2*static_cast<int>(e.id),2*static_cast<int>(e.id));
    }
    require(e.actors==requiredActors(definition,e.pilots,order_,e.before),"Wrong encounter actors.");
    auto running=e.before;
    EncounterProgress replay; replay.id=e.id; replay.card=e.card; replay.pilots=e.pilots; replay.actors=e.actors; replay.complete=e.actors.empty();
    const int count=read(0,nodeLimit(definition,actors));
    int won=0;
    for(int i=0;i<count;++i) {
        EncounterRecord r;
        r.revision=read(1,static_cast<int>(state.revision())); r.actor=read(1,6); r.node=read(-1,static_cast<int>(definition.nodes.size())-1);
        r.value=read(-2,114); r.kind=static_cast<K>(read(0,8));
        require(bool(in>>std::quoted(r.outcome))&&r.outcome.size()<=256,"Invalid revealed encounter text.");
        require(!replay.complete && !won && r.revision==e.id+i+1 && r.actor==replay.decisionPlayer()
            && r.node==(replay.choosingInitial()?0:replay.node),"Invalid encounter decision order.");
        const auto expectedKind=!replay.choosingInitial() && replay.node==-1?K::Continue:nodeFor(replay).choice;
        require(r.kind==expectedKind,"Encounter phase skipped.");
        if(r.kind==K::Resource) require(r.value==privateResourceSelection || r.value==-1,"Public resource selection must be redacted.");
        else require(r.value>=-1,"Unexpected private selection marker.");
        if(r.kind==K::Combat || r.kind==K::Resources) require(r.value==0,"Invalid confirmation value.");
        if(read(0,1)) {
            CombatResult combat; combat.pilot=read(1,6); combat.adversary=read(1,6);
            for(auto* roll:{&combat.active,&combat.opposing}) {
                const auto a=static_cast<MothershipBall>(read(0,4)), b=static_cast<MothershipBall>(read(0,4));
                roll->balls=interpretPhysicalBalls(a,b); roll->cannons=read(0,6); roll->scientist=read(0,5);
            }
            r.combat=combat;
        }
        const int effects=read(0,4);
        for(int j=0;j<effects;++j) {
            EncounterDelta d; d.player=read(1,6); d.resources=read(-2,2); d.fame=read(-2,2);
            for(int& n:d.equipment) n=read(-1,1);
            d.restrictedShip=read(0,114); r.effects.push_back(d);
        }
        int resolvedValue=r.value;
        bool resolve=true;
        if(replay.choosingInitial()) {
            const auto& node=definition.nodes[0];
            require(std::any_of(node.branches.begin(),node.branches.end(),[&](const auto& b){return b.option==r.value;}),"Unknown initial option.");
            replay.initialChoices.push_back(r.value);
            resolve=!replay.choosingInitial();
            if(resolve) resolvedValue=replay.initialChoices[0];
        } else if(replay.node==-1) {
            require(r.value==0,"Invalid result acknowledgment.");
            ++replay.participant;
            if(replay.participant==actors) { replay.complete=true; resolve=false; }
            else {
                replay.node=0; resolve=!definition.global;
                if(resolve) resolvedValue=replay.initialChoices[replay.participant];
            }
        }
        if(!resolve) {
            require(!r.combat && r.effects.empty(),"Effects before commitment or after completion.");
            const std::string expected=replay.complete?"Encounter complete. Resume Flight.":
                replay.choosingInitial()?"Initial choice committed.":"The next player resolves the global event.";
            require(r.outcome==expected,"Unexpected hidden result.");
        } else {
            const int actor=replay.actors.at(replay.participant);
            auto& player=running.at(actor);
            const auto& node=definition.nodes.at(replay.node);
            const int other=adversaryFor(order_,actor,node.adversaryOffset);
            require(bool(r.combat)==(node.choice==K::Combat),"Missing or unsolicited combat.");
            if(r.combat) {
                require(r.combat->pilot==actor && r.combat->adversary==other,"Wrong combat roles.");
                require(r.combat->active.cannons==player.equipment[2] && r.combat->opposing.cannons==running.at(other).equipment[2]
                    && r.combat->active.scientist==FriendshipCardRules::cannonBonus(state.boardState(),actor,r.revision-1)
                    && r.combat->opposing.scientist==FriendshipCardRules::cannonBonus(state.boardState(),other,r.revision-1),"Combat strength disagrees with equipment.");
            }
            const auto matches=[&](const EncounterBranch& b) {
                if(node.choice==K::Option && b.option!=resolvedValue) return false;
                switch(b.condition) {
                case C::Always:return true;
                case C::CombatWon:return r.combat&&r.combat->won();
                case C::CombatLost:return r.combat&&!r.combat->won();
                case C::Faster:return player.equipment[0]>running.at(other).equipment[0];
                case C::NotFaster:return player.equipment[0]<=running.at(other).equipment[0];
                } return false;
            };
            const auto branch=std::find_if(node.branches.begin(),node.branches.end(),matches);
            require(branch!=node.branches.end(),"Invalid committed branch.");
            std::vector<EncounterDelta> expected;
            EncounterDelta delta; delta.player=actor;
            std::string outcome=branch->outcome;
            for(const auto& effect:branch->effects) {
                switch(effect.kind) {
                case E::PayResources: require(resolvedValue==0 && player.resourceCount>=effect.amount,"Unaffordable public offer."); delta.resources-=effect.amount; break;
                case E::GainResources: {
                    const int resource=effect.resource>=0?effect.resource:resolvedValue;
                    require((resource==privateResourceSelection && node.choice==K::Resource) || (resource>=-1 && resource<5),"Invalid awarded resource.");
                    if(resource==-1) outcome="No resource is available; no award.";
                    else {
                        // Specific awards may be short; private affordability stays host-owned.
                        int actual=effect.amount;
                        if(effect.resource>=0 && r.outcome.ends_with(" Supply empty: no card awarded.")) { actual=0; outcome+=" Supply empty: no card awarded."; }
                        delta.resources+=actual;
                    }
                    break;
                }
                case E::Fame: delta.fame+=std::max(-player.fameMedalPieces,effect.amount); break;
                case E::GainUpgrade: case E::LoseUpgrade: {
                    const bool gain=effect.kind==E::GainUpgrade;
                    if(resolvedValue==-1) {
                        for(int k=0;k<3;++k) require(gain?player.equipment[k]==equipmentCaps[k]:player.equipment[k]==0,"Skipped legal equipment choice.");
                        outcome="No eligible physical upgrade; no equipment change.";
                    } else {
                        require(resolvedValue>=0 && resolvedValue<3,"Invalid equipment type.");
                        const int change=gain?1:-1;
                        require(player.equipment[resolvedValue]+change>=0 && player.equipment[resolvedValue]+change<=equipmentCaps[resolvedValue],"Impossible equipment change.");
                        delta.equipment[resolvedValue]+=change;
                    } break;
                }
                case E::RestrictShip:
                    if(resolvedValue==-1) { require(!state.boardState().shipCount(actor),"Skipped ship choice."); outcome="No active ship; no movement restriction."; }
                    else {
                        const auto* ship=state.boardState().historicalShip(resolvedValue);
                        require(ship&&ship->ownerPlayerId==actor&&ship->builtRevision<e.id,"Restriction on invalid ship.");
                        delta.restrictedShip=resolvedValue;
                    } break;
                case E::TransferResource:
                    if(resolvedValue==-1) {
                        for(const auto& [id,p]:running) if(id!=actor) require(!p.resourceCount,"Skipped eligible transfer.");
                        outcome="No opponent has a card; no transfer.";
                    } else {
                        require(running.contains(resolvedValue)&&resolvedValue!=actor&&running.at(resolvedValue).resourceCount>0,"Invalid transfer target.");
                        ++delta.resources; expected.push_back({resolvedValue,-1});
                    } break;
                case E::NoEffect: break;
                }
            }
            if(delta.resources||delta.fame||delta.equipment!=std::array<int,3>{}||delta.restrictedShip) expected.push_back(delta);
            require(r.effects==expected && r.outcome==outcome,"Encounter outcome or effects changed.");
            replay.node=branch->next;
        }
        for(const auto& d:r.effects) {
            auto& p=running.at(d.player); p.resourceCount+=d.resources; p.encounterResources+=d.resources;
            p.fameMedalPieces+=d.fame; p.encounterFame+=d.fame;
            for(int k=0;k<3;++k) { p.equipment[k]+=d.equipment[k]; p.encounterEquipment[k]+=d.equipment[k]; if(d.equipment[k]<0) ++p.encounterEquipmentLost[k]; }
        }
        if(resolve) {
            const int actor=replay.actors.at(replay.participant);
            if(std::find(e.pilots.begin(),e.pilots.end(),actor)!=e.pilots.end()) {
                // Encounter histories finish before any movement changes board scores.
                auto scoring=state;
                scoring.players_.at(actor).fameMedalPieces=running.at(actor).fameMedalPieces;
                std::erase_if(scoring.board_.liberations_,[&](const auto& entry){return entry.second.revision>r.revision;});
                std::erase_if(scoring.board_.settlements_,[&](const auto& entry){return entry.second.founding && entry.second.founding->revision>r.revision;});
                std::erase_if(scoring.board_.tradeStations_,[&](const auto& entry){return entry.second.foundingRevision>r.revision;});
                for (auto& [node, settlement] : scoring.board_.settlements_)
                    if (settlement.upgrade && settlement.upgrade->revision > r.revision) settlement.type = SettlementType::Colony;
                const int points=scoring.setupVictoryPoints(actor);
                if(points>=state.settings_.victoryPointsToWin) won=actor;
            }
        }
        replay.history.push_back(r); e.history.push_back(std::move(r));
    }
    require(e.initialChoices==replay.initialChoices && e.participant==replay.participant && e.node==replay.node && e.complete==replay.complete,"Encounter progression disagrees with committed choices.");
    require(encounterWinner_==won,"Invalid encounter victory.");
    for(int id:order_) {
        const auto& p=state.players().at(id); const auto& expected=running.at(id);
        require(p.encounterEquipment==expected.encounterEquipment && p.encounterEquipmentLost==expected.encounterEquipmentLost && p.encounterFame==expected.encounterFame
            && p.encounterResources==expected.encounterResources,"Encounter accounting disagrees with history.");
        if(phase_==TurnPhase::Flight) require(p.equipment==expected.equipment && p.fameMedalPieces==expected.fameMedalPieces && p.resourceCount==expected.resourceCount,"Equipment/fame changed outside encounter history.");
    }
}
bool MatchTurnController::extendsEncounter(const MatchTurnController& old, const StartingColonyDraft& state, const StartingColonyDraft& previous) const
{
    if(encounterDraws_<old.encounterDraws_ || encounterDraws_-old.encounterDraws_>static_cast<std::uint64_t>(number_-old.number_+1)) return false;
    if(encounterDraws_==old.encounterDraws_ && encounterCycle_!=old.encounterCycle_) return false;
    if(encounterDraws_==old.encounterDraws_ && flight_.turn!=old.flight_.turn) {
        if(encounterSupply_!=old.encounterSupply_) return false;
        for(int id:order_) {
            const auto& a=state.players().at(id);const auto& b=previous.players().at(id);
            if(a.encounterEquipment!=b.encounterEquipment || a.encounterEquipmentLost!=b.encounterEquipmentLost
                || a.encounterFame!=b.encounterFame || a.encounterResources!=b.encounterResources) return false;
        }
    }
    if(encounterDraws_>old.encounterDraws_ && (encounterDraws_-1)/prototypeEncounters().size()==(old.encounterDraws_? (old.encounterDraws_-1)/prototypeEncounters().size():0))
        if(encounterCycle_.size()<old.encounterCycle_.size() || !std::equal(old.encounterCycle_.begin(),old.encounterCycle_.end(),encounterCycle_.begin())) return false;
    if(old.encounterWinner_ && encounterWinner_!=old.encounterWinner_) return false;
    if(flight_.turn==old.flight_.turn) {
        int supplyBudget=0;
        for(const auto& r:encounter_.history) if(r.revision>previous.revision()) {
            int net=0; for(const auto& d:r.effects) net+=d.resources;
            supplyBudget+=std::abs(net);
        }
        int supplyChange=0; for(int i=0;i<5;++i) supplyChange+=std::abs(encounterSupply_[i]-old.encounterSupply_[i]);
        if(supplyChange>supplyBudget) return false;
    }
    if(flight_.turn==old.flight_.turn) {
        if(old.encounter_.id) {
            if(encounter_.id!=old.encounter_.id || encounter_.card!=old.encounter_.card || encounter_.pilots!=old.encounter_.pilots
                || encounter_.actors!=old.encounter_.actors || encounter_.before!=old.encounter_.before
                || encounter_.history.size()<old.encounter_.history.size()
                || !std::equal(old.encounter_.history.begin(),old.encounter_.history.end(),encounter_.history.begin())) return false;
        }
        for(const auto& r:encounter_.history) if(r.revision>previous.revision()) {
            if(old.encounter_.complete) return false;
        }
        if(!old.encounter_.id && encounter_.id && encounter_.id<=previous.revision()) return false;
        if(!encounter_.id || encounter_.history.size()==old.encounter_.history.size())
            for(int id:order_) {
                const auto& a=state.players().at(id); const auto& b=previous.players().at(id);
                if(a.encounterEquipment!=b.encounterEquipment||a.encounterEquipmentLost!=b.encounterEquipmentLost||a.encounterFame!=b.encounterFame||a.encounterResources!=b.encounterResources) return false;
            }
    }
    return true;
}
