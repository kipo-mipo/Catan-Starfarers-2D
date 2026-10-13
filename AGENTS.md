# Project Overview

I am building a 2D multiplayer board-game-style videogame in C++20. The game is based on/inspired by **Catan: Starfarers**, but I may modify or extend the rules significantly. Do not assume specific board-game rules that I have not explicitly implemented or described. If a rule is ambiguous, preserve the architecture and leave a clear TODO rather than inventing behavior.

This is primarily a learning project. I want the code to be understandable and reasonably clean rather than overly clever or enterprise-style.

## Core Technical Requirements

- Language: **C++20**
- Build system: **CMake**
- Graphics/platform library: **SDL3**
- IDE/editor: VS Code
- Current development platform: Windows 11 using MSVC
- Eventually target:
  - Windows/PC
  - Android
  - iOS
- Do not use a full game engine.
- External libraries are acceptable for focused tasks such as image loading, audio, etc.
- Keep game logic as platform-independent as reasonably possible.
- Avoid coupling core game logic directly to SDL unless the code genuinely concerns rendering, input, audio, or platform behavior.

## Board Editor Architecture

The project includes a reusable hexagonal board editing system.

- Support hex faces, vertices, and edges as distinct entities.
- Use axial coordinates for hexes.
- Use stable integer coordinates for vertices.
- Automatically derive node and edge adjacency.
- Separate board definitions from runtime game state.
- Store boards in versioned JSON files.
- Keep board topology independent of SDL3.
- Build the editor as a separate executable.
- Preserve compatibility with the existing game.
- See tools/BoardEditor/AGENTS.md for editor-specific conventions.

## Game Style

The game is primarily a 2D digital board game.

It will eventually contain:

- players
- board spaces / locations
- game pieces
- items/resources
- dice/random events
- turn-based rules
- configurable game rules
- victory conditions
- animated sprites
- player-selected colors
- LAN multiplayer

The game will be played privately with friends and is not intended to be commercial.

## Multiplayer Architecture

Networking will eventually be **LAN-only**.

I want a host-authoritative architecture:

```text
Host
├── local client
├── authoritative GameState
├── GameRules
├── random number generator
└── networking server

Other players
└── clients connected to the host over LAN
```

This is not true equal-authority peer-to-peer. One player acts as the host/server while also playing.

Requirements:

- no matchmaking
- no cloud backend
- no accounts
- no NAT traversal requirement
- no anti-cheat requirement
- no dedicated internet server
- avoid high-level multiplayer/game-networking libraries
- networking can eventually use lower-level TCP/UDP/socket APIs
- do not implement networking prematurely unless specifically requested

Clients should generally send **intent**, such as:

```text
"I want to roll."
"I want to use this item."
"I want to move here."
```

The host decides whether the action is legal, modifies the authoritative game state, and synchronizes the result.

## Architectural Principles

Use these responsibilities as a guideline.

### `Player`

`Player` represents the current state of one player.

Examples of data it may own:

- player ID
- name
- chosen RGB color
- current position
- inventory/resources
- owned pieces
- score/victory points
- other player-specific runtime state

`Player` should expose meaningful operations for modifying its state.

Example:

```cpp
player.addPiece(...);
player.removePiece(...);
player.addResource(...);
player.moveTo(...);
```

Avoid blindly exposing all member variables publicly.

Most state should be private.

The `Player` class should **not know the rules of the game**.

For example, `Player` should know how to add a booster, but it should not decide whether the rules allow a booster to be awarded.

### `GameSettings`

`GameSettings` contains host-configurable rules for a particular match.

Example:

```cpp
struct GameSettings
{
    int victoryPointsToWin = 10;
    int startingBoosters = 1;
    int startingResources = 0;
};
```

The values in this struct are the standard/default rules.

The host's game-setup screen will eventually modify these before the match begins.

Do not make `Player` depend directly on `GameSettings`.

### `GameRules`

`GameRules` interprets the current rules.

It determines things like:

- whether an action is legal
- what happens after a player performs an action
- how starting items are assigned
- how dice results affect the game
- whether a player has won
- turn restrictions
- piece placement restrictions

General rule:

> GameRules makes decisions. Game objects own and modify their own state.

Example:

```cpp
if (GameRules::canGivePiece(...))
{
    player.addPiece(...);
}
```

### `GameState`

I expect to eventually need a central authoritative `GameState`.

It may contain things such as:

```text
players
board
current player
turn number
game phase
world/game pieces
match state
```

The host owns the authoritative version.

Clients eventually receive synchronized representations of it.

### Shared Types

Small concepts used throughout the game should live in shared headers rather than belonging to one unrelated class.

For example `GameTypes.hpp` may contain:

```cpp
struct Vec2
{
    float x;
    float y;
};

struct Color
{
    std::uint8_t r;
    std::uint8_t g;
    std::uint8_t b;
};

enum class PieceType
{
    ...
};

using PlayerId = std::uint32_t;
```

Use strongly typed enums such as `enum class` instead of strings for fixed game concepts.

For example prefer:

```cpp
PieceType::Booster
```

over:

```cpp
"booster"
```

## Random Numbers

Random gameplay results must eventually be generated authoritatively by the host.

Use a persistent RNG such as:

```cpp
std::mt19937
```

Seed it once when the host creates the match.

Do not reseed the RNG every time a random number is needed.

Clients should normally receive the resulting value rather than independently determining authoritative random outcomes.

For debugging, it should be possible to use a fixed seed so a sequence can be reproduced.

## Graphics

Use SDL3's built-in 2D rendering pipeline unless there is a concrete reason not to.

The game should eventually support:

- PNG textures
- sprites
- sprite sheets
- frame-based animation
- transparency
- scaling
- rotation where useful

I intend to use animated sprites even though much of the board game is visually static.

Do not build a massive graphics abstraction prematurely.

Prefer progressing from:

```text
load texture
→ render texture
→ render sprite-sheet frame
→ animate using delta time
→ generalize into AnimatedSprite
```

## Player Colors

Players can choose arbitrary RGB colors rather than choosing only predefined colors.

Store color logically as:

```cpp
struct Color
{
    std::uint8_t r;
    std::uint8_t g;
    std::uint8_t b;
};
```

Player sprites/game pieces should use neutral or grayscale sprite artwork.

Use SDL texture color modulation to tint the shared texture at render time rather than loading separate textures for every possible color.

Multiple players should be able to share the same underlying texture.

If part of a sprite must remain its original color, the artwork may eventually use a separate tintable layer/mask plus an untinted detail layer.

## Animation

Animation should be based on elapsed time, not render-frame count.

An eventual `AnimatedSprite` abstraction might contain:

```text
texture reference
frame width/height
animation definition
current frame
animation timer
```

Animations may define:

```text
start frame
frame count
frame duration
looping
```

Animation updates should use `deltaTime`.

Do not make each animated object load its own duplicate texture. Eventually use shared texture/resource ownership.

## Game Loop

The general structure is:

```text
process events/input
→ calculate/update game state
→ render
→ present
```

Movement and animation should use delta time.

Avoid behavior whose speed depends on FPS.

## Automatic LAN Hosting and Pre-Game Lobby

The game should launch directly into LAN session discovery, without a traditional main menu.

### Automatic Hosting

- On startup, each instance searches for an existing compatible LAN host.
- If a host exists, automatically connect and join its lobby.
- If no host is discovered, the instance may become a host candidate.
- Implement deterministic tie-breaking for simultaneous host candidates to minimize split lobbies.
- The goal is for the first game instance to generally become host, although actual discovery and election determine the outcome.
- Use low-level networking APIs rather than a high-level multiplayer framework.
- Initially support one active game session per LAN.

### Pre-Game Lobby

All players enter a shared lobby before the match starts.

The host may configure:
- Victory points required to win
- Starting items/resources
- Optional and modified game rules
- Other match-level settings

Each player may configure:
- Display name
- Custom RGB piece color
- Personal preferences
- Ready/not-ready status

Match settings and player identity information are synchronized to all clients. Device-specific settings remain local.

### Architecture

Create a `LobbyState` that is separate from `GameState`, and a `LobbyPlayer` representation separate from the runtime `Player` class.

The host owns and authoritatively updates `LobbyState`. Clients request changes to the portions they are allowed to control.

The host can start a match once the desired players are connected and ready. At game start, generate `GameState` and runtime `Player` objects using the finalized lobby state and `GameSettings`.

Do not implement host migration, matchmaking, internet networking, or cloud services in the initial version.

### Implementation Order

First implement the lobby locally using mock players and no networking. Next implement host discovery and connections. Then synchronize lobby state, and finally connect the lobby's Start Game action to actual match initialization.

Keep the system easy to debug and avoid adding complex networking abstractions before they are needed.

## Project/File Organization

Current/future structure should stay approximately:

```text
project/
├── CMakeLists.txt
├── .vscode/
├── assets/
├── external/
│   └── SDL/
├── include/
│   ├── GameTypes.hpp
│   ├── GameSettings.hpp
│   ├── GameRules.hpp
│   ├── GameState.hpp
│   ├── Player.hpp
│   └── ...
└── src/
    ├── main.cpp
    ├── GameRules.cpp
    ├── GameState.cpp
    ├── Player.cpp
    └── ...
```

Not every file needs to exist immediately.

Prefer adding files when there is a clear responsibility for them.

Do not create dozens of tiny abstraction classes just for theoretical future needs.

## C++ Style

I am learning C++, so prioritize readable modern C++.

Use:

- C++20
- RAII where appropriate
- `std::vector`
- `std::array`
- `std::unique_ptr` when ownership requires pointers
- `enum class`
- references where copying is unnecessary
- `const` where appropriate
- constructor initializer lists
- fixed-width integer types when useful, e.g. `std::uint8_t`

Avoid:

- unnecessary raw ownership
- global mutable state where practical
- giant monolithic `main.cpp`
- gratuitous template metaprogramming
- overly abstract architecture
- singletons unless there is an unusually strong reason
- public mutable fields on major gameplay classes

Small data-only structs such as `Vec2`, `Color`, or input/config structs can have public fields.

## Spawn/Setup Data

For things that exist as setup instructions rather than live game objects, prefer lightweight configuration data.

For example:

```cpp
struct SpawnEntry
{
    PieceType type;
    int amount;
};

std::vector<SpawnEntry> spawnPool;
```

Do not create polymorphic class hierarchies unless the behavior actually requires them.

## Current Development Philosophy

Build this incrementally.

Do not attempt to implement the entire game at once.

A good progression is:

1. SDL/CMake foundation
2. basic rendering
3. input
4. delta time
5. game-state classes
6. lobby/game settings
7. texture loading
8. sprites
9. animation
10. board/gameplay rules
11. local authoritative game simulation
12. LAN networking
13. Android port
14. iOS port

Desktop should remain the primary development target until the core game is functional.

## When Modifying the Repository

Before making substantial changes:

1. inspect the existing code
2. preserve existing working behavior unless the change requires otherwise
3. follow the architectural principles above
4. avoid implementing unrelated future systems
5. explain any important architectural choice
6. update `CMakeLists.txt` when new `.cpp` files are added
7. keep headers and implementations separated when appropriate
8. compile/test the project after meaningful changes when possible

If my request conflicts with this document, my latest explicit request takes priority.

If a game rule is unspecified, do not invent the Catan: Starfarers rule from memory. Ask me for the rule or leave a clearly identified place for it to be implemented.