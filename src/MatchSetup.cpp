#include "MatchSetup.hpp"
#include "board/BoardValidator.hpp"

#include <algorithm>
#include <random>
#include <stdexcept>

std::array<board::HexCoord, 3> physicalPlanetSlots(const board::BoardTopology& topology, board::VertexCoord center)
{
    const auto* node = topology.findNode(center);
    if (!node || node->hexes.size() != 3) throw std::runtime_error("Planetary sectors require three adjacent hexes.");
    std::array<board::HexCoord, 3> slots{node->hexes[0], node->hexes[1], node->hexes[2]};
    // In the board's integer geometry, hex centers are (2*q+r, 3*r).
    // The middle x coordinate is always the apex, independent of Node::hexes order.
    std::sort(slots.begin(), slots.end(), [](auto a, auto b) { return 2 * a.q + a.r < 2 * b.q + b.r; });
    const auto left = slots[0], apex = slots[1], right = slots[2];
    if (apex.r < left.r) return {apex, right, left}; // apex up
    return {apex, left, right}; // apex down
}

ResolvedMatchSetup generateMatchSetup(const board::BoardDefinition& definition, const SectorCatalog& catalog, std::uint32_t seed)
{
    for (const auto& issue : board::BoardValidator::validate(definition))
        if (issue.severity == board::Severity::Error) throw std::runtime_error(issue.message);
    const board::BoardTopology topology(definition);
    std::mt19937 random(seed); // One engine, seeded once for the entire setup.
    auto slots = definition.sectors;
    std::sort(slots.begin(), slots.end(), [](const auto& a, const auto& b) { return a.node < b.node; });
    std::array<std::vector<const SectorTemplate*>, 2> pools;
    std::map<board::StartingTag, const SectorTemplate*> starts;
    for (const auto& sector : catalog.sectors)
    {
        if (sector.type == SectorContentType::StartingSystem)
        {
            if (!sector.startingTag || !starts.emplace(*sector.startingTag, &sector).second)
                throw std::runtime_error("Missing or duplicate starting catalog tag.");
        }
        else
        {
            if (!sector.stars || (*sector.stars != StarRating::One && *sector.stars != StarRating::Two))
                throw std::runtime_error("Catalog sector is missing a valid star rating.");
            pools[static_cast<std::size_t>(*sector.stars)].push_back(&sector);
        }
    }
    for (auto& pool : pools)
        std::sort(pool.begin(), pool.end(), [](auto a, auto b) { return a->id < b->id; });
    std::vector<std::size_t> emptyIndices;
    for (std::size_t i = 0; i < pools[0].size(); ++i)
        if (pools[0][i]->type == SectorContentType::Empty) emptyIndices.push_back(i);
    if (emptyIndices.empty()) throw std::runtime_error("Base-game pool policy requires a one-star empty sector to exclude.");
    const auto excluded = emptyIndices[std::uniform_int_distribution<std::size_t>(0, emptyIndices.size() - 1)(random)];
    pools[0].erase(pools[0].begin() + static_cast<std::ptrdiff_t>(excluded));
    for (auto& pool : pools) std::shuffle(pool.begin(), pool.end(), random);

    auto discs = catalog.discs;
    for (auto& [pool, entries] : discs)
    {
        std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) { return a.sourceIndex < b.sourceIndex; });
        if (pool != DiscPool::Reserve) std::shuffle(entries.begin(), entries.end(), random);
    }
    ResolvedMatchSetup result{seed, catalog.id, {}};
    for (const auto& slot : slots)
    {
        const SectorTemplate* content = nullptr;
        if (slot.type == board::SectorType::StartingPlanet)
        {
            startingDiscPool(*slot.tag); // Explicit diagnostic for Epsilon/Zeta.
            const auto it = starts.find(*slot.tag);
            if (it == starts.end()) throw std::runtime_error(std::string("Missing starting system: ") + board::startingTagName(*slot.tag));
            content = it->second;
        }
        else
        {
            auto& pool = pools[slot.type == board::SectorType::OneStar ? 0 : 1];
            if (pool.empty()) throw std::runtime_error(std::string("Insufficient ")
                + (slot.type == board::SectorType::OneStar ? "one-star" : "two-star") + " sectors after the base-game empty-sector exclusion.");
            content = pool.back(); pool.pop_back();
        }
        ResolvedSector sector{slot.node, content->id, content->type, content->stars, content->startingTag,
            content->type == SectorContentType::PlanetarySystem ? std::uniform_int_distribution<int>(0, 2)(random) : 0,
            {}, content->civilization};
        if (sector.type == SectorContentType::PlanetarySystem || sector.type == SectorContentType::StartingSystem)
        {
            if (content->planetsClockwise.size() != 3) throw std::runtime_error("Planetary template needs exactly three planets.");
            const auto positions = physicalPlanetSlots(topology, slot.node);
            for (int physicalSlot = 0; physicalSlot < 3; ++physicalSlot)
            {
                const int index = (physicalSlot + sector.clockwiseOffset) % 3;
                const auto& planet = content->planetsClockwise[index];
                if (!slot.tag && !planet.symbol) throw std::runtime_error("Exploration planet needs a disc symbol.");
                const auto pool = slot.tag ? startingDiscPool(*slot.tag) : explorationDiscPool(*planet.symbol);
                auto& available = discs[pool];
                if (available.empty()) throw std::runtime_error("Insufficient compatible number discs for " + content->id);
                sector.planets.push_back({positions[physicalSlot], index, planet.resource, planet.symbol, available.back()});
                available.pop_back();
            }
        }
        result.sectors.push_back(std::move(sector));
    }
    MatchSetupSerializer::validate(result, definition);
    return result;
}
