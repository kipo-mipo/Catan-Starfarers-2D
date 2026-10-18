# Multiplayer turn flow

`MatchTurnController` is SDL-independent. `StartingColonyDraft` retains the single
committed board, public player records, and private hands after setup. The host
initializes the turn controller once when setup finishes; inventories are not
recreated. A validated action commits its scratch turn, match, and resource
inventory together and advances the existing authoritative revision.

The circular seating order is the original draft order, using explicit roster
IDs. With 2-4 players there is one pilot. With 5-6 players Pilot 2 is three seats
after Pilot 1. Both pilots receive normal reserve entitlements. Trade & Build
runs Pilot 1 then Pilot 2, followed by Flight for Pilot 1 then Pilot 2. Both pilot
positions advance one seat after Flight. `TradingPermission::SupplyOnly` records
Pilot 2's future restriction; trading itself is not implemented.

## Production and inventory

The pure `calculateProduction` operation checks each resolved planet's physical
hex against its owning system's three topology slots, then visits the hex's six
stable vertex coordinates. Occupied vertices earn one card each, for both
colonies and spaceports. A physical planet is visited only once. Dual-number
discs match either value; ice/pirate discs never produce. Rendering/reveal flags
are irrelevant. The resolved setup remains unchanged.

All claims are calculated first. If an ordinary resource pile cannot satisfy
every claim, all claims for that resource are withheld and reported as a
shortage. Other resource types still produce.

`HostResourceReserve` owns the ordinary supply as well as the private reserve.
There are 20 cards per type for 2-4 players and 28 for 5-6 players. Initial
reserves contain 8 or 12 of each, respectively. Configured starting grants come
from the ordinary supply; the existing three-card starting draws come from the
reserve. An unaffordable configuration is rejected before setup begins, with an
instruction to reduce starting resources. Settings ranges are unchanged.

Reserve draws replenish when another card is needed from an empty deck, consuming
8 of each resource for 2-4 players or 10 for 5-6. All reserve awards in one
production sequence commit together. If a complete refill is impossible,
production enters `ReserveBlocked`: ordinary production/discards/theft already
resolved remain committed, reserve grants do not partially commit, and no phase
skip is allowed. **TODO:** agree on a finite-supply partial-refill rule before
adding a recovery action. For now, leave and restart with fewer starting grants
if this situation occurs. No resources are invented or silently substituted.

Normal reserve entitlement uses current settlement and fame VP: below 8 gets
two cards, 8-9 gets one, and 10+ gets none. Extending the two-card bracket below
four VP is the explicitly requested Custom Rounds house rule.

## Seven

1. No planet production. Every player holding more than seven cards selects
   half their hand, rounded down, to return to supply. Only total discard counts
   appear in the public report; discard selections are not broadcast.
2. After all discards, Pilot 1 chooses a nonempty opponent hand. The host picks
   a uniformly random card, transferring it privately. If all opponents are
   empty, the report explicitly records that stealing was skipped.
3. Opponents receive one reserve card each in circular order after Pilot 1.
4. Pilot 1 receives their normal entitlement, then Pilot 2 if applicable. Pilot
   2's seven bonus and normal entitlement are separate effects.
5. Production completes and Trade & Build becomes available.

Pending discards, stealing, or a blocked reserve cannot be bypassed by the
placeholder phase buttons.

## Randomness and CSF10

The persistent public dice generator is seeded with `publicSeed ^ 0x44494345`.
It generates two independent values in 1-6 and does not affect sector generation
or draft-order randomness. The private reserve RNG handles shuffling and theft;
it is separately seeded and never serialized. Fixing the public/private seeds
reproduces their respective streams in the same supported build environment.

This incompatible extension bumps discovery and TCP messages from CSF9 to
**CSF10**. Setup messages retain their structure; ready-state public hand counts
and revisions may now evolve. Turn actions have this bounded structure:

```
CSF10 TURN_ACTION matchId revision actionId action target ore fuel carbon food goods
```

Actions are 0 Roll, 1 Discard, 2 Steal, 3 Finish Trade & Build, 4 Skip Flight.
The target is nonzero only for stealing; resource fields are nonzero only for
discarding. There are no client-supplied dice fields. Socket identity determines
the sender. Duplicate action IDs, stale revisions, old matches, wrong actors,
invalid choices and malformed packets are rejected.

Every ready-state snapshot is sent as `DRAFT`, `TURN`, then recipient-specific
`HAND`, all for one match/revision. `TURN` contains bounded public phase, pilot
stage, dice, supply, discard progress and report fields in frozen roster order;
pilot IDs and VP are derived from the immutable roster and public pieces/fame.
The client stages the pair of public snapshots until its matching hand arrives,
then exposes all three together. Full snapshots recover skipped intermediate
actions/turns. Equal revisions cannot rewrite accepted state or hands. Public
claims are cross-checked against board geometry. No snapshot includes the deck,
private RNG, opponent hands, or reserve/theft card identities.

Supply counts are public as requested. Their changes can allow players to infer
some hidden resource information; this is inherent in publishing exact counts.

## Interface and scope

The setup area becomes a turn panel with numeric dice, RGB player labels, public
hand sizes/VP, the local hand, discard selectors and steal-target buttons. The
production report remains visible through Trade & Build and Flight; long reports
scroll in the left panel. Requests disable controls until acknowledged.

Finish Trade & Build and Skip Flight / End Turn are explicit testing actions.
They never trade, build, move ships, roll speed, or trigger encounters. The board
still supports inspection, pan and zoom. Fit Board, Leave Lobby and Quit move to
the bottom left during turns. Reapplying unchanged button bounds preserves a
mouse press across frames; actual layout changes cancel it.

Disconnects and leaving clear the turn, reserve, private hands and pending
snapshots. Reconnecting/restarting creates fresh match state. No host migration,
construction, movement, victory handling, or editor features were added.

## Verification

`MatchTurnTests` covers 2-6 player sequencing, authorization, reproducible dice,
planet adjacency, special/dual discs, shortages, seven thresholds and choices,
pilot entitlements, conservation, refill success/failure, and snapshot recovery.
`LanMatchProtocolTests` uses raw sockets to exercise malformed packets, replay,
old matches, revision pairing and recipient privacy. `LanLobbyTests` completes
three six-player turns and compares every public snapshot and recipient hand.
`GameBoardIntegrationTests` runs two headless SDL Game objects through four turns,
checks unchanged board pieces and tests buttons across separate input frames.
`ButtonTests` includes unchanged versus changed layout during a held press.

These are automated tests, not live F5/F7 graphical acceptance testing.

Verified with MSVC Debug:

```
cmake --build build --config Debug -- /m:1 /nr:false
ctest --test-dir build -C Debug --output-on-failure
```

The build succeeded and all 14 tests passed (78.91 seconds). After the final
snapshot-history checks and UI cleanup, the five affected turn, protocol, LAN,
SDL integration, and button tests passed again (56.31 seconds). The saved
headless production-panel PNG was visually inspected. The initial sandboxed
build encountered MSVC C1902; running the build with access to the MSVC program
database service resolved it.

## Files changed

- Added `include/MatchTurnController.hpp`, `src/MatchTurnController.cpp`,
  `include/TurnPanel.hpp`, `src/TurnPanel.cpp`, `tests/MatchTurnTests.cpp`, and
  this document.
- Updated `include/HostResourceReserve.hpp`, `src/HostResourceReserve.cpp`,
  `include/StartingColonyDraft.hpp`, `src/StartingColonyDraft.cpp`, and
  `src/StartingSetupActions.cpp` for inventory ownership, accounting, and
  evolving ready-state snapshots.
- Updated `include/LanLobby.hpp` and `src/LanLobby.cpp` for CSF10 actions,
  public/private snapshot pairing, initialization, and cleanup.
- Updated `include/Game.hpp`, `src/Game.cpp`, `src/StartingColonyPanel.cpp`,
  and `src/Button.cpp` for turn controls and cross-frame button behavior.
- Updated `tests/ButtonTests.cpp`, `tests/GameBoardIntegrationTests.cpp`,
  `tests/LanLobbyTests.cpp`, and `tests/LanMatchProtocolTests.cpp`.
- Updated `CMakeLists.txt` and `README.md` for compilation, CTest, and usage.
