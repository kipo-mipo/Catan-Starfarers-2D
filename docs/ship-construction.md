# Ship construction

Explorer Variant visibility and interrupted movement are documented in [discovery.md](discovery.md).

Flight is implemented in [flight.md](flight.md). All peers use **CSF21**.
Ship positions may change through validated Flight records; launch origins,
IDs, owners, cargo types and construction turn/revision remain immutable.
Costs and stock rules below still apply. The CSF12 protocol discussion and
dated verification notes describe the preceding construction milestone.

During the active pilot's Trade & Build opportunity, open **Ships**, choose a
Colony Ship or Trade Ship, select a highlighted outward spaceport site, and
press **Confirm Build Ship**. Selecting a type or node does not spend resources.
The hand remains visible. The panel shows active and available transports,
the selected ship's cost, coordinates, rejection reason, and accepted ship ID.
Pending requests disable confirmation; the ship appears only after host approval.

## Paid Spaceports

During either pilot's own Trade & Build opportunity, open **Spaceports**,
select an owned colony and confirm. The host checks the node, ownership,
phase, hand and remaining shipyards. Each purchase costs 3 Carbon and 2 Food
returned to ordinary supply. The three shipyards include the starting one.
Multiple purchases and launches may share an opportunity.

The colony stays at its vertex and retains its original founding record.
Its shipyard adds one VP. Production still counts the settlement once per
matching planet. The host checks victory at the usual pilot opportunity.
See the included rulebook page 5 and almanac page 17.

DRAFT serializes the original setup types, then the colony and ship history
and a bounded list of paid upgrades by vertex, turn and revision. Ownership
comes from the underlying colony. Setup progress excludes these purchases.
A launch requires a Spaceport already present at the construction revision.
An opposing ship already on a launch site follows [No Blockade](flight.md).

## Costs and physical pieces

| Ship | Ore | Fuel | Carbon | Food | Goods |
|---|---:|---:|---:|---:|---:|
| Colony | 1 | 1 | 1 | 1 | 0 |
| Trade | 1 | 1 | 0 | 0 | 2 |

`TradeAndBuildRules` owns the typed costs and shared validation. Payment goes
from the exact private hand into ordinary supply. The reserve pile is unchanged.
Ship construction awards no VP, equipment or production effects, and does not finish
the opportunity. Either pilot in a five/six-player match can build during their
own opportunity, as determined by `decisionPlayer()`.

These rules match the included 2019 rulebook's page 5 and the almanac's
Spaceport Sites / Trade Ships entries (pages 17-18); the extension's page 5
describes the two pilots' separate Trade & Build opportunities.

Each player has three transport pieces, including the starting ship. Active
Colony and Trade Ships share that capacity. Nine colony pieces are shared by
ordinary colonies, spaceports (each includes one colony), and Colony Ship cargo.
Seven trade-station pieces are shared by Trade Ship cargo and
completed stations. The availability helper derives both counts directly from
the authoritative BoardState; see [Trade Stations](trade-stations.md).

An accepted custom starting setup is never invalidated for exceeding physical
stock. Availability saturates at zero, preventing additional Colony Ship
purchases when nine or more colony pieces are already in use. A future house
rule could make stock configurable; this change adds no settings.

A **transport piece** is the reusable carrier. A **Colony Ship or Trade Ship**
is that carrier plus its cargo currently occupying a board node. Explicit
[colony founding](colony-founding-and-ui.md) leaves the colony on its site and
returns transport capacity. [Trade-station founding](trade-stations.md) similarly
retires Trade Ships while keeping their station cargo in use.

## Launch sites and the current practical limit

`spaceportLaunchSites` generalizes the starting geometry: it identifies a
planetary site's ordinary inward neighbor and returns the outward topology
neighbors, excluding all sector centers. Wormholes never participate. Geometry
works for non-starting sectors too; the cached map contains coordinates, never
temporary node indices. Construction collects every owned spaceport's sites,
deduplicates them and excludes occupied sites and opposing launch sites.

Starting deployment still uses its one-ship limit and assignment feasibility
check. Normal construction does not use either setup restriction.

One starting spaceport has two launch sites. After ships fly away, those sites
can be reused for further construction, subject to transport/cargo stock.
Each paid Spaceport makes its open sites available immediately.
The rules support repeated purchases when sites exist; a test fixture with a
second owned port verifies two purchases in one opportunity and rejection of a
fourth active ship. No alternate placement or automatic relocation is performed.

## Authority, identity and snapshots

The host applies a typed `TurnRequest::shipBuild` through the existing
transactional `MatchTurnController::apply`. Scratch copies of the turn, match
and resource inventory commit together, advancing revision exactly once.
Any failure leaves resources, supply, board and next ship ID untouched.

`BoardState` retains the sole ship map and a monotonically increasing
`nextShipId`. IDs are nonzero, independent of position, and allocated only by
the host. Starting IDs remain unchanged. The allocator never derives its next
value from the number of active ships; founding cannot reuse an
issued identity. It rejects exhaustion before unsigned overflow. New match
initialization creates a fresh allocator.

Each `Ship` stores immutable `builtTurn` and `builtRevision`, both zero for
starting ships. The public reader first reconstructs frozen starting deployment
and grants, then validates post-setup ships against stock, occupancy and launch
geometry. It does not replay purchased ships through starting deployment.
Turn validation checks transaction counts, construction turns, revisions and
pilot order. Existing identities, owners, types and launch origins cannot be
rewritten. Position changes require the separate Flight validation.

Active ships can retire through colony founding. Complete snapshots retain those
ships in permanent settlement provenance, so combined active/retired history
still has contiguous issued IDs and the matching next ID. The allocator and
immutable construction metadata remain unchanged.

Clients can skip intermediate accepted snapshots. New construction records must
postdate the previously accepted revision. Current-turn counters distinguish
five-card Spaceports, four-card ships, two-card equipment and supply exchanges.
A supply exchange loses zero to two cards depending on Friendship Card discounts.
[Player trades](turn-flow.md#player-trading) transfer cards directly. The validator
applies their public net transfers before checking each pilot's construction
payments. A pending offer reserves no cards, so building may leave too few to finalize.
Known construction/equipment payments also constrain per-resource supply deltas.
Each pilot's public hand reduction must cover that pilot's own visible purchases.
Private-hand affordability remains the host's responsibility; replicas validate
public consistency without learning opponents' resource compositions.

The original **CSF12** ship request below is included for historical reference.

```
CSF12 TURN_ACTION matchId revision actionId action target ore fuel carbon food goods offered requested upgrade shipType launchX launchY
```

Action 7 is Build Ship. Its type is 0 Colony or 1 Trade. Other actions must send
`shipType=-1`, `launchX=0`, `launchY=0`. Construction sends no other action payload,
price, inventory, claimed owner or chosen ID. The shape validator rejects unknown
enums, missing/extra fields, out-of-range integers and trailing data. Coordinates
are bounded by the existing board coordinate limits, then checked against geometry.
Each public ship record appends its construction turn/revision; `DRAFT` also
carries the next ship ID after the ship records.

Socket identity, match identity, expected revision, action sequence and one
pending request retain their existing checks. Host-local actions take the same
validation path. `DRAFT`, `VIEW`, `TURN` and recipient-only `HAND` commit together on a
client. Only the owner receives the updated exact hand. Disconnect/restart clears
construction state with the rest of the match.

## UI and scope

Supply, Upgrades, Ships, Report and Spaceports share the lower panel. `BoardNodePicker`
handles construction selection using SDL logical coordinates and the existing
camera. UI clicks cannot become board selections; middle drag, zoom, Fit Board,
resize, Leave Lobby and Quit retain their existing paths. The setup panel's
shared ship renderer draws both starting and purchased ships with their existing
type shapes and synchronized owner colors.

Finish Flight now follows the rules in [flight.md](flight.md). Construction turn
metadata imposes no next-turn movement delay. See [encounters](encounters.md)
and [Trade Stations](trade-stations.md) for related Flight rules. Board JSON, sector
catalog, editor features and VS Code F5/F6/F7 configuration are unchanged.

## Changed files and verification

- `include/GameTypes.hpp`, `include/BoardState.hpp`, `src/BoardState.cpp`: ship
  metadata and monotonic identity allocation.
- `include/StartingPlacement.hpp`, `src/StartingPlacement.cpp`: shared geometry.
- `include/TradeAndBuildRules.hpp`, `src/TradeAndBuildRules.cpp`: costs, physical
  stock, launch filtering and pure rejection helpers.
- `include/StartingColonyDraft.hpp`, `src/StartingColonyDraft.cpp`,
  `src/StartingSetupActions.cpp`: construction access and bounded public snapshots.
- `include/MatchTurnController.hpp`, `src/MatchTurnController.cpp`: typed intent,
  atomic construction and public progression accounting.
- `src/LanLobby.cpp`: CSF12 discovery and message transport.
- `include/TurnPanel.hpp`, `src/TurnPanel.cpp`, `include/StartingColonyPanel.hpp`,
  `src/StartingColonyPanel.cpp`, `src/Game.cpp`: construction UI/event routing.
- `tests/ShipConstructionTests.cpp` (new), `tests/LanMatchProtocolTests.cpp`,
  `tests/LanLobbyTests.cpp`, `tests/GameBoardIntegrationTests.cpp`, and
  `CMakeLists.txt`: rule, snapshot, socket and SDL coverage.
- `README.md`, `docs/turn-flow.md`, and this document: behavior and protocol notes.

The new rule suite tests costs, conservation, atomic failures, both pilots,
repeated construction, stock exhaustion, high custom setups, ID overflow/removal
fixtures, malformed requests and forged/skipped snapshots. Existing starting
geometry coverage exercises both planetary orientations. Socket tests include
stale/replayed/occupied requests and private-hand delivery. Six-player LAN tests
compare every replica's board and private hand. Two headless SDL Game objects
exercise type/site selection after zoom/pan, confirmation, disabled controls,
pending duplicates, continued trading/upgrades and pixel-identical board rendering.

Build and run from the project root:

```
cmake --build build --config Debug -- /m:1 /nr:false
ctest --test-dir build -C Debug --output-on-failure
```

Automated networking uses loopback and a reproducible private seed. Live F5/F7
windows and separate computers on the LAN still need manual acceptance testing.

Verified on 2026-10-19 with MSVC Debug:

- The complete build succeeded.
- All 15 CTest suites passed (114.17 seconds).
- After adding the final per-pilot snapshot-payment check, the build succeeded
  again and all five affected suites passed: ShipConstructionTests,
  MatchTurnTests, LanMatchProtocolTests, GameBoardIntegrationTests and
  LanLobbyTests (78.25 seconds).
- `git diff --check` passed. Ships-tab and accepted-purchase screenshots from
  the SDL integration test were visually inspected.

The first sandboxed build encountered MSVC error C1902 (program database
manager mismatch). Rebuilding outside the sandbox succeeded; no compiler
configuration or VS Code workflow changes were needed.
