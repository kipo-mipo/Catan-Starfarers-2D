# Android and iOS integration roadmap

## What runs today

Windows desktop uses C++20, CMake, SDL 3.5.0 and the shared game and LAN controllers. The desktop `--mobile-preview` flag selects the compact menu, LAN controls and match layout. See [milestone 4](ui-mobile-milestone-4.md) for gesture tests and [the iPhone development guide](ios-build.md) for the native prototype. The latest discovery and rendering changes still need Apple compilation and device tests. Android deployment is deferred.

## Build and resources

- Use separate CMake build trees. Cross builds exclude CTest executables and BoardEditor. Desktop developers can use `-DBUILD_BOARD_EDITOR=OFF -DBUILD_TESTING=OFF` independently. GameUI links MatchUI, GameLogic, BoardCore and LanLobby. MatchSetup and the rules still compile without SDL.
- **Android** needs the SDK, NDK CMake toolchain, JDK, Gradle project and SDLActivity Java glue matching the bundled SDL. Build the MyGame shared target with output name `main`, package both `libmain.so` and shared SDL3 for each ABI, and include the generated `android-assets` directory as a Gradle assets source root. It contains the relative `assets/boards` and `assets/sectors` paths used by SDL. Verify the C++ runtime choice, supported API levels, landscape orientation, insets and activity lifecycle on device. See [the bundled Android guide](../external/SDL/docs/README-android.md).
- **iOS** uses the `ios-device` and `ios-simulator` Xcode presets, static SDL, a landscape Info.plist and a flat app bundle. The client checks packaged boards and catalog at startup. Verify the SDL entry point, resource path, keyboard and safe areas in Xcode. See [the bundled iOS guide](../external/SDL/docs/README-ios.md).
- [GameAssets](../src/GameAssets.cpp) uses bounded SDL IO reads and the existing JSON parsers. Desktop uses the project asset folder when present, then checks beside the executable and its parents without changing process working directory. It enumerates custom boards on refresh. Mobile builds compile a CMake-generated list of packaged board names. Reconfigure and repackage after adding maps. The font atlas remains embedded. Only the host uses the catalog for setup. LanLobby receives a reader function and has no SDL dependency.
- Treat packaged assets as read-only. The optional preference directory helper uses SDL_GetPrefPath. Future imported boards or settings should use a separate writable path and the same validation. No save files, import system or storage permission are required by the current game.

## Input, display and lifecycle

SDL converts both window and normalized finger events into renderer coordinates. The safe rectangle is measured in window units, converted to output pixels and used to fit the canvas. Renderer scale and viewport offset apply in both directions. Test notches, rounded corners, navigation bars, resizing, rotation, density changes, physical tap accuracy and simultaneous fingers. Check the compact menu, profile and roster with six players. Final scores retain the fitted desktop composition. The host manages settings on either platform. Backgrounds cover the output and the board extends past the safe edges while the controls stay inside.

Name entry retains the 24-printable-ASCII wire limit and fallback name. SDL starts and stops text input on focus changes. The field is near the top and reports its window rectangle and caret offset to SDL on focus, edits and layout changes. Test keyboard insets, OS Back, Return, dismissal and interruption with real IMEs. Unicode support would require coordinated validation, text editing, font and protocol work.

SDL may deliver lifecycle notifications only to an event watcher. The watcher in Game sets atomic flags. The main thread cancels held input and pending gestures, discards queued pointer events across suspension, pauses rendering and lobby updates in the background, and resumes with a zero first delta. Normal frame time is bounded to 250 ms. Focus loss cancels input without suspending desktop networking. Renderer device reset rebuilds the atlas and sky. There are no persistent render targets. Unrecoverable device loss stops the loop. Termination is best effort because an OS can end the process before cleanup.

Treat LAN play as foreground-only. On resume, process the actual transport state. Existing heartbeat timeouts and peer departure rules still apply. A missing seat pauses the match. Use [seat recovery](turn-flow.md#connection-recovery) to resume against the current host after [automatic migration](turn-flow.md#automatic-host-migration). Do not replay missed ticks or assume a suspended socket can resume the match. Test short interruptions and forced termination on both sides. [Android Doze and App Standby](https://developer.android.com/training/monitoring-device-state/doze-standby) can defer networking. [Apple's background execution guidance](https://developer.apple.com/documentation/uikit/extending-your-app-s-background-execution-time) describes limited time before suspension.

## LAN permission and device checklist

Desktop discovery sends IPv4 UDP broadcast and loopback queries on port 45873. Offers advertise a TCP listener port. The host remains the sole authority. CSF25 includes authenticated seat recovery, recipient-specific hands and the public discovery view. Desktop explicit hosting responds to discovery without entering host election.

### Android

Declare `android.permission.INTERNET` for sockets. Include `ACCESS_NETWORK_STATE` if monitoring connection state. [Android networking setup](https://developer.android.com/develop/connectivity/network-ops/connecting) covers these install-time permissions. On Android 17 for target SDK 37 or higher, declare and request `android.permission.ACCESS_LOCAL_NETWORK` at runtime for this direct TCP and UDP flow. Android 16's opt-in test path uses `NEARBY_WIFI_DEVICES`. Verify against the selected target SDK using [Android local network permission guidance](https://developer.android.com/privacy-and-security/local-network-permission).

Test UDP reception on several Wi-Fi chipsets, routers and guest networks. Broadcast filtering and AP isolation can prevent discovery. The current protocol uses broadcast. If a future multicast implementation requires a [Wi-Fi multicast lock](https://developer.android.com/reference/android/net/wifi/WifiManager.MulticastLock), evaluate [CHANGE_WIFI_MULTICAST_STATE](https://developer.android.com/reference/android/Manifest.permission#CHANGE_WIFI_MULTICAST_STATE), scope the lock to active discovery and release it promptly. A lock cannot grant local network permission.

### iOS

iOS hosts and joins in the foreground. Bonjour and Windows DNS-SD share the declared service type. Windows also offers UDP discovery. Manual IPv4/TCP join is available on both platforms. After denial, enable Local Network in Settings and retry. Check [the device matrix](ios-build.md) and [Apple TN3179](https://developer.apple.com/documentation/technotes/tn3179-understanding-local-network-privacy).

### Acceptance on devices

Verify nonblocking connect, address sizes, partial sends, timeout behavior, `MSG_NOSIGNAL` or `SO_NOSIGPIPE` and network interface changes on each POSIX target. Test an IPv4-capable local network in both Windows and iPhone hosting directions and with two iPhones. Test denial, revoked permission, two and six players, disconnect, restart and loss of Wi-Fi. Compare public revisions and each recipient's private hand. Loopback success on Windows cannot establish these device results.
