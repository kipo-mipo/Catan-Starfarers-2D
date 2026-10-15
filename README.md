# Catan Starfarers 2D

## Standalone hex board editor

Build with `cmake --build build --config Debug`, then run
`build/Debug/BoardEditor.exe assets/boards/classic.json` from the project root.
The editor has visual hex placement/deletion, generated vertices and edges,
inspectors, pan/zoom, and versioned JSON save/load. The reusable `BoardCore`
library is independent of SDL and ImGui. Both `MyGame` and `BoardEditor` link
against it; the game does not link ImGui or any editor implementation.

See [the editor guide](tools/BoardEditor/README.md) for controls, architecture,
format details, sample maps, and the first milestone's remaining work.

## LAN auto-host / auto-join

Run `build/Debug/MyGame.exe` and click **Auto Host / Join** on each computer.
The game searches the local network for about two seconds, joins an open lobby,
or hosts a new one if none is available. Multiple instances on the same computer
can also connect. A full lobby or a started match does not accept new players;
auto-join creates another lobby if it cannot find an open one.

The host is Player 1 and counts toward the **six-player maximum**. Only the host
can click **Start Match**, and it requires **at least two connected players**
and a valid selected board.
The roster marks your player and the host. **Leave Lobby** also cancels a search.
Departures free a slot; losing the host clears the clients' lobby and offers a
retry. There is no host migration. A departure after starting returns the remaining
players to the lobby. Starting freezes the host's settings, creates `GameRules`,
and initializes each runtime player's starting inventory on every instance.
Each instance displays the board chosen by the host. Gameplay is still TODO.

## Lobby board selection

The host's **Board Layout** panel browses JSON files in `assets/boards` with
**Previous** and **Next**. It initially selects `classic.json` when available.
**Refresh / Reload** discovers new files and reloads the displayed file after
editing it in BoardEditor. Invalid files show an error and preserve the last
accepted selection; full diagnostics go to the console. Without any accepted
board, Start Match remains unavailable.

All players see the selected board name and its actual sector count, calculated
from the board's saved sectors rather than embedded in its name. Only the host can change it, and only
before a match starts. The full validated definition (hexes, sectors, starting
tags, labels, and wormholes) travels over TCP, so clients need no local copy.
Late joiners receive the current layout. A departure returns the remaining
players to the lobby with the host's selection retained; leaving or losing the
host clears the old selection. File edits take effect only when reselected or
reloaded, never midway through a match.

`LanLobby` owns the accepted definition without SDL dependencies. Only its host
match-start path reads the sector catalog; board browsing stays in the UI.
`BoardSelectionPanel` handles local browsing and errors. The `CSF8` protocol
sends a bounded, hex-encoded JSON board packet only when the selection changes
or a player joins, followed by a lobby snapshot identifying its revision.
Clients validate the board and commit it with that snapshot before starting.
Pending output is bounded and repeated edits coalesce for slow peers. LAN boards
are limited to **2 MiB of serialized JSON**. All players must use this updated
executable; older wire versions do not discover these lobbies.

## Match board display

Run the game from the project root so the host can browse `assets/boards`.
The existing VS Code F5/F7 workflows already use that working directory and
are unchanged. Start a match with at least two connected players to see the
board. The current asset has **135 hexes and 19 vertex-based sectors**: four
starting sectors, eight one-star sectors, and seven two-star sectors. Its saved
name is `Classic`; the lobby displays `Sectors: 19` separately.
The current working copy uses format v3 with starting tags, which the shared
serializer already supports.

- Middle-mouse drag within the board to pan; use the wheel there to zoom.
- **Fit Board** restores the initial framing.
- Resolved planets, number discs, outpost names, and EMPTY markers fill the
  sectors. Green, gold, and blue footprint shading distinguishes starting,
  one-star, and two-star slots using their three adjacent topology hexes.
- Purple lines with endpoint rings display wormholes on maps that contain them
  (the current classic map has none).
- Resizing letterboxes the existing 1280 x 720 logical canvas. It preserves the
  camera and keeps input coordinates aligned with the UI.
- **Leave Lobby** preserves the existing leave behavior. A peer departure also
  returns remaining players to the lobby and clears their match data.

`Game` owns a `MatchBoard` and `BoardRenderer`. At match entry, `MatchBoard` takes
the synchronized definition, applies complete-map validation, and owns it and
derived topology together. `std::optional<MatchBoardData>` means either both
are present or no board is loaded; `emplace` constructs that value in place,
and `reset` destroys it. `std::move` transfers the loaded vectors/maps into the
owner without an extra copy. No runtime ownership is written into map data.

Match board initialization occurs only in the match-entry branch, after rules
and player initialization. It uses the accepted in-memory definition on both
host and clients, even if local files are subsequently edited or removed.

`BoardRenderer` accepts const references: it neither owns nor changes the map.
It owns only camera/drag state, uses shared `board::corners()` geometry, and
converts integer vertices to world coordinates with `(sqrt(3)/2*x, y/2)`.
Double precision keeps small distances accurate at large supported coordinates.
It has no networking or gameplay responsibilities.

`MatchBoardTests` checks map counts, validation/failure recovery, camera bounds,
independent cameras, and SDL software-rendered sector/wormhole pixels.
`GameBoardIntegrationTests` uses the actual `Game` update/render/input paths,
a headless SDL window, and a real LAN peer on isolated port **45875**. It checks
host and client roles, selection buttons, invalid/missing files, reload recovery,
departure cleanup, restart, and initialization without local board files.
It also checks the Leave Lobby button. The optional `Game` constructor port keeps these tests
away from ordinary games; its default is unchanged. A narrow friend test fixture
can inspect private state without making gameplay members public.

These automated checks do not replace a live two-window test: launch with F5
and F7, auto-connect both instances, start from the host, compare layouts, pan
and zoom independently, resize, leave, and start again. Native graphical input
and the VS Code shortcuts were not exercised during this integration.

Runtime board state and explicitly specified placement rules remain future work.

Discovery uses IPv4 UDP broadcast on port **45873**, and the host advertises an
OS-assigned TCP port for reliable lobby messages. On Windows, allow the executable
through the firewall on your private network. Computers must be on the same LAN;
guest Wi-Fi isolation, VPN routing, and blocked broadcasts can prevent discovery.
There is no internet matchmaking or NAT traversal.

`LanLobby` is independent of SDL. Call `begin()` to find/create a lobby, `update()`
each frame, and `leave()` to release it. Socket work is nonblocking. The host
assigns slots, validates joins, enforces capacity, and distributes membership and
start state and settings. Versioned, bounded messages and heartbeat timeouts handle failed or
unresponsive connections. Windows uses Winsock; the socket adapter also includes
a POSIX implementation (not yet verified on mobile).

## Menu buttons

Before starting, click **YOUR NAME** to edit your display name. Edits update the
lobby list on every computer. Names support up to 24 printable ASCII characters
(the current bitmap font's character set); an empty name displays as `Player`.
The field supports arrow keys, Home/End, Backspace/Delete, Ctrl+A, and Ctrl+V.
Enter or clicking outside finishes editing.

Click or drag the **YOUR COLOR** wheel to choose hue and saturation at full brightness.
Colors are RGB only, with no alpha. Each roster entry uses that player's color
for its text, with a fixed black background. Names and colors
are synchronized by the host, carried into runtime players at match start, and
locked while a match is active. Your choices survive leaving/rejoining in the
same running instance.

`Button` owns its rectangle, label, normal/hover/text colors, and mouse state.
The game uses these for lobby actions and Quit. Configure buttons through the
constructor or `setPosition`, `setSize`, `setBounds`, `setColors`, and `setText`.

```cpp
Button playButton{{100, 200, 240, 64}, "Play",
    {{60, 80, 110, 255}, {90, 130, 180, 255}, {255, 255, 255, 255}}};

// Inside the event loop, convert each event once before passing it to buttons.
SDL_ConvertEventToRenderCoordinates(renderer, &event);
if (playButton.handleEvent(event))
{
    // Start the game here.
}

// Draw after clearing the renderer and before presenting.
playButton.render(renderer);
```

A click requires a left-button press and release inside the button. Focus loss
or leaving the window cancels the press. Labels use SDL's built-in ASCII bitmap
font, centered horizontally and vertically at 2x size and shrunk to fit when
necessary. Use single-line ASCII labels; custom fonts and Unicode would require
a font renderer such as SDL_ttf.

## Host match settings

The host opens **Match Settings** from the lobby. Close or Escape returns to the
lobby without resetting values. The modal groups Game Rules, Starting Equipment,
and Starting Resources in a clipped viewport with a scroll indicator. Wheel over
the menu to scroll; sliders retain their drag until release or focus loss, and
the wheel is ignored during dragging. Hidden controls cannot receive clicks and
modal events never reach board selection or Start Match underneath.
Click or drag a slider to change its value in steps of 1. Recommended ranges are guidance; amber values
are outside the recommendation but still valid within the hard caps.

| Setting | Default | Recommended | Hard caps |
| --- | --- | --- | --- |
| Victory points to win | 15 | 10-20 | 5-25 |
| Starting cannons | 0 | 0-2 | 0-6 |
| Starting boosters | 0 | 0-2 | 0-6 |
| Starting freight pods | 0 | 0-2 | 0-5 |
| Starting ore, fuel, carbon, food, goods (each) | 0 | 0-3 | 0-10 |

`LanLobby::setSettings` accepts valid edits only from the local host before start.
Clients receive the settings with membership and the start flag in one validated
snapshot. Leaving the lobby or losing the host resets settings to defaults.
A departure during a match returns the remaining players to the lobby, retaining
the host's choices for the next start. The wire version is now `CSF8`; all players
must use the updated executable.

Starting colony placement defaults to **Classic**, with a saved Custom round
count of 3. Choose one of three modes:

| Mode | Rounds per player | Capacity rule |
| --- | --- | --- |
| Classic | 3 for 2-4 players; 2 for 5-6 | All placements must fit; never reduces rounds automatically |
| Fill Evenly | Actual starting sites / connected players | Exact division required; every site used |
| Custom Rounds | Host-selected positive count, edited with +/- | All placements must fit; remaining sites stay unused |

Custom input is bounded at 10,000 for transport safety, with no three-round or
physical-piece limit. Structural validation is separate from contextual capacity
validation: changing boards or membership preserves settings even when they no
longer fit. The lobby shows the mode, rounds, and any incompatibility beside the
Start controls; both `canStart()` and `startMatch()` enforce validity.

`calculateStartingPlacementPlan` in `StartingPlacement.hpp/.cpp` is pure game
logic linked to BoardCore, independent of SDL and networking. It validates the
board, then finds the three ordinary edge-neighbors of each starting sector
center which share exactly two of that sector's planet hexes. It rejects invalid
or duplicate sites and exposes sorted, unique `VertexCoord` coordinates. Sector
centers and wormhole links never add capacity. The same function supplies the
menu preview and authoritative start validation. Lobby previews are cached by
board revision, settings, and player count; start independently revalidates.

The live preview includes capacity, equal rounds, planned/unused sites, and the
projected result of one future spaceport upgrade: rounds minus one colonies,
one spaceport, and rounds plus one victory points. One-round setups and projected
VP at or above the target show advisories without changing rules or blocking an
otherwise valid plan. With no selected board the preview is unavailable.

CSF8 appends explicit mode (0 Classic, 1 Fill Evenly, 2 Custom Rounds) and custom
round count fields after the original nine numeric fields and before identities
in STATE. Receivers reject malformed enums and out-of-range integers before
committing a snapshot, and validate placement capacity for a started match using
the transferred board. Incompatible lobby settings are accepted without dropping
clients. Late joins receive the full settings; settings freeze during a match.
The original numeric wire order remains stable; placement fields are separate
from slider metadata. CSF5 peers are incompatible with CSF8 discovery/traffic.

No pieces, ownership, node picking, upgrades, or placement turns are created.
The next milestone can consume `roundsPerPlayer` and `sites` to validate placement
intents and execute alternating forward/reverse rounds under host authority.

`Slider` follows the same renderer-coordinate event/render pattern as `Button`:

```cpp
Slider slider{{100, 200, 280, 24}, 5, 25, 1}; // bounds, min, max, increment, optional SliderColors
slider.setValue(15);
if (slider.handleEvent(event)) { /* read slider.value() */ }
slider.render(renderer);
```

Use `setBounds`, `setPosition`, `setSize`, and `setColors` to customize it.
Values are clamped and snapped; clicks and drags work across the track. Focus
loss or leaving the window cancels dragging. Call `cancelInteraction` when hiding
a slider. Reversed ranges and nonpositive increments throw `std::invalid_argument`.
`GameRules` owns a validated settings copy, assigns starting inventories through
`Player` operations, and uses the chosen victory target in `hasWon`.

Build with `cmake --build build --config Debug`. Run the button, identity, settings, rules, and LAN checks
with `ctest --test-dir build -C Debug --output-on-failure`.
The LAN tests use real local sockets on a separate discovery port, **45874**;
run only one copy of that test at a time.

`StartingPlacementTests` covers the requested mode/player/sector matrix, stable
unique coordinates, malformed boards, wormholes, numeric bounds, unused sites,
and VP advisories. `SettingsTests` covers every slider through scrolling, mode
and +/- edits, hidden hit testing, drag cancellation, clip restoration, and
scaled button labels. `ButtonTests` also checks partially clipped enlarged text.
The LAN suites cover all placement fields, join-induced incompatibility, invalid
capacity, malformed snapshots, frozen match settings, and leave/rejoin resets.
`GameBoardIntegrationTests` exercises modal input routing, live previews, and
resized logical coordinates in two actual headless Game windows; it saves
`build/seeded-match.png-settings.png` and
`build/seeded-match.png-settings-scrolled.png` for visual inspection.



## Seeded planetary setup

Match start now fills the selected board's existing sector slots from
`assets/sectors/starfarers_sector_catalog.json` (schema version 3). Only the host
needs that file. Errors such as missing catalog files, unsupported starting tags,
or insufficient sectors/discs leave everyone in the lobby; the host sees the
reason below the controls and in the console. Fix the problem and retry Start Match.
The supplied catalog was missing its version field; `schemaVersion: 3` was added
without changing its verified component contents.

The classic map receives four fixed starting systems, eight exploration planetary
systems, four outposts, and three empty sectors. It uses 12 starting discs and all
24 exploration discs. One randomly chosen one-star empty sector is excluded before
shuffling. Smaller maps draw without replacement from those same eligible pools.
Maps needing more than eight one-star or seven two-star sectors fail explicitly;
Epsilon/Zeta starting systems are not supplied. The five reserve discs are loaded
but never assigned during setup.

### Reproducing a match

The active 32-bit seed appears above the player list and is logged on host and
clients. Normal starts choose a new seed using `std::random_device`. For a fixed
seed, launch the host from a PowerShell terminal at the project root:

```powershell
$env:STARFARERS_SEED = "42"
.\build\Debug\MyGame.exe
```

Launch the other instance normally (including the existing F5/F7 workflow), join
the host, select the same map, and start. The host reads this variable at match
start; clients ignore it. An empty, negative, or out-of-range value is an error.
To use fresh seeds on subsequent launches from that terminal:

```powershell
Remove-Item Env:STARFARERS_SEED
```

An environment change in a terminal does not alter the environment of an already
running VS Code process. For debugging through F5, the same variable can optionally
be supplied through the launch configuration's `environment` setting. No keyboard
shortcuts or VS Code configuration were changed by this milestone. Tests can pass
an explicit seed to `LanLobby::startMatch(seed)` instead of reading the environment.

Reproduction requires the same map, catalog, and supported build environment.
The generator seeds one `std::mt19937` once, orders board slots by stable vertex
coordinates and catalog entries by ID before drawing, excludes the one-star empty,
shuffles each star pool, and shuffles each disc pool independently. Exploration
planetary systems get one of three cyclic orientations. Starting resource layouts
and orientations stay fixed; only their three number discs are shuffled.
Standard-library shuffle/distribution implementations may differ across platforms,
which is why clients receive complete assignments rather than rerunning the seed.

### Responsibilities and planet positions

- `SectorCatalog.hpp` / `SectorCatalog.cpp`: typed templates, resources, symbols,
  physical disc identities, and a bounded JSON loader separate from BoardSerializer.
- `MatchSetup.hpp` / `MatchSetup.cpp`: pure setup generation with explicit board,
  catalog, and seed inputs, plus apex-first geometry derived from BoardTopology.
- `MatchSetupSerializer.cpp`: bounded wire JSON and validation against the board.
- `LanLobby`: chooses a host seed, generates once per successful start, and exposes
  the immutable setup through a const accessor for the match's lifetime.
- `BoardRenderer`: draws the resolved data; no catalog loading or RNG calls.

`BoardDefinition` remains the persistent editor-authored layout. Resolved content
is separate and is never written into map JSON. Each resolved sector stores its
stable center `VertexCoord`, catalog ID, type/rating, starting tag or civilization,
and clockwise offset. Its planet vector is indexed by physical board slot. Each
planet also retains its `HexCoord`, original catalog planet index, resource,
symbol, and complete assigned disc.

Slot 0 is the horizontally centered apex hex, whether the footprint points up or
down. For apex-up sectors the order is top, bottom-right, bottom-left; for apex-down
it is bottom, upper-left, upper-right. This comes from the board's integer hex
centers `(2*q+r, 3*r)`, not `BoardNode::hexes` iteration order or temporary NodeIds.
For a physical slot, `catalogPlanetIndex = (slot + clockwiseOffset) % 3`.
Offsets 0, 1, and 2 only rotate; they never reverse the catalog's clockwise order.
Starting offsets currently stay zero. A future explicit map offset belongs at the
starting-sector placement step, without changing catalog identity or slot geometry.

A disc's `(pool, sourceIndex)` identifies its physical instance. Production discs
store a vector of triggering rolls; pirate-base discs store cannon strength; ice
planet discs store their special requirement in a separate variant. Repeated face
values are not deduplicated, and a `3/12` disc remains one disc.

### Atomic LAN transfer

The incompatible wire extension uses **CSF8** for discovery and TCP messages, so
all instances must be rebuilt. The host queues any changed `BOARD` first, then a
`MATCH <boardRevision> <matchRevision> <resolved JSON>` message, the initial
`DRAFT` snapshot, then `STATE` with both revisions. Resolved JSON is limited to 128 KiB, 64 sectors, three planets per
planetary sector, bounded strings/numbers/arrays, and 24 levels of JSON nesting.
The existing 2 MiB board limit and bounded send/receive queues remain in place.

The client stages the board, setup, and initial draft privately and commits them only with the
fully validated matching STATE. Validation includes map footprints, star ratings,
starting identities, rotations, disc compatibility, unique sector/disc identities,
and valid variant contents. Incomplete, stale, duplicate, or malformed updates
cannot enter a match. Unchanged setups are not resent on heartbeats. Client code
does not access a catalog file and never invokes the setup generator. A departure,
Leave Lobby, or host loss clears the setup; the next start generates a new one.

### Temporary presentation and checks

`BoardPresentation::revealAllDiscoveryForTesting` defaults to true. It controls
presentation separately from authoritative data; it does not implement discovery
rules or a visibility engine. Colored circles mark the three physical planet hexes:
ore red, fuel orange, carbon blue, food green, and goods temporary violet. Labels
show all roll values, `P4` for cannon requirement 4, and `I3` for ice requirement 3.
Outposts show civilization names, empty sectors show EMPTY, and starting systems
retain their Greek names. Labels disappear at very small zoom levels. Pan, zoom,
Fit Board, grid boundaries, wormholes, players, and match controls remain available.

Build and run all checks:

```powershell
cmake --build build --config Debug --parallel 4
ctest --test-dir build -C Debug --output-on-failure
```

`MatchSetupTests` covers catalog rejection, both footprint orientations, cyclic
rotations, deterministic/reordered inputs, inventory/disc compatibility, custom-map
failures, wire round trips, malformed JSON, and software-rendered planet pixels.
`LanLobbyTests` exercises real socket synchronization and fixed/fresh-seed restarts.
`LanMatchProtocolTests` uses a deliberately independent test host to exercise
partial TCP messages, missing setup, invalid/stale revisions, malformed/oversized
payloads, atomic commit, and immutable active matches. LAN fixtures use separate
ports 45874 through 45877; do not run simultaneous copies of the same test.

`GameBoardIntegrationTests` runs two actual Game objects with SDL dummy windows,
compares the rendered board pixels between host and client, exercises both roles,
and verifies clients work without local map/catalog files. The suite writes
`build/seeded-board.png`, `build/seeded-match.png`, and
`build/seeded-match.png-client.png` for visual inspection. These tests exercise
local real sockets and software rendering; they do not replace a manual test of
two separate computers, hardware rendering, or F5/F7 keyboard bindings.

The seeded-sector milestone stops before gameplay. Starting colony placement is
implemented by the subsequent milestone below; production, dice, movement,
discovery, combat, trading, and new victory rules remain unimplemented.


### Files changed for this milestone

| Files | Purpose |
| --- | --- |
| New `include/SectorCatalog.hpp`, `src/SectorCatalog.cpp`, `src/SetupJson.hpp` | Typed catalog, physical discs, strict JSON helpers and loading. |
| New `include/MatchSetup.hpp`, `src/MatchSetup.cpp`, `src/MatchSetupSerializer.cpp` | Resolved data, geometry, seeded generation, bounded serialization. |
| `include/LanLobby.hpp`, `src/LanLobby.cpp` | Host generation, fixed seed, CSF8 transfer and lifecycle. |
| `include/BoardRenderer.hpp`, `src/BoardRenderer.cpp`, `include/Game.hpp`, `src/Game.cpp` | Revealed sector graphics, legend, seed, setup errors, game integration. |
| New `tests/MatchSetupTests.cpp`, `tests/LanMatchProtocolTests.cpp` | Setup/rendering checks and adversarial socket protocol checks. |
| `tests/LanLobbyTests.cpp`, `tests/GameBoardIntegrationTests.cpp`, `tests/BoardTests.cpp` | Restart/synchronization coverage, two-window rendering, removal of dependencies on absent sample files. |
| `include/GameRules.hpp`, `src/GameRules.cpp`, `include/Player.hpp`, `src/Player.cpp` | Const-correct read-only score calculation/getters, preserving the existing `hasWon` change that otherwise failed compilation. |
| `CMakeLists.txt`, `README.md`, `assets/sectors/starfarers_sector_catalog.json` | Build/tests/docs and the missing schemaVersion field. |

The existing untracked SDL source tree was not modified. Board layout JSON and
VS Code shortcuts were not modified.

## Starting colony placement

Start a match with 2–6 players and a valid placement configuration. Click any
board node to inspect it. A green ring marks an available starting site; a white
ring follows hover and gold rings mark selection. Confirm with **Place Colony**
on your turn. Selection alone never places anything. Owner-colored squares with
contrasting borders represent colonies. The panel displays the actual shuffled
player order by roster ID, with a name/color key below it. Rounds alternate
forward/reverse, including consecutive turns at the ends of the order.

`BoardNodePicker` searches all topology vertices using `BoardRenderer::toScreen`.
It chooses the nearest visible node within 12 logical pixels, breaking exact ties
by `VertexCoord`. Game converts SDL events into logical renderer coordinates
first. UI clicks lie outside the board viewport and leave selection alone;
empty board clicks clear it. Middle drag, wheel zoom and Fit Board still work.
Hover, selection and the pending UI selection remain local.

`calculateStartingPlacementPlan` remains the only site/capacity/round calculator.
`StartingColonyDraft` consumes that plan and owns a `BoardState`. The latter's
private map associates stable vertex coordinates with a settlement type and the
owner's LAN roster ID. Consumers receive const references, so the UI cannot
silently mutate occupancy. Draft placement validates the turn, topology, sector
centers, legal-site membership, occupancy and per-player limit before inserting.
Completed placements count all settlements, including upgraded spaceports.
`colonyCount`, `spaceportCount`, and `settlementCount` distinguish pieces from
placement progress. `GameRules::settlementVictoryPoints(board, playerId)` derives
the actual setup score from this map (1 VP per colony, 2 per spaceport). The panel
uses this helper; legacy `Player` counters and its unrelated scoring API are
preserved but do not determine setup scores. No win evaluation runs during setup.

The host shuffles the roster with a separate `mt19937` seeded from the match seed
(XOR `0x434f4c4f`); this does not consume or change sector-generation randomness.
Only the host shuffles. Clients receive the actual order. A fixed seed repeats
the order on the same standard-library implementation; cross-platform shuffle
equivalence is unnecessary because the chosen order is transmitted.

CSF8 uses these bounded TCP messages (all require the CSF8 prefix):

```text
PLACE <matchId> <expectedSetupRevision> <actionId> <vertexX> <vertexY>
UPGRADE_PORT <matchId> <expectedSetupRevision> <actionId> <vertexX> <vertexY>
DRAFT <matchId> <revision> <phase> <activePlayer> <completedUpgrades> <playerCount> <ordered IDs...> <rounds> <settlementCount> <x y owner type...>
REJECT <matchId> <actionId> "short explanation"
```

Match IDs increment in a randomly chosen host-session range and survive local
leave/rejoin. The host derives remote identity from the joined socket and uses
the same validation function for local requests. It rejects old matches, stale
revisions, repeated action IDs and illegal placements/upgrades without advancing
the turn or revision. Malformed messages follow the existing disconnect policy. The client
allows one pending request; acceptance is confirmed by authoritative occupancy,
and rejection clears the pending request with feedback. Both actions share the
connection's increasing action IDs, including across match restarts, so old IDs
cannot be reused. Pending action/selection state is cleared when the match ends.

Snapshots contain complete occupancy and order, never repeated geometry or
catalog contents. Their count is bounded by the existing placement plan, their
owners/counts are checked against snake progress, and their coordinates must be
legal sites. Older revisions cannot replace newer ones; equal snapshots are
idempotent, and newer ones must preserve coordinates, owners and accepted
spaceport choices. Only Colony-to-Spaceport transitions are allowed. Spaceports
require all placements to be complete, exactly one for each player in a prefix
of the frozen original order, with none for later players. Phase, active player,
counts and revision must agree with that progression. Thus a snapshot can skip
intermediate actions while remaining verifiable. Heartbeats
repeat the current snapshot so UI actions can recover. Initial draft data joins
the existing atomic match-start commit. A slow peer receives the empty initial
draft before any newer occupancy. A reset boundary is preserved across rapid
restarts, even if an intermediate lobby heartbeat is coalesced.

When the draft completes, `closedStartingSite(node)` derives which unused
starting sites are unavailable. Nodes are not deleted, and no dummy colonies
are created. The final colony action enters **Starting Spaceport Selection**.
Each player, in the original randomized order (without reversal or another RNG
call), chooses an owned ordinary colony and confirms **Upgrade to Spaceport**.
The free upgrade changes only its type, retaining the node and owner. It consumes
no items/resources, cannot be repeated or changed, and adds no settlement. Even
Custom One Round is valid: it leaves zero colonies and one spaceport per player.

`StartingColonyDraft` remains the sole setup controller and BoardState owner.
Its explicit `MatchSetupPhase` progresses from `StartingColonies` to
`StartingSpaceports` to `AwaitingStartingShips`. Phase changes belong to the same
accepted action as the last placement/upgrade. An explicit `revision_` increments
once per accepted action; it is no longer the occupied-node count. For example,
a two-player Classic match has 6 occupied nodes at revision 6 and still 6 nodes
at revision 8, after both upgrades. Rejections do not change it. This mutable
setup revision is separate from `matchId()` (new match identity) and the board
revision (selected layout).

The same picker and panel handle both actions. Green rings identify the active
local player's eligible colonies, gold rings mark selection, and a white outer
diamond distinguishes spaceports from colony squares while keeping owner RGB.
Confirmation is disabled for empty/foreign/upgraded nodes, waiting players and
pending requests. The submitted selection clears only after the expected piece
type is confirmed, so an existing colony cannot falsely acknowledge an upgrade.

After all choices, **Initial Setup Complete** shows the settlement counts and
actual starting VP and stops at **Starting Spaceship Deployment (Not implemented
yet)**. No ships or gameplay are initialized. Departure clears setup state and
pending requests; a subsequent match starts with an empty colony draft. CSF7
peers are incompatible with CSF8 discovery and messages.

The spaceport milestone extends the existing headers/implementations for
`BoardState`, `StartingColonyDraft`, `StartingColonyPanel`, `LanLobby`, and
`GameRules`, plus this README and four existing test suites: starting draft,
LAN protocol, LAN lobby and Game integration. No new source files or CMake targets
are needed. The existing `BoardNodePicker` and Game event routing are reused.

The additional tests cover all valid placement modes with 2–6 players, custom
1–4 rounds, deterministic order and ties, arbitrary-node picking, pan/zoom,
resizing/letterboxing, invalid turns/sites, equal counts, completion and closed
sites. Raw socket requests test host validation, replay/stale-match rejection,
controlled feedback and departure. Two headless Game instances complete Classic,
Custom Four Rounds and Fill Evenly through real SDL mouse/button events and check
owner-color pixels and matching board frames. They now finish spaceport upgrades
as well, check confirmation/pending behavior and the distinct spaceport silhouette.
Rule tests include Classic two/five players, Fill Evenly, Custom Four and Custom
One; raw-socket tests reject illegal upgrades and malformed typed snapshots,
and recover from skipped upgrades. Six-player LAN tests also cancel during
spaceport selection and verify clean restarts. Previews include
`build/seeded-match.png-selection.png`,
`build/seeded-match.png-spaceport-selection.png` and `build/seeded-match.png`.
These are automated dummy-window/software-renderer checks, not a manual two-window
or two-computer acceptance test. F5/F6/F7 configuration, board JSON, sector
catalog, seeded generation and BoardEditor sources remain unchanged.
