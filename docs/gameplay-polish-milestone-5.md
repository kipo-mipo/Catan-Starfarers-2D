# Gameplay polish and resource accounting

This milestone builds on `15c0581f1cc3eebb924fe41de9da1dadde7e3895`. The wire format remains **CSF23**. No new request, receipt, gameplay RNG call or serialized presentation state is required.

## What happened on a seven

The reported case of a current hand disagreeing with a **net loss at the same revision** did not reproduce. The tests did reproduce a private history omission. With three players, public seed 84 and private seed 46, the victim had five Fuel, lost one and drew one Fuel. The host, client and SDL card all showed five. Before this change, the history assertion failed because the observer dropped all-zero differences. That could leave an older discard at the top of the list. We cannot establish whether that explains the original play sessions.

History now includes an exactly replaced theft. For consecutive observations from the pending steal to that turn's production completion, the observer subtracts the recipient's private reserve receipt from the hand difference. It checks the public draw count, the direction of transfer and that exactly one resource changed by one card. A victim must have held that resource. Only the local player sees these details. Icons show the net change and an exact replacement reads **Net 0**. The pilot's receipt also separates the stolen card from their own awards. Skipped revisions retain combined changes. A later purchase cannot reuse a receipt to infer another theft.

### Trace through the match

1. [StartingSetupActions](../src/StartingSetupActions.cpp) stages configured resources and three private cards in draft order. It validates the initial hand against the public count. The owner sees a pending hand until the matching ready snapshot commits.
2. [MatchTurnController](../src/MatchTurnController.cpp) resolves required discards first. [HostResourceReserve](../src/HostResourceReserve.cpp) samples a card from the victim's actual hand with the persistent private RNG. Fuel is index 1 throughout the hand, receipt, artwork and HUD. The controller subtracts and adds the same card on staged copies. This transfer consumes no supply or reserve cards.
3. The existing [production rules](turn-flow.md#seven) then distribute opponent awards and pilot entitlements. The controller records the actual private draws, recomputes public hand sizes and commits once. In the two-player loss fixture the victim goes from five Fuel to four, draws Food, and ends with four Fuel and seven total cards. In the replacement fixture the same transfer and a Fuel draw leave five Fuel and seven total cards.
4. [LanLobby](../src/LanLobby.cpp) sends DRAFT, VIEW, TURN and an authenticated recipient's HAND. HAND includes the match, revision, recipient, total, five counts, private draw and processed action ID. The client validates the staged state, receipt size and lifetime, physical bounds and hand total before publication. Only a matching acknowledgment at a newer revision clears a pending action. The host reads its own committed draft directly.
5. [GameHUD](../src/GameHUD.cpp) draws each quantity directly from the local player's current committed hand. Its cached hand tracks changes for animation. [MatchStateObserver](../src/MatchStateObserver.cpp) compares committed hands for the same match and recipient and ignores duplicate or older revisions. Public activity and production reports contain no added private resource identities.

### Seeded fixtures

The Classic loopback cases force the very first roll to seven. They choose legal discards that leave the target with the listed Fuel. The test searches deterministically because library shuffle implementations can differ. The following seeds were observed on MSVC Debug. Private seeds and hands here describe synthetic test matches only.

| Suite | Public seed | Private seed | Victim | Fuel before | Fuel after |
| --- | ---: | ---: | --- | ---: | ---: |
| StealLAN2, remote pilot | 84 | 119 | Host | 5 | 4 |
| StealLAN2, host pilot | 54 | 493 | Remote | 5 | 5 |
| StealLAN3 | 84 | 46 | Remote | 5 | 5 |
| StealLAN4 | 54 | 10 | Remote | 1 | 0 |
| StealLAN5 | 54 | 7 | Remote | 1 | 1 |
| StealLAN6 | 54 | 3 | Remote | 1 | 0 |

The LAN checks compare all committed hands, recipient replicas, public totals, HUD revisions, private receipts and net history. The pilot and victim's rendered strips are compared pixel by pixel with reference cards drawn using the expected counts. MatchTurnTests predicts the private draw on a copy, checks the exact remaining deck and verifies conservation of each resource across hands, reserve and supply. LanMatchProtocolTests also delays HAND after a first seven without discards, then delivers a duplicate complete snapshot.

## Board controls

- [BoardPresentation](../include/BoardRenderer.hpp) uses the planet clock for a cosine pulse between 85% and 125% over 1.6 seconds. Green circles identify legal starting placements, affordable construction, movement destinations and encounter ships. Gold selections stay still. Docking retains its distinctive gold square. The picker continues to use the original projected coordinates and independent hit radius.
- For any mandatory [Friendship Card](friendship-cards.md) choice, select **View Board**. Pan, zoom, fit, inspect pieces and planets, or review the hand and roster. Local settlement outlines use the owner's color. Gold planetary outlines identify adjacent revealed producers. **Production** uses the existing production calculator on the public view for each possible next roll. It includes dual numbers, liberated planets and held Green Folk bonuses before supply limits. Inactive ice and pirate planets contribute nothing. Merchant exchanges do not increase production.
- **Return to Card Selection** restores the tentative physical card. The panel rechecks availability, clears the choice on entitlement changes and resets with the match. The host still requires the claim. Viewing the board and the overview are local operations.
- For a starting ship, or after **Build / Upgrade** → **Build Ship**, select a green launch site. Choose **Colony Ship** or **Trade Ship** at the site to submit that type immediately. The starting buttons show remaining cargo pieces. Paid buttons show the icons and quantities from `shipConstructionCost()`. An unavailable option cannot submit. Selecting the node costs nothing.
- [BoardActions](../src/BoardActions.cpp) keeps stable typed controls for the same coordinate, mode and revision. The group follows the camera, moves below a site near the top edge and disappears off-screen or during a request. The single confirmations for other actions remain. Both mouse and touch require a matching press and release. A drag, pinch, resize or revision change cancels stale input. The compact layout keeps **View Board** in the header and places confirmation next to the card instructions.

## Verification

Run from the repository root with a configured MSVC build.

```powershell
cmake --build build --config Debug -- /m:1 /nr:false
ctest --test-dir build -C Debug -j5 --output-on-failure
git diff --check
```

GameBoardIntegrationTests covers desktop placements, mismatched presses, camera changes, exact payment and subsequent Flight. FullMatchLAN2 and FullMatchLAN6 exercise touch construction and pinch cancellation over live actions. The two-player fixture initializes the same 900 by 480 mode as `build/Debug/MyGame.exe --mobile-preview` for starting deployment. TradeStationIntegrationTests checks desktop and touch inspection, claim restoration, stale cards and synchronized ownership. MatchUITests checks projected action bounds, pulse timing and rendered marker centers.

The complete MSVC Debug build succeeded. CTest passed **41 of 41** in 89.81 seconds with five workers. The desktop executable also started with `--mobile-preview` under SDL dummy video. The interactive checks used the integration fixtures. `git diff --check` passed. The build and test logs are `build/m5-final.log` and `build/m5-final-tests.log`.

### Files changed

| Area | Files |
| --- | --- |
| Registration | `CMakeLists.txt` adds `src/BoardActions.cpp` to GameUI |
| Private receipts and rendering | `src/MatchStateObserver.cpp`, `include/GameHUD.hpp`, `src/GameHUD.cpp` |
| Board and match presentation | `include/BoardRenderer.hpp`, `src/BoardRenderer.cpp`, `include/Game.hpp`, `src/Game.cpp`, `src/BoardActions.cpp`, `include/MatchLayout.hpp` |
| Placement and decisions | `include/LocalActionContext.hpp`, `src/LocalActionContext.cpp`, `include/StartingColonyPanel.hpp`, `src/StartingColonyPanel.cpp`, `include/TurnPanel.hpp`, `src/TurnPanel.cpp`, `src/FlightPanel.cpp`, `src/EncounterPanel.cpp`, `src/FriendshipPanel.cpp` |
| Regression tests | `tests/FullMatchIntegrationTests.cpp`, `tests/GameBoardIntegrationTests.cpp`, `tests/LanMatchProtocolTests.cpp`, `tests/MatchTurnTests.cpp`, `tests/MatchUITests.cpp`, `tests/TradeStationIntegrationTests.cpp` |

### SDL captures

The fixtures regenerate these PNGs in the local `build/` directory.

| View | File names |
| --- | --- |
| Host victim, five to four | `fuel-2-before.png`, `fuel-2-after.png`, `fuel-2-history.png` |
| Remote victim, five to five | `fuel-2-host-before.png`, `fuel-2-host-after.png`, `fuel-2-host-history.png` |
| Last Fuel stolen | `fuel-6-before.png`, `fuel-6-after.png`, `fuel-6-history.png` |
| Pulse extremes | `seeded-match.png-markers-min.png`, `seeded-match.png-markers-max.png` |
| Friendship decision, inspection and overview | `trade-stations-friendship.png`, `trade-stations-inspection.png`, `trade-stations-production.png` |
| Compact decision, inspection and overview | `trade-stations-mobile-friendship.png`, `trade-stations-mobile-inspection.png`, `trade-stations-mobile-production.png` |
| Starting and paid actions | `seeded-match.png-ship-selection.png`, `seeded-match.png-ships.png` |
| Compact launch, build and one affordable type | `mobile-2-launch.png`, `mobile-2-build.png`, `mobile-2-one-ship.png` |

Verification uses Windows, SDL software rendering, simulated fingers and loopback sockets. Physical touchscreen ergonomics, separate LAN machines and mixed builds remain unverified. The production overview describes possible claims on the current revealed board. It cannot predict future discoveries, rolls or supply shortages.
