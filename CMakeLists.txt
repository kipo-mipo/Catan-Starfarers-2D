cmake_minimum_required(VERSION 3.20)

project(MyGame
    VERSION 0.1.0
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Keep SDL inside the project and build it with us.
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)

add_subdirectory(external/SDL EXCLUDE_FROM_ALL)

add_library(LanLobby src/LanLobby.cpp)
target_include_directories(LanLobby PUBLIC include)
if(WIN32)
    target_link_libraries(LanLobby PRIVATE ws2_32)
endif()

add_executable(MyGame src/main.cpp)
# Embed the pre-baked OFL font. Running the game never requires Python or a font path.
set(atlas "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/barlow.png")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${atlas}")
file(READ "${atlas}" atlas_hex HEX)
string(REGEX REPLACE "(..)" "0x\\1," atlas_bytes "${atlas_hex}")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/barlow.inc" CONTENT "${atlas_bytes}")
add_library(MatchUI STATIC src/MatchUI.cpp src/SpaceArt.cpp)
target_include_directories(MatchUI PUBLIC include PRIVATE assets/fonts "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(MatchUI PUBLIC SDL3::SDL3)

add_library(GameUI STATIC
    src/Game.cpp src/GameHUD.cpp
    src/GameOverPanel.cpp
    src/Button.cpp
    src/Slider.cpp
    src/SettingsPanel.cpp
    src/LobbyIdentityPanel.cpp
    src/MatchBoard.cpp
    src/BoardRenderer.cpp
    src/BoardNodePicker.cpp
    src/StartingColonyPanel.cpp
    src/TurnPanel.cpp src/PlayerTradePanel.cpp
    src/FlightPanel.cpp src/FriendshipPanel.cpp src/EncounterPanel.cpp
    src/BoardSelectionPanel.cpp
)

add_library(GameLogic src/GameRules.cpp src/Player.cpp src/StartingPlacement.cpp src/BoardState.cpp
    src/StartingColonyDraft.cpp src/StartingSetupActions.cpp src/HostResourceReserve.cpp
    src/MatchTurnController.cpp src/PlayerTradeRules.cpp src/MatchPlayerTrade.cpp
    src/TradeAndBuildRules.cpp src/TradeStationRules.cpp src/FriendshipCardRules.cpp
    src/MatchFriendship.cpp src/FlightRules.cpp src/MatchFlight.cpp
    src/LocalActionContext.cpp src/MatchStateObserver.cpp src/SpecialPlanets.cpp
    src/CombatRules.cpp src/EncounterRules.cpp src/MatchEncounter.cpp)
target_include_directories(GameLogic PUBLIC include)

target_include_directories(GameUI PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(MyGame PRIVATE GameUI)
target_link_libraries(GameUI PUBLIC MatchUI
    SDL3::SDL3
    LanLobby
    GameLogic
    BoardCore
)
set_property(TARGET MyGame PROPERTY VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

# Helpful compiler warnings.
if(MSVC)
    target_compile_options(GameUI PRIVATE /W4 /permissive-)
    target_compile_options(GameLogic PRIVATE /W4 /permissive-)
    target_compile_options(LanLobby PRIVATE /W4 /permissive-)
    target_compile_options(MyGame PRIVATE
        /W4
        /permissive-
    )
else()
    target_compile_options(GameUI PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(GameLogic PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(LanLobby PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(MyGame PRIVATE
        -Wall
        -Wextra
        -Wpedantic
    )
endif()

include(CTest)

# The reusable board library has no SDL or editor dependency.
add_library(BoardCore
    src/board/BoardTopology.cpp
    src/board/BoardValidator.cpp
    src/board/BoardSerializer.cpp
)
target_include_directories(BoardCore PUBLIC include)
target_include_directories(BoardCore SYSTEM PRIVATE external/json)
target_link_libraries(LanLobby PUBLIC BoardCore)
target_link_libraries(GameLogic PUBLIC BoardCore)
target_link_libraries(LanLobby PUBLIC GameLogic)

# Reusable catalog, deterministic setup, and bounded serialization; no SDL.
add_library(MatchSetup src/SectorCatalog.cpp src/MatchSetup.cpp src/MatchSetupSerializer.cpp src/DiscoveryState.cpp)
target_include_directories(MatchSetup PUBLIC include)
target_include_directories(MatchSetup SYSTEM PRIVATE external/json)
target_link_libraries(MatchSetup PUBLIC BoardCore)
target_link_libraries(GameLogic PUBLIC MatchSetup)
target_link_libraries(LanLobby PUBLIC MatchSetup)
if(MSVC)
    target_compile_options(MatchSetup PRIVATE /W4 /permissive-)
else()
    target_compile_options(MatchSetup PRIVATE -Wall -Wextra -Wpedantic)
endif()

option(BUILD_BOARD_EDITOR "Build the standalone desktop hex board editor" ON)
if(BUILD_BOARD_EDITOR)
    add_library(BoardEditorImGui STATIC
        external/imgui/imgui.cpp
        external/imgui/imgui_draw.cpp
        external/imgui/imgui_tables.cpp
        external/imgui/imgui_widgets.cpp
        external/imgui/backends/imgui_impl_sdl3.cpp
        external/imgui/backends/imgui_impl_sdlrenderer3.cpp
        external/imgui/misc/cpp/imgui_stdlib.cpp
    )
    target_include_directories(BoardEditorImGui SYSTEM PUBLIC
        external/imgui external/imgui/backends external/imgui/misc/cpp)
    target_link_libraries(BoardEditorImGui PUBLIC SDL3::SDL3)
    add_executable(BoardEditor
        tools/BoardEditor/main.cpp
        tools/BoardEditor/EditorApp.cpp
        tools/BoardEditor/EditorCanvas.cpp
        tools/BoardEditor/EditorPanels.cpp
    )
    target_link_libraries(BoardEditor PRIVATE BoardCore BoardEditorImGui)
    set_property(TARGET BoardEditor PROPERTY VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
endif()

if(MSVC)
    target_compile_options(BoardCore PRIVATE /W4 /permissive-)
    if(BUILD_BOARD_EDITOR)
        target_compile_options(BoardEditor PRIVATE /W4 /permissive-)
    endif()
else()
    target_compile_options(BoardCore PRIVATE -Wall -Wextra -Wpedantic)
    if(BUILD_BOARD_EDITOR)
        target_compile_options(BoardEditor PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()

if(BUILD_TESTING)
    add_executable(MatchUITests tests/MatchUITests.cpp)
    target_link_libraries(MatchUITests PRIVATE GameUI)
    add_test(NAME MatchUITests COMMAND MatchUITests)
    add_executable(FullMatchTests tests/FullMatchTests.cpp)
    target_link_libraries(FullMatchTests PRIVATE GameLogic)
    foreach(scenario IN ITEMS Rotation Victory Authority Endurance)
        add_test(NAME FullMatch${scenario} COMMAND FullMatchTests "${CMAKE_CURRENT_SOURCE_DIR}/assets" ${scenario})
        set_tests_properties(FullMatch${scenario} PROPERTIES TIMEOUT 180 LABELS "full-match")
    endforeach()
    set_tests_properties(FullMatchEndurance PROPERTIES LABELS "full-match;endurance")
    add_executable(EncounterTests tests/EncounterTests.cpp)
    target_link_libraries(EncounterTests PRIVATE GameLogic)
    add_test(NAME EncounterTests COMMAND EncounterTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards/classic.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/sectors/starfarers_sector_catalog.json")
    add_executable(FriendshipCardTests tests/FriendshipCardTests.cpp)
    target_link_libraries(FriendshipCardTests PRIVATE GameLogic)
    add_test(NAME FriendshipCardTests COMMAND FriendshipCardTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards/classic.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/sectors/starfarers_sector_catalog.json")
    add_executable(TradeStationTests tests/TradeStationTests.cpp)
    target_link_libraries(TradeStationTests PRIVATE GameLogic)
    add_test(NAME TradeStationTests COMMAND TradeStationTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards/classic.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/sectors/starfarers_sector_catalog.json")
    add_executable(SpecialPlanetTests tests/SpecialPlanetTests.cpp)
    target_link_libraries(SpecialPlanetTests PRIVATE GameLogic)
    add_test(NAME SpecialPlanetTests COMMAND SpecialPlanetTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards/classic.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/sectors/starfarers_sector_catalog.json")
    add_executable(FlightTests tests/FlightTests.cpp)
    target_link_libraries(FlightTests PRIVATE GameLogic)
    add_test(NAME FlightTests COMMAND FlightTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards/classic.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/sectors/starfarers_sector_catalog.json")
    add_executable(ShipConstructionTests tests/ShipConstructionTests.cpp)
    target_link_libraries(ShipConstructionTests PRIVATE GameLogic)
    add_test(NAME ShipConstructionTests COMMAND ShipConstructionTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards/classic.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/sectors/starfarers_sector_catalog.json")
    add_executable(PlayerTradeTests tests/PlayerTradeTests.cpp)
    target_link_libraries(PlayerTradeTests PRIVATE GameLogic)
    add_test(NAME PlayerTradeTests COMMAND PlayerTradeTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards/classic.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/sectors/starfarers_sector_catalog.json")
    add_executable(MatchTurnTests tests/MatchTurnTests.cpp)
    target_link_libraries(MatchTurnTests PRIVATE GameLogic)
    add_test(NAME MatchTurnTests COMMAND MatchTurnTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards/classic.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/sectors/starfarers_sector_catalog.json")
    add_executable(StartingSetupTests tests/StartingSetupTests.cpp)
    target_link_libraries(StartingSetupTests PRIVATE GameLogic)
    add_test(NAME StartingSetupTests COMMAND StartingSetupTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards/classic.json")
    add_executable(StartingColonyDraftTests tests/StartingColonyDraftTests.cpp)
    target_link_libraries(StartingColonyDraftTests PRIVATE GameLogic)
    add_test(NAME StartingColonyDraftTests COMMAND StartingColonyDraftTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards/classic.json")
    add_executable(BoardNodePickerTests tests/BoardNodePickerTests.cpp src/BoardNodePicker.cpp src/BoardRenderer.cpp)
    target_link_libraries(BoardNodePickerTests PRIVATE MatchUI BoardCore MatchSetup SDL3::SDL3)
    add_test(NAME BoardNodePickerTests COMMAND BoardNodePickerTests)
    add_executable(StartingPlacementTests tests/StartingPlacementTests.cpp)
    target_link_libraries(StartingPlacementTests PRIVATE GameLogic)
    add_test(NAME StartingPlacementTests COMMAND StartingPlacementTests)
    add_executable(LanMatchProtocolTests tests/LanMatchProtocolTests.cpp)
    target_link_libraries(LanMatchProtocolTests PRIVATE LanLobby)
    if(WIN32)
        target_link_libraries(LanMatchProtocolTests PRIVATE ws2_32)
    endif()
    add_test(NAME LanMatchProtocolTests COMMAND LanMatchProtocolTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards/classic.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/sectors/starfarers_sector_catalog.json")
    # Includes full public-view recovery and malformed-snapshot validation in Debug.
    set_tests_properties(LanMatchProtocolTests PROPERTIES TIMEOUT 120)
    add_executable(MatchSetupTests tests/MatchSetupTests.cpp src/BoardRenderer.cpp)
    target_link_libraries(MatchSetupTests PRIVATE MatchUI MatchSetup SDL3::SDL3)
    target_include_directories(MatchSetupTests SYSTEM PRIVATE external/json)
    add_test(NAME MatchSetupTests COMMAND MatchSetupTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards/classic.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/sectors/starfarers_sector_catalog.json" "${CMAKE_CURRENT_BINARY_DIR}/seeded-board.png")
    add_executable(SpecialPlanetIntegrationTests tests/SpecialPlanetIntegrationTests.cpp)
    target_link_libraries(SpecialPlanetIntegrationTests PRIVATE GameUI)
    add_test(NAME SpecialPlanetIntegrationTests COMMAND SpecialPlanetIntegrationTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards/classic.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/sectors/starfarers_sector_catalog.json" "${CMAKE_CURRENT_BINARY_DIR}/special-planets")
    set_tests_properties(SpecialPlanetIntegrationTests PROPERTIES TIMEOUT 120)
    add_executable(TradeStationIntegrationTests tests/TradeStationIntegrationTests.cpp)
    target_link_libraries(TradeStationIntegrationTests PRIVATE GameUI)
    add_test(NAME TradeStationIntegrationTests COMMAND TradeStationIntegrationTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards/classic.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/sectors/starfarers_sector_catalog.json" "${CMAKE_CURRENT_BINARY_DIR}/trade-stations")
    set_tests_properties(TradeStationIntegrationTests PROPERTIES TIMEOUT 120)
    add_executable(GameBoardIntegrationTests tests/GameBoardIntegrationTests.cpp)
    target_link_libraries(GameBoardIntegrationTests PRIVATE GameUI)
    add_test(NAME GameBoardIntegrationTests COMMAND GameBoardIntegrationTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards" "${CMAKE_CURRENT_BINARY_DIR}/seeded-match.png")
    # Headless SDL now also explores before founding; allow the bounded extra turns.
    set_tests_properties(GameBoardIntegrationTests PROPERTIES TIMEOUT 120)
    add_executable(MatchBoardTests tests/MatchBoardTests.cpp src/MatchBoard.cpp src/BoardRenderer.cpp)
    target_link_libraries(MatchBoardTests PRIVATE MatchUI BoardCore MatchSetup SDL3::SDL3)
    add_test(NAME MatchBoardTests COMMAND MatchBoardTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards")
    add_executable(BoardTests tests/BoardTests.cpp)
    target_link_libraries(BoardTests PRIVATE BoardCore)
    target_include_directories(BoardTests PRIVATE tools/BoardEditor)
    add_test(NAME BoardTests COMMAND BoardTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards")
    add_executable(ButtonTests tests/ButtonTests.cpp src/Button.cpp)
    target_include_directories(ButtonTests PRIVATE include)
    target_link_libraries(ButtonTests PRIVATE MatchUI SDL3::SDL3)
    add_test(NAME ButtonTests COMMAND ButtonTests)
    add_executable(LanLobbyTests tests/LanLobbyTests.cpp)
    target_link_libraries(LanLobbyTests PRIVATE LanLobby)
    add_test(NAME LanLobbyTests COMMAND LanLobbyTests "${CMAKE_CURRENT_SOURCE_DIR}/assets/boards")
    set_tests_properties(LanLobbyTests PROPERTIES TIMEOUT 120)
    set_tests_properties(LanLobbyTests LanMatchProtocolTests GameBoardIntegrationTests TradeStationIntegrationTests SpecialPlanetIntegrationTests
        PROPERTIES ENVIRONMENT "STARFARERS_PRIVATE_SEED=734;STARFARERS_DISCOVERY_SEED=42")
    add_executable(SettingsTests tests/SettingsTests.cpp src/Slider.cpp src/SettingsPanel.cpp src/Button.cpp)
    target_include_directories(SettingsTests PRIVATE include)
    target_link_libraries(SettingsTests PRIVATE MatchUI SDL3::SDL3 GameLogic)
    add_test(NAME SettingsTests COMMAND SettingsTests)
    add_executable(LobbyIdentityTests tests/LobbyIdentityTests.cpp src/LobbyIdentityPanel.cpp)
    target_include_directories(LobbyIdentityTests PRIVATE include)
    target_link_libraries(LobbyIdentityTests PRIVATE SDL3::SDL3)
    add_test(NAME LobbyIdentityTests COMMAND LobbyIdentityTests)
    add_executable(FullMatchIntegrationTests tests/FullMatchIntegrationTests.cpp)
    target_link_libraries(FullMatchIntegrationTests PRIVATE GameUI)
    foreach(players IN ITEMS 2 6)
        add_test(NAME FullMatchLAN${players} COMMAND FullMatchIntegrationTests ${players} "${CMAKE_CURRENT_BINARY_DIR}")
        set_tests_properties(FullMatchLAN${players} PROPERTIES TIMEOUT 180 LABELS "lan;sdl;full-match"
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "STARFARERS_PRIVATE_SEED=734;STARFARERS_DISCOVERY_SEED=42")
    endforeach()
    foreach(players IN ITEMS 4 6)
        add_test(NAME BroadcastLAN${players} COMMAND FullMatchIntegrationTests ${players} "${CMAKE_CURRENT_BINARY_DIR}" broadcast)
        set_tests_properties(BroadcastLAN${players} PROPERTIES TIMEOUT 180 LABELS "lan;sdl;trade"
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            ENVIRONMENT "STARFARERS_PRIVATE_SEED=734;STARFARERS_DISCOVERY_SEED=42")
    endforeach()
    foreach(players RANGE 2 6)
        add_test(NAME StealLAN${players} COMMAND FullMatchIntegrationTests ${players} "${CMAKE_CURRENT_BINARY_DIR}" steal)
        set_tests_properties(StealLAN${players} PROPERTIES TIMEOUT 90 LABELS "lan;sdl;production"
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            RESOURCE_LOCK playerPort${players}
            ENVIRONMENT "STARFARERS_PRIVATE_SEED=734;STARFARERS_DISCOVERY_SEED=42")
    endforeach()
    set_tests_properties(BroadcastLAN6 FullMatchLAN6 PROPERTIES RESOURCE_LOCK playerPort6)
    set_tests_properties(BroadcastLAN4 PROPERTIES RESOURCE_LOCK playerPort4)
    set_tests_properties(FullMatchLAN2 PROPERTIES RESOURCE_LOCK playerPort2)
    set_tests_properties(LanMatchProtocolTests LanLobbyTests PROPERTIES LABELS lan)
    set_tests_properties(GameBoardIntegrationTests TradeStationIntegrationTests SpecialPlanetIntegrationTests PROPERTIES LABELS "sdl;lan")
endif()
