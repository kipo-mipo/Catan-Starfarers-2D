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

`LanLobby` owns the accepted definition without SDL or filesystem dependencies.
`BoardSelectionPanel` handles local browsing and errors. The `CSF4` protocol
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
- Green `SP`, gold `*`, and blue `**` markers identify sector types. Each sector
  shades all three hexes adjacent to its saved vertex, using topology lookups.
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

Only the host sees the settings panel in the lobby. Click or drag a slider to
change its value in steps of 1. Recommended ranges are guidance; amber values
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
the host's choices for the next start. The wire version is now `CSF4`; all players
must use the updated executable.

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

