#include "MatchTurnController.hpp"
#include <algorithm>
#include <stdexcept>

namespace
{
int requirement(const ResolvedPlanet& planet)
{
    if (const auto* ice = std::get_if<IcePlanetDisc>(&planet.disc.content)) return ice->requirement;
    if (const auto* pirate = std::get_if<PirateBaseDisc>(&planet.disc.content)) return pirate->cannonStrength;
    return 0;
}
int strength(const ResolvedPlanet& planet, const MatchPlayerState& player, const BoardState& board,
    std::uint64_t revision)
{
    return std::holds_alternative<IcePlanetDisc>(planet.disc.content)
        ? player.equipment[static_cast<int>(ShipUpgrade::Freightpod)]
        : player.equipment[static_cast<int>(ShipUpgrade::Cannon)]
            + FriendshipCardRules::cannonBonus(board, player.playerId, revision);
}
}

void MatchTurnController::liberateAt(board::VertexCoord reached, const Ship& ship, StartingColonyDraft& state,
    HostResourceReserve& reserve, const board::BoardTopology& topology, SectorContentsView setup)
{
    const auto* node = topology.findNode(reached);
    if (!node) throw std::runtime_error("Invalid liberation arrival.");
    for (const auto& sector : setup.sectors) for (const auto& planet : sector.planets)
    {
        if (sector.type != SectorContentType::PlanetarySystem || !requirement(planet) || state.board_.liberation(planet.hex)
            || std::find(node->hexes.begin(), node->hexes.end(), planet.hex) == node->hexes.end()) continue;
        const int available = strength(planet, state.players().at(ship.ownerPlayerId), state.board_, state.revision());
        if (available < requirement(planet)) continue;
        // The enclosing movement transaction owns scratch board, discovery and RNG.
        // Exhaustion throws before commit, including when several planets qualify.
        const auto token = reserve.drawProductionToken();
        state.board_.liberations_.emplace(planet.hex, PlanetLiberation{ship.ownerPlayerId, ship.id, number_,
            state.revision() + 1, reached, available, token, state.players().at(ship.ownerPlayerId).encounterEquipmentLost[std::holds_alternative<IcePlanetDisc>(planet.disc.content)?1:2]});
    }
}

bool MatchTurnController::validLiberations(const StartingColonyDraft& state, const board::BoardTopology& topology,
    SectorContentsView setup) const
{
    std::set<int> usedTokens;
    for (const auto& [hex, record] : state.boardState().liberations())
    {
        const ResolvedPlanet* planet = nullptr;
        for (const auto& sector : setup.sectors) for (const auto& candidate : sector.planets)
            if (candidate.hex == hex && sector.type == SectorContentType::PlanetarySystem) planet = &candidate;
        const auto* ship = state.boardState().historicalShip(record.ship);
        const auto* node = topology.findNode(record.reached);
        const int equipmentIndex = planet && std::holds_alternative<IcePlanetDisc>(planet->disc.content) ? 1 : 2;
        const auto player = state.players().find(record.player);
        if (player == state.players().end()) return false;
        const int laterLosses = player->second.encounterEquipmentLost[equipmentIndex] - record.equipmentLossesAtLiberation;
        if (laterLosses < 0) return false;
        if (!planet || !requirement(*planet) || !ship || ship->ownerPlayerId != record.player || !node
            || std::find(node->hexes.begin(), node->hexes.end(), hex) == node->hexes.end()
            || record.turn < 1 || record.turn > flight_.turn || record.turn < ship->builtTurn
            || record.revision <= ship->builtRevision || record.revision > state.revision()
            || !ship->lastFlight || ship->lastFlight->turn < record.turn || ship->lastFlight->revision < record.revision
            || record.strength < requirement(*planet)
            || record.strength > strength(*planet, player->second, state.boardState(), record.revision - 1) + laterLosses
            || !usedTokens.insert(record.production.sourceIndex).second) return false;
        const auto earliest = state.plan().totalPlacements + 3 * state.plan().playerCount + 1
            + static_cast<std::uint64_t>(record.turn - 1) * (pilot2() ? 5 : 3) + (pilot2() ? 5 : 4);
        if (record.revision < earliest) return false;
        if (ship->lastFlight->turn == record.turn
            && std::find(ship->lastFlight->path.begin(), ship->lastFlight->path.end(), record.reached) == ship->lastFlight->path.end()) return false;
        const int first = order_[(record.turn - 1) % order_.size()];
        const int second = pilot2() ? order_[(record.turn + 2) % order_.size()] : 0;
        if (record.player != first && record.player != second) return false;
        if (const auto* founded = state.boardState().founding(record.ship); founded && record.revision >= founded->revision) return false;
        if (const auto* station = state.boardState().tradeStationFounding(record.ship); station && record.revision > station->foundingRevision) return false;
        if (record.turn == flight_.turn)
        {
            if (laterLosses != 0) return false;
            const auto move = std::find_if(flight_.moves.begin(), flight_.moves.end(), [&](const auto& m) {
                return m.shipId == record.ship && m.revision == record.revision && m.pilot == record.player
                    && std::find(m.path.begin(), m.path.end(), record.reached) != m.path.end();
            });
            if (move == flight_.moves.end()) return false;
        }
    }
    return true;
}
