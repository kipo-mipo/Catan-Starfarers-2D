# Colony founding and multiplayer presentation

Current extension: [Ice Planets and Pirate Bases (CSF18)](special-planets.md).
Liberation, permanent medals, reserve number discs, and match victory are now implemented.
The earlier milestone notes below retain their historical scope.

Explorer Variant visibility and interrupted movement are documented in [discovery.md](discovery.md).

This milestone uses **CSF16**. All instances must run the same build. Board JSON,
sector catalogs, editor features, settings and F5/F6/F7 shortcuts are unchanged.

## Action presentation

`LocalActionContext` is an SDL-independent query result derived from the match,
turn, stable local player ID and pending-request status. It distinguishes the
current pilot's actions from mandatory off-turn discards. Neither the query nor
the panels own an alternative rules state. Supply trades, purchases, selected
routes and founding still use their detailed authoritative rejection queries.

`Button::setVisible(false)` cancels held presses, stops drawing, and prevents
input at the old bounds. TurnPanel and StartingColonyPanel refresh visibility
before handling input. Revision changes, focus loss, resizing and tab changes
cancel interactions. Waiting players retain inspection, report tabs, camera
controls, Fit Board, Leave and Quit. Purchase names/costs remain readable even
when their confirmation buttons are absent. The lobby hides unavailable Start.

Waiting messages use the query's decision player and resolve its name from the
current synchronized roster. Production's discard step has no single decision
player; each required player sees their own selector. Pilot 1 and Pilot 2 are
derived by MatchTurnController. A pending request hides actions and displays
host-confirmation status.

## Observing committed state

`MatchStateObserver` receives only the state published by LanLobby. Ready match
state on clients remains staged until matching DRAFT, TURN and recipient HAND
messages are validated and committed. The host passes the same kind of committed
state after successful transactions.

The observer retains only the local exact hand and previous public state.
Signed resource differences are shown with before/after totals below the board,
without switching tabs or dismissing a modal. Eight resource updates are kept;
the mouse wheel over that area browses them. The newest remains visible until
replaced. Public activity is bounded to twelve entries, with the latest three
shown beside public counts/equipment/VP. Changed public rows are highlighted.
Names are resolved when rendering rather than copied into historical messages.

Match ID, local ID and authoritative revision prevent frame/heartbeat duplicates.
The first hand is a baseline. Missing intermediate revisions produce a net
change with neutral wording, rather than invented action history. Specific
causes are used only for adjacent revisions whose phase/report or purchase
state proves the attribution. Opponent hand changes show totals only, never
private resource types. Leave/restart clears all observer state.

## Founding rules and stock

During the owning pilot's resolved Flight, select a Colony Ship at an eligible
site and press Establish Colony. Arrival alone never founds. The host checks
the ship, owner, phase, pending arrival, occupancy, actual topology and resolved
planets. A site must be one of the three physical intersections between two
planets of one ordinary system. Starting systems, centers, arbitrary vertices,
and unresolved adjacent pirate/ice discs are rejected with a reason.

Exactly three players imposes the ordinary system's two-colony cap. Two-player
custom games and four-to-six-player games use all three physical sites. The
2019 rulebook page 7 and almanac pages 7-8 establish these restrictions. The
extension's No Blockade section applies the next opportunity to either pilot.
No pirate combat, terraforming, discovery or trade-station rules are added.

The existing transactional controller removes the active Colony Ship and creates
its colony at the same stable VertexCoord, with one revision increment and no
resource payment. The original ship is retained as immutable provenance in the
settlement, not in a second active ship map. The colony piece stays used; one
transport becomes available; the ID allocator continues monotonically. Settlement
VP and ordinary planetary production automatically include the colony. Production
snapshot validation excludes colonies founded during the report's own turn,
including when founding crosses a reserve-entitlement VP threshold.

Declining to found preserves the arrival obligation. On the next opportunity,
found there or vacate if possible; the existing fully blocked fallback is retained.

## Snapshot history

Starting settlement records are serialized separately from gameplay foundings.
Completed starting placements count only settlements without founding provenance;
accepted starting coordinates, owners and spaceports cannot be rewritten.
Additional colonies do not affect setup completion or setup replay.

The DRAFT ship history combines active ships and retired founding transports in
identity order. IDs remain contiguous across history, and nextShipId follows the
highest issued identity, not the number of active ships. Each founding names its
source ship, founding turn/revision and arrival turn. A bounded latest-flight
record on each ship preserves its start, path, speed, turn and revision, including
after retirement and after the controller's latest Flight is replaced.

Readers bound counts before allocation and validate physical stock at each
construction, final occupancy, owner/cargo, timing, setup history and unique
identities. Turn validation checks eligible pilots, resolved Flight, arrival
geometry, applicable founding restrictions and revision accounting. Retained
Flight replay interleaves moves and foundings by revision. A missing active ship
must have matching founding provenance; a Trade Ship cannot become a colony.
New colonies and retired IDs survive full snapshot recovery.

As in the previous Flight design, complete snapshots cannot reconstruct every
omitted action across arbitrarily many old turns without an unbounded event log.
They preserve immutable construction/founding history and the latest arrival
proof per ship; transitions covered by the retained Flight are checked exactly.
All requests still undergo authenticated sender, match, expected revision,
monotonic action ID and replay checks on the host.

## Code and verification

New files: LocalActionContext and MatchStateObserver headers/implementations.
Changed responsibilities: BoardState/GameTypes hold provenance; StartingColonyDraft
serializes and validates setup and ship history; FlightRules and MatchFlight
validate founding; MatchTurnController applies it; LanLobby pairs CSF16 snapshots;
Button, Game, TurnPanel, FlightPanel and StartingColonyPanel present the result.
CMake includes the new implementation files.

File inventory (paths relative to the repository):

- Added `include/LocalActionContext.hpp`, `src/LocalActionContext.cpp`,
  `include/MatchStateObserver.hpp`, `src/MatchStateObserver.cpp`, and this document.
- Updated headers: `BoardState.hpp`, `Button.hpp`, `FlightRules.hpp`, `Game.hpp`,
  `GameTypes.hpp`, `MatchTurnController.hpp`, `StartingColonyDraft.hpp`, `TurnPanel.hpp`.
- Updated implementations: `BoardState.cpp`, `Button.cpp`, `FlightPanel.cpp`,
  `FlightRules.cpp`, `Game.cpp`, `LanLobby.cpp`, `MatchFlight.cpp`,
  `MatchTurnController.cpp`, `StartingColonyDraft.cpp`, `StartingColonyPanel.cpp`,
  `StartingSetupActions.cpp`, `TurnPanel.cpp`.
- Updated tests: `ButtonTests.cpp`, `FlightTests.cpp`, `GameBoardIntegrationTests.cpp`,
  `LanLobbyTests.cpp`, `LanMatchProtocolTests.cpp`.
- Updated `CMakeLists.txt`, `README.md`, `docs/flight.md`,
  `docs/ship-construction.md`, and `docs/turn-flow.md`.

FlightTests covers founding, topology restrictions, multi-player configurations,
stock/VP/production, snapshot recovery/corruption, action queries and notifications.
ButtonTests checks invisible rendering and stale presses. GameBoardIntegrationTests
uses two actual Game objects with dummy SDL windows and real local sockets to
exercise both clients, resource updates, hidden actions and colony confirmation.
LanMatchProtocolTests retains malformed/stale/replayed request and privacy checks.

Run:

```
cmake --build build --config Debug -- /m:1 /nr:false
ctest --test-dir build -C Debug --output-on-failure
```

Verified on 2026-10-20 with MSVC Debug: the full build succeeded, and all
16 CTest suites passed in 153.53 seconds. The two-Game integration test passed
in 22.98 seconds, including two explicit SDL colony confirmations, replacement
ship construction, host/client board equality, off-turn notifications and hidden
action input checks. The final test run regenerated the screenshots in `build/`.
The founding and waiting-client screens were inspected, along with the production,
unaffordable-upgrade and starting-bonus screens. `git diff --check` passed.

These automated windows are headless. Visible F5/F7 sessions and separate
computers still require manual acceptance; no live two-window session is claimed.
