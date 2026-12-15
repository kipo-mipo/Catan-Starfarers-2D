# Explorer Variant discovery (CSF16)

In CSF23, **View Board** after victory uses the same public sector view as
play. It cannot reveal new sectors. The client stages this view before
validating movement and commits it with the matching private hand.
See [Game Over](turn-flow.md#game-over).

Current extension: [Ice Planets and Pirate Bases (CSF18)](special-planets.md).
Liberation, permanent medals, reserve number discs, and match victory are now implemented.
The earlier milestone notes below retain their historical scope.

The included 2019 almanac's Discover and Set-up, Variable entries are the rules
source. Starting systems are public. Other sectors show only the board-defined
footprint and one/two-star back until a Colony Ship or Trade Ship arrives at a
physical intersection touching their footprint. Planetary reveals include all
three existing discs. Discovery awards no cards, fame or victory points.

## Data ownership

`LanLobby::Impl::authoritativeSetup` is the host's single complete generated
setup. It never enters a client-bound serializer. `matchSetup()` exposes only a
`PublicMatchSetup`, including on the host. Its `sectors` list contains only known
contents: an absent sector is unknown, not an empty sector. The immutable board
supplies all slot positions, star classes and footprints.

`DiscoveryState` is SDL-independent. It owns immutable slot metadata and at most
one `DiscoveryRecord` per non-starting slot, keyed by stable `VertexCoord`.
Starting visibility is derived from slot type. Other visibility is derived from
record presence; there are no renderer-specific visibility flags. Records hold
player, ship, turn, accepted revision and reached intersection. Reveals cannot
be undone or replaced. Public projection copies existing resolved contents,
never calls the generator and never changes orientations or special discs.

`SectorContentsView` is a non-owning span used by shared rule queries. It has no
seed and cannot access sectors outside its span. Public route previews,
production checks, founding queries and rendering use the public projection.
Snapshot production checks additionally exclude sectors discovered during that
same turn's later Flight, so reveals cannot rewrite an earlier roll report.
Host action processing constructs that same view, so undiscovered systems
cannot produce and pre-discovery feedback cannot name secret planets/outposts.
The renderer's API accepts only `PublicMatchSetup`; the reveal-all switch was
removed.

## Randomness

`STARFARERS_SEED` and the optional `startMatch(seed)` argument control draft
order and gameplay RNG initialization. `STARFARERS_DISCOVERY_SEED` independently
controls host-only sector generation. Without it the host obtains a separate
seed from `std::random_device`. The existing generation algorithm/catalog/pools
are unchanged. The secret seed is absent from MATCH, VIEW, DRAFT, TURN and HAND,
and match IDs are independent counters. No full-board checksum is broadcast.

A fixed discovery seed reproduces the existing setup on the supported build.
This uses the existing 32-bit generator interface for a private LAN game; it is
not cryptographic protection against exhaustive search. Public starting results
also constrain possible seeds. No encryption or anti-cheat protocol is claimed.
CTest fixes the private resource seed and discovery seed separately.

## Flight commits and continuation

The normal transactional controller owns discovery processing. `applyDiscovery`
copies turn, board, inventory and discovery state before validating a request.
Malformed, over-budget, disconnected or impossible requests commit nothing.
A legal route is inspected in travel order; the first node touching one or more
hidden footprints truncates the accepted segment. Every newly adjacent slot is
revealed in stable coordinate order in the same revision as the ship movement.
Special connections never count as ordinary adjacency.

An interrupted segment does not complete movement unless the allowance is
exhausted. `FlightState::spent` sums accepted segment lengths for that ship;
`remainingSpeed` subtracts this from its frozen pilot speed. Further segments
cannot reset speed. An ordinary segment ends movement. `StopShip` explicitly
ends an interrupted ship's movement, and Finish Flight ends the pilot's whole
opportunity. The UI exposes continuation and stop only to the exploring player.

Accepted segments remain immutable. `ShipFlight` retains the combined path for
the latest Flight, preserving arrival/founding validation. Segment count is
bounded by six participating ships times eleven positive-cost steps, with at
most one voluntary stop per ship. Earlier Flights are not an unbounded log.
A discovery pause is an intermediate traversal point. No Blockade therefore
allows a temporary pause at an occupied intersection when movement remains.
Stop Ship and Finish Flight require continuing to a legal endpoint first. The
staged DRAFT defers occupancy checks to TURN, which must prove the interruption,
remaining speed, active pilot and discovery before HAND can expose the state.
Ordinary ending positions, construction and setup still require distinct occupancy.

## Transport, validation and recovery

CSF16 is incompatible with CSF15 and earlier versions. Initial MATCH contains the public baseline
only, followed by the initial DRAFT and matching STATE. Ready snapshots contain
DRAFT, VIEW, TURN and the recipient's HAND. VIEW is bounded public JSON; the
client stages it until the matching hand arrives, exposing all four together.
An unchanged view may be omitted; missing required reveals fail provenance
validation. TURN_ACTION adds action 12, StopShip, using the final ship-decision
ID field shared with action 11 (FoundColony). The final CSF16 field selects a
station dock; see [trade-stations.md](trade-stations.md).

Full host serialization still requires every sector. Public serialization uses
the same strict sector geometry, orientation, disc-pool, identity and content
checks for its revealed subset, and separately requires exactly the visible
slots. Starting systems cannot be omitted. Slots must equal the selected board.
Known contents and discovery records cannot regress or change. Records must
identify real historical ships owned by the correct pilot, valid turns/revisions
and a physical adjacent node. Within the retained Flight they must match an
accepted interrupted arrival; routes may not skip an earlier discovery.

Clients retain the existing construction, founding, inventory and movement
checks. Complete snapshots can recover missed segments and older discoveries.
Across omitted whole Flights, clients verify bounded provenance, geometry and
immutable history, but cannot replay every historical action without retaining
an unlimited log. Historical affordability remains a host responsibility.

The observer deduplicates discoveries by center and reports the public type,
ship and revealed discs. The latest discovery revision gets a gold board
outline and label. Restart/disconnect clears public/private setup, pending
snapshots, turn/segment state and observer history. The existing LAN policy
starts a fresh match on reconnect; this does not add mid-match rejoining.

## Scope and verification

Pirate/ice discs keep their original values and founding restrictions. Their
effects, encounters, trading stations, wormhole travel, victory handling and
new settings remain out of scope. F5/F6/F7 and board/catalog assets are unchanged.

Run `cmake --build build --config Debug -- /m:1 /nr:false`, then
`ctest --test-dir build -C Debug --output-on-failure`.
The Debug build completed successfully with no compiler warnings or errors in
the build log. This machine required `/Z7` debug information in the local CMake
cache to avoid an MSVC program-database-manager mismatch; no VS Code launch or
task workflow was changed. The regression run includes real loopback LAN
connections and headless SDL interaction/rendering, with sandbox elevation for
Windows socket and file-replacement operations. Manual F5/F6/F7 play was not
performed. The generated `build/seeded-match.png-discovery.png` was visually
inspected: unrevealed backs, newly revealed contents/highlight, remaining speed,
stop controls and the public discovery notification display correctly.

Final verification on 2026-10-21: all 16 suites passed on the final code. The
complete run took 299.78 seconds: 15 suites passed and `LanMatchProtocolTests`
hit its former 40-second overall timeout. With its suite limit increased to
120 seconds, the targeted rerun passed in 41.73 seconds. Assertions and
per-operation deadlines were unchanged. Logs are
`build/discovery-build-final.log`, `build/discovery-ctest-final.log`, and
`build/discovery-protocol-retest.log`. `git diff --check` also passed.

The executed suites were FlightTests, ShipConstructionTests, MatchTurnTests,
StartingSetupTests, StartingColonyDraftTests, BoardNodePickerTests,
StartingPlacementTests, LanMatchProtocolTests, MatchSetupTests,
GameBoardIntegrationTests, MatchBoardTests, BoardTests, ButtonTests,
LanLobbyTests, SettingsTests and LobbyIdentityTests. Coverage includes absent
hidden payloads/seeds, immutable reveals, physical adjacency, multiple reveals,
cumulative movement, occupied-intersection transit, snapshot recovery/rejection,
production timing, UI controls/notifications and existing colony founding.

## Files in this change

Created `include/DiscoveryState.hpp`, `src/DiscoveryState.cpp`, and this document.

Updated core types/rules: `include/MatchSetup.hpp`, `src/MatchSetupSerializer.cpp`,
`include/FlightRules.hpp`, `src/FlightRules.cpp`, `include/MatchTurnController.hpp`,
`src/MatchTurnController.cpp`, `src/MatchFlight.cpp`,
`include/StartingColonyDraft.hpp`, `src/StartingColonyDraft.cpp`.

Updated networking: `include/LanLobby.hpp`, `src/LanLobby.cpp`.

Updated presentation: `include/BoardRenderer.hpp`, `src/BoardRenderer.cpp`,
`include/LocalActionContext.hpp`, `src/LocalActionContext.cpp`,
`include/MatchStateObserver.hpp`, `src/MatchStateObserver.cpp`,
`include/TurnPanel.hpp`, `src/TurnPanel.cpp`, `src/FlightPanel.cpp`, `src/Game.cpp`.

Updated verification/build: `CMakeLists.txt`, `tests/FlightTests.cpp`,
`tests/MatchSetupTests.cpp`, `tests/LanMatchProtocolTests.cpp`,
`tests/LanLobbyTests.cpp`, `tests/GameBoardIntegrationTests.cpp`.

Updated guides: `README.md`, `docs/flight.md`, `docs/turn-flow.md`,
`docs/colony-founding-and-ui.md`, `docs/ship-construction.md`.
