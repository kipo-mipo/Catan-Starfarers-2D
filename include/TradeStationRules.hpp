#pragma once
#include "StartingColonyDraft.hpp"
#include "MatchSetup.hpp"

// setup must be the public view for gameplay requests and client previews.
const ResolvedSector* visibleOutpost(SectorContentsView setup, board::VertexCoord center);
int requiredFreightPods(const BoardState&, board::VertexCoord center);
std::string tradeStationRejection(const Ship&, TradeStationDock, const StartingColonyDraft&,
    const board::BoardTopology&, SectorContentsView);
