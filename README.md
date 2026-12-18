# Catan Starfarers 2D

## Portable Windows Release

From the project root in PowerShell or Command Prompt, run this with CMake
and the Visual Studio C++ build tools installed and SDL3 in `external/SDL`.

```bat
cmd /c "cmake -S . -B build && cmake --build build --config Release --target package_windows --parallel 8"
```

Each run replaces `dist/Windows/`. Copy the entire folder to another Windows PC
of the same architecture and launch `MyGame.exe`. Keep `assets/` beside it.
SDL3 and the MSVC runtime are linked statically, so the other PC needs neither
Visual Studio nor the source tree.

## Playing and testing the interface

Choose **Edit profile** for your name and color. **Play LAN Multiplayer** starts
automatic LAN search on Windows and iPhone. If there is no open lobby, the
devices elect a host. Keep an iPhone host in the foreground. The host selects
the board and configures the match. **Controls** explains mouse and touch gestures.

For manual setup, choose **Host LAN Game** on one device. Use **Next IP**
if needed and **Copy Address** to share the IPv4 address and TCP port.
Enter them separately in **Join by IP** on the other device. See the
[iPhone build and device checklist](docs/ios-build.md) for CMake presets,
signing, permissions, troubleshooting and update instructions.

Use `build/Debug/MyGame.exe --mobile-preview` for the compact landscape HUD
and direct join flow. Use 127.0.0.1 for a host on the same PC.
The [milestone guide](docs/ui-mobile-milestone-4.md) covers encounter selection,
automatic Flight completion, touch input and reproducible screenshots.
The [mobile roadmap](docs/mobile-integration-roadmap.md) describes packaging,
LAN permissions and the remaining device work. Windows remains the verified target.

## Experimental Party Mode

1. On the computer connected to the TV, choose **Host Party Mode (beta)**.
   Keep this instance open. It hosts the match and takes no player seat.
2. Use the same Party Mode build on each of 2–6 controllers. Join with
   **Play LAN Multiplayer** or **Join by IP**. Each device gets one seat.
3. Select the board, match settings and **Start Match** on the shared display.

The shared screen shows the discovered board, standings, current activity,
dice and mothership animations. Scroll the history at the bottom for earlier
moves. Pan, zoom and **Fit Board** affect only that screen.

Your controller shows your hand, equipment and score. Open **Production**
for potential yields by roll. **View Board** lets you inspect the map while
waiting. Required choices, new trade offers and map selections open automatically.
For construction, choose **Build / Upgrade** and then the piece to place.
Use **Controller** to leave an optional map view. The normal **Host LAN Game**
and automatic hosting options still use the full interface.

Controller seats support the usual pause and rejoin flow. The display has no
player ticket. If a backup takes over after the display disconnects, players
continue in the standard interface. This prototype cannot reattach the TV
mid-match. As with standard LAN play, use trusted devices. The display host
and backup hold authoritative private state in memory.

## Finishing a match

At victory, **Game Over** shows the winner's name, color, points and target on
every connected screen. Select any standing to inspect its five VP sources.
**View Board** keeps discoveries and pieces visible, with pan, zoom and
**Fit Board**. **Final Scores** returns to the standings. Hidden sectors stay
hidden and gameplay controls are unavailable.

**Leave Lobby** disconnects you. A client leaving the results screen can rejoin
while the host keeps the session open. A synchronized backup can take over the results screen.
**Quit** exits the game.

## Reconnecting at a LAN party

A lost connection pauses the match. The host sees the missing player's name
and can choose **Wait for Player** or **Skip Player's Turn** when the rules
allow it. A skipped player keeps their seat, pieces, points and hand, receives
production, and can rejoin at the next legal interaction. Mandatory setup,
genuine encounter decisions, card choices and required moves wait for them.
The host can also confirm **End Match** to return everyone still connected to
the lobby.

The roster marks the **Host** and **Backup**. The host prefers a desktop
backup. If the host quits, loses Wi-Fi or goes into the background, keep
the backup running. After the old host's authority expires the backup takes
over. The former host can return as a player. The new host has the same wait
and skip controls.

Clients retry automatically. Use **Rejoin Last Lobby** on the same device
after leaving or restarting. Play on a trusted LAN. The host and designated
backup hold private game state in memory. The game shows only your own hand.
TCP traffic, including initial seat keys and checkpoints, is unencrypted.
If the backup cannot safely take over, play stops. Losing both copies ends
the game. See [host migration](docs/turn-flow.md#automatic-host-migration).
See [connection recovery and automatic choices](docs/turn-flow.md#connection-recovery).

See [full-match testing](docs/full-match-testing.md) for seeded 2–6 player
games, loopback verification, SDL screenshots and the manual acceptance list.

## Multiplayer gameplay

See [Board controls and turn flow](docs/ui-gameplay-milestone-2.md) for the current interface.
The host rolls production and shakes the mothership automatically. Confirm placement,
construction and movement on the map. Use **Menu** to leave or quit.

All players need **CSF25**. During Trade & Build, click a card in your hand
for each copy you want to give. Choose cards under **You Receive** and
use the minus control or right-click to subtract. **Offer to Players** sends one offer to everyone.
Open **Replies** to see responses. You can review a counteroffer or choose
**Confirm Trade** beside one player. Only that pair exchanges cards.
**Close** or Escape dismisses the view. **Cancel Offer** ends the negotiation.

For a supply exchange, select complete groups and use **Trade with Supply**. You can still build or use the supply during a negotiation.
Pilot 2 can respond to Pilot 1 and has a supply-only opportunity afterward.
See [trading and synchronization](docs/turn-flow.md#player-trading) and
[the HUD guide](docs/ui-art-milestone-1.md#resource-cards-and-trading).

Earlier milestones include [paid Spaceports](docs/ship-construction.md)
and [partial reserve refills](docs/turn-flow.md),
[prototype encounters, combat and shared multiplayer decisions](docs/encounters.md), building on
[ice planet terraforming and pirate base liberation](docs/special-planets.md), building on
[all 20 Friendship Cards and their abilities](docs/friendship-cards.md),
[Trade Stations, Freight Pods and friendship markers](docs/trade-stations.md) and
[authoritative discovery and real fog of war](docs/discovery.md) and preserving
[context-aware actions, resource notifications and colony founding](docs/colony-founding-and-ui.md)
on top of [host-authoritative Flight](docs/flight.md). Older milestone descriptions
below retain their historical protocol details.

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

Run `build/Debug/MyGame.exe` and click **Play LAN Multiplayer** on each computer.
The game searches the local network for about two seconds, joins an open lobby,
or hosts a new one if none is available. Multiple instances on the same computer
can also connect. A full lobby or a started match does not accept new players;
auto-join creates another lobby if it cannot find an open one.

The initial host is Player 1 and counts toward the **six-player maximum**. Only the host
can click **Start Match**, and it requires **at least two connected players**
and a valid selected board.
The roster marks your player and the host. **Leave Lobby** also cancels a search.
Before start, departures free a slot. During play, seats stay reserved.
Host migration preserves the original seat numbers and turn order.
Starting freezes the host's settings, creates `GameRules`,
and initializes each runtime player's starting inventory on every instance.
Each instance displays the board chosen by the host and enters starting placement.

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
Lobby joiners and returning players receive the current layout.
The host retains the selection when ending a paused match. File edits take effect only when reselected or
reloaded, never midway through a match.

`LanLobby` owns the accepted definition without SDL dependencies. Only its host
match-start path reads the sector catalog; board browsing stays in the UI.
`BoardSelectionPanel` handles local browsing and errors. The `CSF12` protocol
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
- **Leave Lobby** cancels automatic retries. A client can still use
  **Rejoin Last Lobby** while the original session exists.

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

Before starting, choose **Edit profile** and tap the name field to edit your display name. Edits update the
lobby list on every computer. Names support up to 24 printable ASCII characters
(the current bitmap font's character set); an empty name displays as `Player`.
The field supports arrow keys, Home/End, Backspace/Delete, Ctrl+A, and Ctrl+V.
Enter or clicking outside finishes editing.

Click or drag the color wheel to choose hue and saturation at full brightness.
Colors are RGB only, with no alpha. The roster shows a tinted ship and color strip beside each name. Names and colors
are synchronized by the host, frozen in the match roster at match start, and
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
A returning player receives the original host settings and board.
All players must use the updated executable.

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
one spaceport, and rounds plus one victory points (plus one fame VP for 5�6 players). One-round setups and projected
VP at or above the target show advisories without changing rules or blocking an
otherwise valid plan. With no selected board the preview is unavailable.

CSF12 appends explicit mode (0 Classic, 1 Fill Evenly, 2 Custom Rounds) and custom
round count fields after the original nine numeric fields and before identities
in STATE. Receivers reject malformed enums and out-of-range integers before
committing a snapshot, and validate placement capacity for a started match using
the transferred board. Incompatible lobby settings are accepted without dropping
clients. Late joins receive the full settings; settings freeze during a match.
The original numeric wire order remains stable; placement fields are separate
from slider metadata. CSF5 peers are incompatible with CSF12 discovery/traffic.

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

The host uses separate seeds for gameplay and hidden setup. Neither the hidden
seed nor the complete board is sent to clients. For reproducible development,
launch the host from a PowerShell terminal at the project root:

```powershell
$env:STARFARERS_SEED = "42"           # Draft order, production and mothership RNGs
$env:STARFARERS_DISCOVERY_SEED = "734" # Host-only sector assignment and discs
.\build\Debug\MyGame.exe
```

Launch the other instance normally, including the existing F5/F7 workflow.
Both variables are read by the host at match start. Remove them to restore
independent `std::random_device` initialization. An environment change in a
terminal does not change the environment of an already running VS Code process.
`LanLobby::startMatch(seed)` controls only the gameplay seed. See
[discovery.md](docs/discovery.md) for the public/private boundary and the limits
of this noncryptographic 32-bit development seed interface.

Reproduction requires the same map, catalog, and supported build environment.
The generator seeds one `std::mt19937` once, orders board slots by stable vertex
coordinates and catalog entries by ID before drawing, excludes the one-star empty,
shuffles each star pool, and shuffles each disc pool independently. Exploration
planetary systems get one of three cyclic orientations. Starting resource layouts
and orientations stay fixed; only their three number discs are shuffled.
Standard-library shuffle/distribution implementations may differ across platforms,
which is why clients receive revealed assignments rather than rerunning the seed.

### Responsibilities and planet positions

- `SectorCatalog.hpp` / `SectorCatalog.cpp`: typed templates, resources, symbols,
  physical disc identities, and a bounded JSON loader separate from BoardSerializer.
- `MatchSetup.hpp` / `MatchSetup.cpp`: pure setup generation with explicit board,
  catalog, and seed inputs, plus apex-first geometry derived from BoardTopology.
- `MatchSetupSerializer.cpp`: bounded wire JSON and validation against the board.
- `LanLobby`: chooses an independent secret discovery seed and generates once.
  Its const accessor exposes only the evolving public projection.
- `BoardRenderer`: draws only public contents; no catalog loading or RNG calls.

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

The current wire format uses **CSF25** for discovery and TCP messages, so
all instances must be rebuilt. The host queues any changed `BOARD` first, then a
`MATCH <boardRevision> <matchRevision> <public JSON>` message, the initial
`DRAFT` snapshot, then `STATE` with both revisions. Subsequent ready-state
snapshots stage public `VIEW` with `DRAFT`, `TURN` and recipient-only `HAND`.
The hidden assignment goes only to the designated backup in a separate
private checkpoint. The discovery seed stays on the generating host. Public JSON is limited to 128 KiB, 64 sectors, three planets per
planetary sector, bounded strings/numbers/arrays, and 24 levels of JSON nesting.
The existing 2 MiB board limit and bounded send/receive queues remain in place.

The client stages the board, setup, and initial draft privately and commits them only with the
fully validated matching STATE. Validation includes map footprints, star ratings,
starting identities, rotations, disc compatibility, unique sector/disc identities,
and valid variant contents. Incomplete, stale, duplicate, or malformed updates
cannot enter a match. Unchanged setups are not resent on heartbeats. Client code
does not access a catalog file and never invokes the setup generator. Rejoining
restores the running match from a complete personalized snapshot.

### Public presentation and checks

The renderer now accepts only the public discovery view. Unrevealed sectors show
neutral star backs; they have no resource/disc/civilization data on clients.
The former reveal-all switch has been removed. Colored circles mark the three physical planet hexes:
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

The seeded-sector milestone stopped before gameplay. Later milestones added
starting colony placement, production, Flight and player trading.


### Files changed for this milestone

| Files | Purpose |
| --- | --- |
| New `include/SectorCatalog.hpp`, `src/SectorCatalog.cpp`, `src/SetupJson.hpp` | Typed catalog, physical discs, strict JSON helpers and loading. |
| New `include/MatchSetup.hpp`, `src/MatchSetup.cpp`, `src/MatchSetupSerializer.cpp` | Resolved data, geometry, seeded generation, bounded serialization. |
| `include/LanLobby.hpp`, `src/LanLobby.cpp` | Host generation, fixed seed, CSF12 transfer and lifecycle. |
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
settlement points from this map (1 VP per colony, 2 per spaceport).
`StartingColonyDraft::setupVictoryPoints` adds `fameMedalPieces / 2`; legacy
`Player` counters do not determine setup scores. No win evaluation runs during setup.

The host shuffles the roster with a separate `mt19937` seeded from the match seed
(XOR `0x434f4c4f`); this does not consume or change sector-generation randomness.
Only the host shuffles. Clients receive the actual order. A fixed seed repeats
the order on the same standard-library implementation; cross-platform shuffle
equivalence is unnecessary because the chosen order is transmitted.

CSF12 uses these bounded TCP messages (all require the CSF12 prefix):

```text
PLACE <matchId> <expectedSetupRevision> <actionId> <vertexX> <vertexY>
UPGRADE_PORT <matchId> <expectedSetupRevision> <actionId> <vertexX> <vertexY>
DEPLOY_SHIP <matchId> <expectedSetupRevision> <actionId> <vertexX> <vertexY> <shipType>
BONUS <matchId> <expectedSetupRevision> <actionId> <upgradeType>
SKIP_BONUS <matchId> <expectedSetupRevision> <actionId>
DRAFT <matchId> <public setup snapshot...>
HAND <matchId> <setupRevision> <recipientId> <expectedHandSize> <ore> <fuel> <carbon> <food> <goods>
REJECT <matchId> <actionId> "short explanation"
```

The `DRAFT` snapshot begins with revision, phase, active player, completed ports,
player count, frozen ordered IDs, rounds, and settlement count/entries. It then
contains ship count and `(id, owner, type, x, y)` entries, resolved bonus count,
one bonus outcome per ordered player, grant-completion flag, designated first
player, the three remaining bonus-pool counts, and each ordered player's three
equipment counts, public hand size and fame medal count. Upgrade/equipment/pool
order is Booster, Freight Pod, Cannon. Bonus outcomes are Pending=0, Skipped=1,
Booster=2, Freight Pod=3, Cannon=4; ship types are Colony=0, Trade=1.
No exact resource hands, deck order, RNG state, immutable geometry or catalog
appear in this public snapshot.

Match IDs increment in a randomly chosen host-session range and survive local
leave/rejoin. The joined socket determines the sender's player ID. Host-local
requests follow the same validation path. All five action types share the
seat's increasing action IDs across reconnects and match restarts. Stale
revisions, duplicate IDs, wrong matches, wrong turns and invalid actions receive
an explanation without changing setup. Malformed traffic follows the existing
disconnect policy. The UI permits only one outstanding request and never creates
ships or grants equipment optimistically.

Snapshot validation checks settlement counts against snake progress, then
replays ship deployments and bonus choices through the controller's rules.
Grants have their own revision increment; the old colony-plus-port revision
formula is no longer used for complete snapshots. Reconstructed phase, active
player, revision, equipment, pool and public grant totals must agree with the
wire fields. History checks preserve accepted owners, ports, ship IDs/types/
positions, bonus choices and player order. Bounded later snapshots can recover
from missed intermediate updates; old revisions are ignored and equal valid
snapshots are idempotent. Heartbeats resend the latest state, with coalescing for
slow peers. Initial draft data still joins the atomic match-start commit, and
rapid restarts preserve a reset boundary before the next match.

When the draft completes, `closedStartingSite(node)` derives which unused
starting sites are unavailable. Nodes are not deleted, and no dummy colonies
are created. The final colony action enters **Starting Spaceport Selection**.
Each player, in the original randomized order (without reversal or another RNG
call), chooses an owned ordinary colony and confirms **Upgrade to Spaceport**.
The free upgrade changes only its type, retaining the node and owner. It consumes
no items/resources, cannot be repeated or changed, and adds no settlement. Even
Custom One Round is valid: it leaves zero colonies and one spaceport per player.

## Complete starting setup

`StartingColonyDraft` remains the sole setup controller and owns the one
`BoardState`. Its name is retained for existing callers; later action rules live
in `src/StartingSetupActions.cpp` to keep transport and SDL code out of the rules.
The phases are:

```text
StartingColonies -> StartingSpaceports -> StartingShips
    -> StartingMothershipUpgrades -> DealingStartingResources -> ReadyForFirstTurn
```

Each interactive phase after colonies uses the original randomized order,
without reshuffling or snake reversal. The host automatically deals resources
and grants fame after the last bonus choice. The final bonus and grants commit
together, with a separate revision for each; clients can therefore skip the
brief dealing phase. A default two-player Classic match reaches revision 13:
six colonies, two ports, two ships, two bonuses and one grant transaction.
`matchId()` identifies the match; setup revision identifies changes within it.

**Ships and launch geometry.** Your existing `ShipType` and `Ship` types are
extended with defaults and equality. Ships live in `BoardState`, keyed by a
host-allocated integer ID rather than position. Their owners are stable LAN
player IDs, and positions are `VertexCoord`. Read-only queries find an ID, find
occupancy at a node, and count ships by owner/type. Movement is not implemented;
changing a ship's eventual position need not change its ID.

`startingLaunchSites` finds the owning starting planetary sector by ordinary
adjacency and its two shared planet hexes. It excludes the edge back toward the
sector center; the remaining two ordinary neighbors are the outward sites.
It uses neither tags nor neighbor-array ordering, handles both orientations,
ignores wormholes, and excludes missing nodes and all sector centers. Normal
systems are tested for exactly two candidates. A sparse custom map can supply
fewer valid sites; none are fabricated. The placement planner checks structural
launch availability, port confirmation checks free launch feasibility, and ship
confirmation checks both occupancy and that other chosen ports retain distinct
free sites. An unusable choice produces a setup error without relocating any
accepted settlement.

During **Starting Ships**, select Colony Ship or Trade Ship, click a highlighted
launch node, then click **Deploy Ship**. Selection alone does nothing.
Colony ships use triangular markers; trade ships use filled diamonds. Both have
contrasting outlines and owner RGB, separate from square settlements and the
square-with-diamond spaceport marker. Pan, zoom, Fit Board, Leave Lobby and Quit
retain their existing controls.

**Shared bonus upgrades.** The controller owns a pool of two Boosters, one Cannon
and one Freight Pod for 2�4 players; for 5�6 it owns two of each. A free choice
adds one to configured equipment, consuming one pool piece. Caps are six Boosters,
six Cannons and five Freight Pods. The phase-aware panel displays the remaining
pool and the local player's equipment. Exhausted or capped choices are disabled.
**Skip Bonus** is enabled only when no remaining upgrade fits that player's caps;
the host validates the same condition. Unused pieces remain in the pool.

**Public and private player state.** `MatchPlayerState` contains only public
state: stable ID, equipment, bonus resolution, hand size and physical fame medal
count. Board-derived piece counts and scores are not independently mutable.
The controller's private hand map contains every hand on the host and only the
local player's hand on a client. The obsolete `Game::matchPlayers` inventory
copies are removed. `Player`/`GameRules::setupPlayer` still supply configured
initial equipment; the temporary initializer is not a second stored authority.
Configured resource amounts are frozen setup instructions and are materialized
once, together with the random cards, at the final grant.

`HostResourceReserve` exists only in the host's `LanLobby::Impl`. It constructs
and shuffles a finite deck with eight of each `ResourceCard` for 2�4 players or
twelve of each for 5�6. Exactly three cards per player are drawn without
replacement in the original order and added to configured resources. The
remaining 40-minus-dealt or 60-minus-dealt cards stay on the host. This reserve
is separate from the ordinary face-up supply; finite ordinary supply accounting is now implemented (see docs/turn-flow.md).

The reserve uses a persistent, separately seeded `mt19937`. Default initialization
uses fresh `std::random_device` entropy, independent of the displayed public
`STARFARERS_SEED`. For host-only debugging, set `STARFARERS_PRIVATE_SEED` to an
unsigned 32-bit integer before launching the host. Fix both seeds to reproduce
board/order and hands on the same standard-library implementation. The private
seed, shuffled reserve and draw results are never included in public snapshots
or ordinary logs. An invalid private-seed value blocks match start with a generic
format error; its contents are not printed. Do not share the private seed when
using it for a private game. This is gameplay privacy, not encrypted networking
or protection against an untrusted host or backup.

Each authenticated connection receives a `HAND` message for its own player ID
only, after the corresponding public `DRAFT`. The client checks match ID,
revision, recipient, expected size, per-type bounds, configured contributions
and exactly three extra cards. Conflicting duplicate hands are rejected. A ready
public snapshot is staged until its private hand validates; only then does
`colonyDraft()` expose `ReadyForFirstTurn`. Host-local UI reads its own hand
directly from authoritative state. Player views show only opponents' public counts. The backup holds their
exact cards separately in the private recovery checkpoint.

**Fame and completion.** Each player receives one fame medal piece for 2�4 players
or three for 5�6. Fame points are integer division by two; they are separate from
physical pieces and added once to settlement points. Completion validates the
expected colonies, exactly one spaceport and ship per player, unique valid ship
identities/launch nodes, resolved legal bonuses, bounded equipment and a single
starting grant. The ready screen shows the original first player, settlements,
ship type, equipment, own resource types/counts, public card counts, fame and VP.
A default two-player Classic setup has two colonies, one port, one ship, one
bonus, three cards, one medal and four VP per player. Turn gameplay now follows
setup, including dice, production and both pilots in five/six-player matches.
Supply trading, paid mothership upgrades and ship construction are available during Trade & Build.
Settlement construction, movement and victory evaluation remain out of scope.

A disconnect discards pending requests and partial client snapshots.
Only the current host accepts gameplay requests.

Files added for this milestone:

- `include/MatchPlayerState.hpp`: public player data and typed resource counts.
- `include/HostResourceReserve.hpp`, `src/HostResourceReserve.cpp`: private RNG/deck.
- `src/StartingSetupActions.cpp`: ship, bonus and resource/fame completion rules.
- `tests/StartingSetupTests.cpp`: complete setup and geometry/resource rule tests.

Existing `GameTypes`, `BoardState`, `StartingPlacement`, `StartingColonyDraft`,
`StartingColonyPanel`, `LanLobby`, and `Game` headers/implementations, CMake and
the starting-placement/draft, LAN protocol/lobby and SDL integration tests are
updated. The settings preview includes starting fame in its projected score.

Automated coverage includes Classic two/four/five/six players, Fill Evenly and
valid Custom Rounds (including one and four), both sector orientations, wormhole
exclusion, occupied launches, stable ship identity, base/extension pools,
additive equipment/resources, caps/skips, finite deck conservation, independent
private randomness, repeatable private seeds and fame scoring. Raw sockets test
malformed public/private snapshots, replay/phase/match rejection, recipient
validation, delayed private-hand readiness and recovery across skipped revisions.
The six-player LAN fixture completes personalized delivery and verifies that no
client has opponents' exact hands. Two actual Game objects run headless SDL
mouse/button events through Classic, Custom Four and Fill Evenly to ready,
checking synchronized board frames and preserving restart/leave controls.

Captured UI previews include `build/seeded-match.png`,
`build/seeded-match.png-ship-selection.png`, and
`build/seeded-match.png-bonus-selection.png`. These are automated dummy-window,
software-renderer tests, not manual F5/F7 or real multi-computer acceptance tests.
No VS Code shortcuts, board JSON/layout, sector catalog or BoardEditor features
are changed by this milestone.


## Multiplayer turns and production

See [turn-flow documentation](docs/turn-flow.md) for the controller, finite resource
accounting, seven procedure, Pilot 1/Pilot 2 sequence, CSF25 messages, controls,
tests, and the finite reserve shortage house rule.


## Supply trading and mothership purchases

During your Trade & Build opportunity, click your hand to choose cards
to give and receive, then **Trade with Supply**. Ore/Fuel/Carbon/Food exchange at 3:1;
Goods exchange at 2:1. Merchant abilities can reduce the displayed rate.
The received resource must be different and available in
the ordinary supply. **Build / Upgrade** sells Boosters for 2 Fuel (cap 6),
Cannons for 2 Carbon (cap 6), and Freight Pods for 2 Ore (cap 5). These purchases
add to existing equipment and do not consume the free starting-bonus pool.

Trade and buy repeatedly in any order, then choose **Finish Trade & Build**.
Both pilots can do this in their respective opportunities in 5-6 player matches.
The **Report** button preserves the roll report. Hover over a resource to check
the supply or over a player to inspect equipment.
Pending, unaffordable and capped actions are disabled. Accepted transactions show
brief feedback and update all peers through paired public/private snapshots.

All peers must use **CSF25**. See [turn-flow documentation](docs/turn-flow.md) for
transaction ownership, replay protection, revision counters, tests, and limits.

## Upgrading a colony

In **Trade & Build**, open **Build / Upgrade** and choose **Upgrade Spaceport**, select your colony, then choose
**Upgrade to Spaceport**. Pay 3 Carbon and 2 Food for one extra VP and
two outward launch sites. The starting Spaceport counts toward the limit of
three. You can use open launch sites immediately in **Build Ship**.

## Building Colony Ships and Trade Ships

Open **Build / Upgrade** and choose **Build Ship** during your Trade & Build opportunity, choose a type, select a
highlighted spaceport launch site and confirm. A Colony Ship costs 1 Ore, 1 Fuel,
1 Carbon and 1 Food; a Trade Ship costs 1 Ore, 1 Fuel and 2 Goods. Payments return
to ordinary supply. Construction uses the existing host-authoritative board and
renderer, with stable host-assigned IDs and atomic public/private synchronization.

The starting ship counts against three transport pieces. Colony cargo shares
nine colony pieces with settlements; Trade Ship cargo uses the seven station
pieces. Custom setups above normal stock remain valid but cannot buy more
colony cargo. Only open outward sites at owned spaceports are legal.

Each spaceport has two outward launch sites. Flight can free them for later
construction. Multiple purchases are supported whenever stock and sites permit.
A colony founded in Flight can be upgraded during a later Trade & Build opportunity.

See [ship construction documentation](docs/ship-construction.md) for the physical
piece model, rules, serializer/protocol changes, file list, tests and limitations.

## Spaceship Flight

The host shakes once when either pilot has ships. Resolve any encounter.
Select your ship, click a destination and review the numbered route. Choose
**Confirm Movement** or **Move & Dock**. After discovery choose again to
use remaining speed. Flight ends automatically when no move or founding choice remains. Choose **Finish Flight** to pass early when legal.

Movement is host-authoritative and synchronized using **CSF25**. Occupied nodes
can be passed through, but endpoints must satisfy occupancy and No Blockade
rules. Ships already on an opposing launch site when its Spaceport is built
must leave during their next eligible Flight if a legal stop is reachable.
See [Flight documentation](docs/flight.md) for controls, state design, RNG,
snapshot validation, protocol changes, file list and tests. Earlier milestone
sections mentioning CSF12 or unmoving ships are historical.
