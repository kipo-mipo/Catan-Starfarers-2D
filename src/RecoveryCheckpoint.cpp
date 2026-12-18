#include "RecoveryCheckpoint.hpp"
#include "ReconnectToken.hpp"
#include <iomanip>
#include <set>
#include <sstream>

namespace
{
void require(bool ok)
{
    if (!ok) throw std::runtime_error("Invalid private recovery checkpoint.");
}

int number(std::istream& in, int min, int max)
{
    int n = 0;
    require(bool(in >> n) && n >= min && n <= max);
    return n;
}

// Use the engine's state, not a seed and a guessed number of draws. Check
// continuation on a copy so incompatible standard libraries fail closed.
void writeEngine(std::ostream& out, std::mt19937 engine)
{
    out << ' ' << std::quoted((std::ostringstream{} << engine).str());
    for (int i=0; i<4; ++i) out << ' ' << engine();
}

void readEngine(std::istream& in, std::mt19937& engine)
{
    std::string text, extra;
    require(bool(in >> std::quoted(text)) && text.size() < 10000);
    std::istringstream state(text);
    require(bool(state >> engine) && !(state >> extra));
    auto probe = engine;
    for (int i=0; i<4; ++i)
    {
        std::uint32_t expected = 0;
        require(bool(in >> expected) && expected == probe());
    }
}
}

std::string RecoveryCodec::write(const RecoveryCheckpoint& c, const std::string& viewJson)
{
    const auto& g = c.game;
    std::ostringstream out, draft;
    g.draft.write(draft);
    out << c.publicSeed << ' ' << c.encounterSeed << ' ' << c.epoch << ' ' << c.offline
        << ' ' << c.paused << ' ' << c.waiting << ' ' << std::quoted(draft.str());
    for (int id : g.draft.order())
    {
        const auto& seat = c.seats[id-1];
        out << ' ' << seat.key << ' ' << seat.lastAction << ' ' << seat.skippedTurn;
        if (g.turn)
        {
            for (int n : *g.draft.privateHand(id)) out << ' ' << n;
            for (int n : g.draft.privateReserveDraw(id)) out << ' ' << n;
        }
    }
    const auto& r = g.reserve;
    for (int n : r.supply_) out << ' ' << n;
    out << ' ' << r.cards_.size();
    for (auto card : r.cards_) out << ' ' << static_cast<int>(card);
    out << ' ' << r.productionTokens_.size();
    for (const auto& token : r.productionTokens_)
        out << ' ' << token.sourceIndex << ' ' << std::get<ProductionDisc>(token.content).rolls.front();
    writeEngine(out,r.random_);
    if (g.turn)
    {
        const auto& t = *g.turn;
        std::ostringstream turn;
        t.write(turn);
        out << ' ' << std::quoted(viewJson) << ' ' << std::quoted(turn.str());
        writeEngine(out,t.dice_);
        writeEngine(out,t.flightRandom_);
        const auto& deck = t.encounterDeck_;
        writeEngine(out,deck.random_);
        out << ' ' << deck.current_.value_or(0);
        for (const auto* pile : {&deck.draw_, &deck.discard_})
        {
            out << ' ' << pile->size();
            for (int id : *pile) out << ' ' << id;
        }
    }
    return out.str();
}

RecoveryCheckpoint RecoveryCodec::read(std::istream& in, const board::BoardDefinition& board,
    const board::BoardTopology& topology, const StartingColonyDraft& confirmed, const GameSettings& settings,
    const ResolvedMatchSetup& full, const PublicMatchSetup& view, const std::string& viewJson)
{
    const int players = static_cast<int>(confirmed.order().size());
    RecoveryCheckpoint c{{confirmed,{},HostResourceReserve(players,0),view}};
    auto& g = c.game;
    std::string text, extra;
    require(bool(in >> c.publicSeed >> c.encounterSeed >> c.epoch >> c.offline >> c.paused
        >> c.waiting >> std::quoted(text)) && text.size() <= 1024*1024);
    std::istringstream draft(text);
    g.draft = StartingColonyDraft::read(draft,board,confirmed.plan(),confirmed.order(),settings,true);
    require(g.draft.extends(confirmed));
    const bool ready = g.draft.phase() == MatchSetupPhase::ReadyForFirstTurn;
    std::set<std::string> keys;
    ResourceHand total{};
    unsigned roster = 0;
    for (int id : g.draft.order())
    {
        roster |= 1u << (id-1);
        auto& seat = c.seats[id-1];
        require(bool(in >> seat.key >> seat.lastAction) && lan::validToken(seat.key) && keys.insert(seat.key).second);
        seat.skippedTurn = number(in,0,1000000);
        if (ready)
        {
            ResourceHand hand{}, draw{};
            for (int& n : hand) n = number(in,0,28);
            for (int& n : draw) n = number(in,0,3);
            require(g.draft.applyPrivateHand(id,hand,draw));
            for (int i=0; i<5; ++i) total[i] += hand[i];
        }
    }
    require(!(c.offline & ~roster) && (!c.paused || (c.paused > 0 && c.paused <= 6 && (c.offline & (1u << (c.paused-1))))));
    auto& r = g.reserve;
    for (int& n : r.supply_) n = number(in,0,r.physicalCount_);
    r.cards_.clear();
    for (int i=number(in,0,60); i>0; --i)
    {
        const int card = number(in,0,4);
        r.cards_.push_back(static_cast<ResourceCard>(card));
        ++total[card];
    }
    for (int i=0; i<5; ++i) require(total[i]+r.supply_[i] == r.physicalCount_);
    r.productionTokens_.clear();
    std::set<int> discs;
    for (int i=number(in,0,64); i>0; --i)
    {
        const int index = number(in,0,63), roll = number(in,2,12);
        require(roll != 7 && discs.insert(index).second);
        r.productionTokens_.push_back({DiscPool::Reserve,index,ProductionDisc{{roll}}});
    }
    readEngine(in,r.random_);
    if (ready)
    {
        std::string json;
        require(bool(in >> std::quoted(json) >> std::quoted(text)));
        if (json != viewJson) g.view = PublicMatchSetupSerializer::fromJson(json,board);
        require(g.view.extends(view) && publicMatchSetup(full,g.view.discovery)==g.view);
        std::istringstream turn(text);
        g.turn = MatchTurnController::read(turn,g.draft);
        auto& t = *g.turn;
        require(t.supply()==r.supply_ && t.validDiscoverySnapshot(g.view,g.draft,topology)
            && t.validFlightSnapshot(g.draft,topology,g.view));
        readEngine(in,t.dice_);
        readEngine(in,t.flightRandom_);
        auto& deck = t.encounterDeck_;
        readEngine(in,deck.random_);
        const int count = static_cast<int>(prototypeEncounters().size());
        const int current = number(in,0,count);
        require(current == (t.encounter().active() ? t.encounter().card : 0));
        std::set<int> ids;
        if (current) { deck.current_ = current; ids.insert(current); }
        for (auto* pile : {&deck.draw_, &deck.discard_})
        {
            pile->clear();
            for (int i=number(in,0,count); i>0; --i)
            {
                const int id = number(in,1,count);
                require(ids.insert(id).second);
                pile->push_back(id);
            }
        }
        require(static_cast<int>(ids.size())==count);
    }
    require(!(in >> extra));
    return c;
}
