# Run Starfarers 2D on an iPhone

An iPhone can search for, host or join a foreground LAN game. Windows and iOS use the same host-authoritative CSF25 session, board snapshots and private hands. This milestone still needs a fresh Xcode build and physical-device checks.

## 1. Prepare the Mac and sources

Install full Xcode from the Mac App Store. Open it once, accept its license and install iOS platform support and an iPhone simulator runtime. Use an Xcode version that supports the phone's iOS version. Install [CMake](https://cmake.org/download/) 3.28 or newer, or run `brew install cmake` if Homebrew is installed. From Terminal, check the selected tools.

```sh
sudo xcode-select --switch /Applications/Xcode.app/Contents/Developer
xcodebuild -version
xcrun --sdk iphoneos --show-sdk-version
xcrun --sdk iphonesimulator --show-sdk-version
cmake --version
```

If using the supplied `Starfarers-iOS-source.zip`, unzip it, enter the folder containing `CMakePresets.json` and skip to step 2. The snapshot includes SDL and has no Git history. Otherwise, once these changes are on GitHub, clone the revision that contains them.

```sh
git clone --recurse-submodules https://github.com/kipo-mipo/Catan-Starfarers-2D.git
cd Catan-Starfarers-2D
git submodule update --init --recursive
```

The original checkout at `06c43a4` has SDL in a separate repository. The other game dependencies are tracked. For a fresh clone or snapshot without SDL, fetch the exact SDL 3.5.0 development revision used on Windows.

```sh
if [ ! -e external/SDL ]; then
    git clone https://github.com/libsdl-org/SDL.git external/SDL
    git -C external/SDL checkout --detach 6dc2b2c866ee926bed6cfda891dcdee62dd81bc4
fi
git -C external/SDL rev-parse HEAD
test -f external/SDL/CMakeLists.txt && test -f ios/Info.plist.in
```

If SDL already exists, check the revision and preserve local changes before switching it. Use a clean separate checkout for a reproducible test.

## 2. Generate the device project

Replace the example identifier with a unique reverse-domain identifier for your account. Reuse it on subsequent builds. The presets use separate build directories under `build/`.

```sh
export BUNDLE_ID=org.example.replaceThisWithYourName.Starfarers2D
cmake --preset ios-device -DSTARFARERS_BUNDLE_ID="$BUNDLE_ID"
open build/ios-device/MyGame.xcodeproj
```

The `MyGame` scheme builds a landscape iPhone application for arm64 with a default deployment target of iOS 16.0. Pass `-DCMAKE_OSX_DEPLOYMENT_TARGET=17.0` if your SDK requires a higher minimum and your phone supports it. CMake builds SDL statically with its Apple framework dependencies. The [SDL iOS guide](../external/SDL/docs/README-ios.md) describes the header-only entry point already included by `src/main.cpp`. There is no second main function, Swift target, separate SDL framework installation, BoardEditor or desktop test suite in the app.

## 3. Sign, install and launch

1. In Xcode settings, add your Apple Account under Accounts. A free Personal Team can install a development build on your own phone.
2. Select the **MyGame** project, then the **MyGame** app target. In **Signing & Capabilities**, keep **Automatically manage signing** checked, choose your team and confirm the unique bundle identifier. To keep the team through regeneration, add `-DSTARFARERS_TEAM=YOUR_TEAM_ID` to the CMake command locally. Keep credentials, profiles and keys out of Git.
3. Connect the unlocked phone by cable, trust the Mac and let Xcode pair and prepare it. Select that phone as the run destination. Enable **Settings → Privacy & Security → Developer Mode** on the phone, restart and confirm. Pairing can be required before the switch appears. See [Apple's Developer Mode guide](https://developer.apple.com/documentation/xcode/enabling-developer-mode-on-a-device).
4. Choose **Product → Run** (Command-R) for MyGame. Allow Xcode to register the device and provision the build. If iOS requests trust for the developer, review the matching account in **Settings → General → VPN & Device Management**. Run again. Look for the menu and the Xcode console message confirming board and catalog loading. Later you can launch **Starfarers 2D** from the Home Screen.
5. [Personal Team limits](https://developer.apple.com/help/account/basics/about-your-developer-account) include seven-day provisioning, up to ten App IDs and three devices, and up to three installed development apps per device. Rebuild and install again after expiry. This build uses a declared Bonjour service and unicast TCP. Leave the multicast entitlement off.

For a compile-only device check without provisioning, run the following. This build cannot be installed unsigned.

```sh
cmake --build build/ios-device --config Debug --target MyGame -- CODE_SIGNING_ALLOWED=NO
```

## 4. Check the simulator and resources

```sh
cmake --preset ios-simulator -DSTARFARERS_BUNDLE_ID="$BUNDLE_ID"
cmake --build build/ios-simulator --config Debug --target MyGame -- CODE_SIGNING_ALLOWED=NO
APP="$(find build/ios-simulator -type d -name MyGame.app -print -quit)"
plutil -lint "$APP/Info.plist"
plutil -p "$APP/Info.plist"
test -f "$APP/Assets.car"
for f in assets/boards/*.json assets/sectors/starfarers_sector_catalog.json assets/fonts/OFL.txt external/SDL/LICENSE.txt external/json/LICENSE.MIT; do
    cmp "$f" "$APP/$f" || exit 1
done
open build/ios-simulator/MyGame.xcodeproj
```

Select a compatible iPhone simulator and run MyGame. The simulator preset uses the default Xcode architecture. On Apple silicon you can explicitly add `-DCMAKE_OSX_ARCHITECTURES=arm64` to that preset command. Check both landscape rotations, the safe edges, menu, profile and keyboard. Use a physical iPhone to verify network privacy and real multitouch.

[CMake's iOS bundle layout](https://cmake.org/cmake/help/latest/prop_sf/MACOSX_PACKAGE_LOCATION.html) strips the leading `Resources/` component. SDL's `SDL_GetBasePath()` supplies the bundle resource directory. At launch the iPhone parses every board in the generated manifest and the catalog through read-only SDL streams. The Barlow atlas is embedded in the executable and the game draws its remaining artwork procedurally. The app icon is compiled from `ios/Assets.xcassets`. The host sends the actual selected board. The client never needs the host's filesystem. Desktop custom board discovery is unchanged.

## 5. Find, host or join a lobby

1. Put devices on the same trusted LAN. On Windows 11 build the same revision with `cmake -S . -B build` and `cmake --build build --config Release --target MyGame --parallel 6`. Launch `build\Release\MyGame.exe`. Allow the game through the private network firewall.
2. Select **Play LAN Multiplayer** on each device. Allow Local Network access when prompted. The game looks for an open lobby and otherwise elects a host after about three seconds. **Host LAN Game** explicitly creates a separate lobby. Use that option on just one device when testing a specific hosting direction.
3. Confirm the same roster on all devices. The host selects the board and settings and starts the match. An iPhone host keeps the display awake. Leave the app onscreen and unlocked. Backgrounding interrupts TCP connections. A synchronized backup takes over a live match after the host lease expires. A returning iPhone uses its ticket to rejoin as a player. A system permission alert can pause updates without ending the lobby.
4. For a manual connection, read the host’s IPv4 address and current TCP port. Wi-Fi and Ethernet addresses are preferred. **Next IP** cycles through alternatives, including virtual adapters. **Copy Address** copies the pair. Select **Join by IP**, type each field separately and tap **Connect**. **Retry** keeps the values and **Back** cancels. For two Windows instances only, try `127.0.0.1` and the host port with `--mobile-preview`.

### Discovery and recovery

The iPhone uses Bonjour and Windows uses the native DNS-SD API. The shared service is `_starfarers._tcp` in the local domain. Instance labels carry the CSF25 version, role and session ID. Discovery only locates a TCP listener. Populated or explicit lobbies take priority over empty automatic hosts, then candidates. A lower session ID breaks ties. Only empty automatic hosts can yield to another lobby. Full lobbies withdraw their listing. Started matches advertise only a recovery role ignored by new players. Windows also retains UDP 45873 discovery. No iOS app broadcast socket is required.

If search finds no peers, check the lobby warning and console for Bonjour or DNS-SD errors. Check **Settings → Privacy & Security → Local Network → Starfarers 2D**, then leave the lobby and search again. Check Wi-Fi client isolation, VPN routes, firewalls and whether mDNS (UDP 5353) crosses the network. If devices cannot hear each other they may each start a lobby. Keep one host, leave the other lobby and join by IP. A successful IP join isolates a discovery problem. A failed connection can also mean a stale port, missing permission, a full lobby or a protocol mismatch. No port forwarding is needed.

### If the iPhone does not show a Local Network alert

Run on the phone from Xcode. Filter the console for `[LAN]`. At startup the game checks the main bundle for both privacy entries. For an independent check, use **Products → MyGame.app → Show in Finder** and substitute the path to that device build below.

```sh
plutil -extract NSLocalNetworkUsageDescription raw -o - "/path/to/MyGame.app/Info.plist"
plutil -extract NSBonjourServices json -o - "/path/to/MyGame.app/Info.plist"
```

Expect nonempty explanatory text and an array containing only `_starfarers._tcp`. If missing, regenerate with the device preset and check that the target uses the project's plist template. Run the rebuilt app. The privacy key supplies explanatory text. An eligible network operation triggers the alert.

1. On Windows run `ipconfig`. Match **Next IP** to the physical Wi-Fi or Ethernet adapter on the phone's network. Avoid loopback, virtual switches and VPN addresses. A routed destination may never trigger local privacy. Compare the phone's Wi-Fi address and subnet mask with the chosen destination.
2. Tap **Connect** in the foreground. Look for the tap, validated destination, iOS UDP probe and TCP connect result in that order. Validation failures stop before any socket opens. The probe only connects a UDP socket to the entered address, sends no data and requires no UDP listener. Its selected source can help identify the route. Neither success nor failure is a permission verdict.
3. A pending TCP connect is normal. The client polls without blocking for up to 15 seconds. For an initial access or route error it schedules one fresh TCP attempt after 1.5 seconds of wall time, processed when foreground updates resume. If it still fails, check Settings, confirm the current host port and tap **Retry**. **Back** cancels the attempt. A prior decision can prevent another alert. See [Apple TN3179](https://developer.apple.com/documentation/technotes/tn3179-understanding-local-network-privacy).
4. **TCP connected** means the socket reached a listener. If the next step fails, check the host's CSF25 version, lobby capacity and whether a match already started. The first snapshot has a five-second idle limit within the original 15-second connection deadline. Capture the stage, numeric error, iOS version and host logs for diagnosis. Redact network addresses before sharing logs publicly.

## 6. Update and retest

In a Git clone, pull the game changes and regenerate the project. For a source snapshot, extract the newer snapshot into a fresh directory and repeat setup instead. Check for a changed SDL pin. Rerun CMake after changing maps, presets, bundle settings or dependencies.

```sh
git pull --ff-only
git submodule update --init --recursive
cmake --preset ios-device -DSTARFARERS_BUNDLE_ID="$BUNDLE_ID"
open build/ios-device/MyGame.xcodeproj
```

Select the same team and phone, then Command-R. Xcode project edits may be replaced during regeneration. On Windows, `cmake --build build --config Release --parallel 6` followed by `ctest --test-dir build -C Release --output-on-failure -j 3` runs the desktop suite. `DirectLAN` exercises a loopback join through the compact UI followed by a seeded match. `BundleAssetsTests` simulates the resource root on desktop. Neither verifies an Apple build.

## Physical-device acceptance record

Record the phone model, iOS and Xcode versions, game and SDL revisions, Windows version, network type, date and tester. For each issue, include the step, expected and actual behavior, orientation, match phase and relevant Xcode console and host logs. Redact account and signing details. Leave checks open until performed on the phone.

- [ ] Install and cold-launch. Check icon, menu, font, animations and console resource path.
- [ ] Rotate both ways in menu, lobby and match. Check that stars reach every edge and the board extends to the sides. Check safe controls beside the camera and home indicator, six-player HUD, tap positions and pinch anchors after rotating.
- [ ] Inspect Ice Planet and Pirate Base at high zoom. Verify no resource rim before liberation or after a failed attempt. Verify resource artwork and production disc after successful liberation.
- [ ] Edit name and color, dismiss the keyboard and verify both on the host.
- [ ] Verify first-use prompt, denial, Settings recovery and retry. Test a wrong port and Back. No second lobby should appear.
- [ ] Test automatic discovery with Windows hosting an iPhone, iPhone hosting Windows and iPhone hosting another iPhone. Verify rosters, board, settings, start and private hands. Leave and rejoin a lobby.
- [ ] Start simultaneous searches with no host. Confirm one lobby and one host. Test late joins, full and started lobbies, and manual IP fallback on a network blocking discovery.
- [ ] Keep an iPhone host idle beyond Auto-Lock in the lobby and match. With a synchronized desktop backup, background the host during a mandatory choice. Verify that only the backup takes over, the former host's seat pauses play and the choice is preserved. Foreground the phone, verify the same seat and private hand, and check that normal Auto-Lock returns.
- [ ] Repeat after force-quitting the iPhone host and after disabling its Wi-Fi. Use **Rejoin Last Lobby** after relaunch. Check a second migration and a backgrounded backup. Compare confirmed revisions, hands, scores and pending decisions.
- [ ] Tap colony and ship sites, confirm the chosen type, drag and pinch near confirmations without submitting. Inspect a planet and player.
- [ ] Check planet motion, pan, pinch, Fit Board, automatic rolls, shakes and Flight completion.
- [ ] Add and subtract cards, trade with supply and broadcast trades in both directions. Compare the correct private hands and counts after each action.
- [ ] Scroll popups, pick an encounter ship, resolve decisions, move, found a colony, build a Trade Station and inspect the board during Friendship Card selection.
- [ ] Finish a complete match, compare final scores and leave.
- [ ] During a separate session, interrupt a pending tap with screen lock, an incoming call and backgrounding. Check resume, keyboard dismissal, rendering and no delayed action. Drop Wi-Fi and test a long suspension. Verify the pause, the offline name and **Wait for Player**. Foreground the client and compare hands, pieces and current revision. Repeat with **Skip Player's Turn** and verify completed actions stay committed.
- [ ] Force-close only the client and relaunch. Use **Rejoin Last Lobby** and verify Keychain recovery. Repeat during placement, a seven, an open trade, Flight and a mandatory choice. Confirm that terminating the host cannot create a replacement host.
