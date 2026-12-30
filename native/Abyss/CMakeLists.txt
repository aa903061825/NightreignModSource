cmake_minimum_required(VERSION 3.20)
project(EldenNRAbyssPhase1 CXX C)
set(CMAKE_CXX_STANDARD 20)
set(ABYSS_BUILD_INPUT_SHA256 "UNBOUND_BUILD_INPUTS" CACHE STRING "Content fingerprint supplied by Build-Abyss.ps1")
add_compile_definitions(ABYSS_BUILD_INPUT_SHA256="${ABYSS_BUILD_INPUT_SHA256}")
option(ABYSS_RED_REWARD_TESTS "Task-local red enemies x20 and guaranteed personal ball test" OFF)
if(ABYSS_RED_REWARD_TESTS)
    add_compile_definitions(ABYSS_RED_REWARD_TESTS=1)
endif()
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_compile_options(/utf-8 /W3 /MP)
add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE IMGUI_IMPL_WIN32_DISABLE_GAMEPAD IMGUI_USE_WCHAR32)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin")
add_executable(AbyssCoopResumeTests EXCLUDE_FROM_ALL tools/coop_resume_test.cpp)
target_include_directories(AbyssCoopResumeTests PRIVATE src src/gen/nr)
target_compile_features(AbyssCoopResumeTests PRIVATE cxx_std_20)
target_compile_options(AbyssCoopResumeTests PRIVATE /utf-8 /W3)
target_compile_definitions(AbyssCoopResumeTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)

set(ABYSS_ASSETS_DIR "${CMAKE_SOURCE_DIR}/assets" CACHE PATH "Optional local UI resources")

# Vendored dependencies; no network or FetchContent step.
set(IMGUI ${CMAKE_SOURCE_DIR}/third_party/imgui)
add_library(imgui STATIC ${IMGUI}/imgui.cpp ${IMGUI}/imgui_draw.cpp ${IMGUI}/imgui_tables.cpp ${IMGUI}/imgui_widgets.cpp
    ${IMGUI}/backends/imgui_impl_win32.cpp ${IMGUI}/backends/imgui_impl_dx12.cpp)
target_include_directories(imgui PUBLIC ${IMGUI} ${IMGUI}/backends)
add_library(abyss_core STATIC src/gfx_dx12.cpp src/abyss_ui.cpp src/shenyuan_ui.cpp src/relic_ui.cpp src/yongye_ui.cpp src/odds_ui.cpp src/training_ui.cpp src/overlay_core.cpp
    src/abyss_credits.cpp src/abyss_credits_data.cpp src/abyss_credits_net.cpp src/abyss_credits_music.cpp)
target_include_directories(abyss_core PUBLIC src src/gen/nr)
target_link_libraries(abyss_core PUBLIC imgui d3d12 dxgi d3dcompiler)
add_library(abyss_params STATIC src/param_patch.cpp)
target_include_directories(abyss_params PUBLIC src src/gen/nr)
option(ABYSS_TEST_PROBES "Enable explicit task-local test probes; never enable in production" OFF)
if(ABYSS_TEST_PROBES)
    target_compile_definitions(abyss_params PUBLIC ABYSS_TEST_PROBES=1)
endif()
set(MH ${CMAKE_SOURCE_DIR}/third_party/minhook)
add_library(minhook STATIC ${MH}/src/hook.c ${MH}/src/buffer.c ${MH}/src/trampoline.c ${MH}/src/hde/hde64.c)
target_include_directories(minhook PUBLIC ${MH}/include)

add_executable(AbyssPreview WIN32 src/preview_main.cpp)
target_link_libraries(AbyssPreview PRIVATE abyss_core abyss_params xinput xaudio2)
add_library(EldenNRAbyss SHARED src/dll_main.cpp src/hdr_composite.cpp src/game_probe.cpp src/event_flags.cpp src/deep_night.cpp)
target_link_libraries(EldenNRAbyss PRIVATE abyss_core abyss_params minhook)
set_target_properties(EldenNRAbyss PROPERTIES OUTPUT_NAME "EldenNR-Abyss")
target_compile_options(EldenNRAbyss PRIVATE /Zi)
target_link_options(EldenNRAbyss PRIVATE /MAP /DEBUG:FULL /OPT:REF /OPT:ICF)
# 自制遗物: a separate tool; Core takes what it leaves next to the save
add_executable(EldenNRRelicMaker WIN32 src/relic_maker_main.cpp ${IMGUI}/backends/imgui_impl_dx11.cpp)
target_include_directories(EldenNRRelicMaker PRIVATE src src/gen/nr)
target_link_libraries(EldenNRRelicMaker PRIVATE imgui d3d11 dxgi shcore)
set_target_properties(EldenNRRelicMaker PROPERTIES OUTPUT_NAME "EldenNR-RelicMaker")

# Source-only builds need no game files. Stage only the assets supplied locally.
add_custom_target(copy_assets COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/bin")
foreach(asset IN ITEMS abyss_ui.pak belurat_cull.bin)
    if(EXISTS "${ABYSS_ASSETS_DIR}/${asset}")
        add_custom_command(TARGET copy_assets POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ABYSS_ASSETS_DIR}/${asset}" "${CMAKE_BINARY_DIR}/bin/${asset}")
    endif()
endforeach()
if(IS_DIRECTORY "${ABYSS_ASSETS_DIR}/fonts")
    add_custom_command(TARGET copy_assets POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${ABYSS_ASSETS_DIR}/fonts" "${CMAKE_BINARY_DIR}/bin/fonts")
endif()
add_dependencies(AbyssPreview copy_assets)
add_dependencies(EldenNRAbyss copy_assets)
add_executable(AbyssCreditsTests EXCLUDE_FROM_ALL src/abyss_credits_tests.cpp src/abyss_credits_data.cpp src/abyss_credits_music.cpp)
target_include_directories(AbyssCreditsTests PRIVATE src ${IMGUI})
add_executable(AbyssCoreTests EXCLUDE_FROM_ALL tools/param_verify.cpp)
target_link_libraries(AbyssCoreTests PRIVATE abyss_params)
add_executable(AbyssFlagTests EXCLUDE_FROM_ALL tools/flag_test.cpp src/event_flags.cpp)
target_include_directories(AbyssFlagTests PRIVATE src src/gen/nr)
add_executable(AbyssApplyTiming EXCLUDE_FROM_ALL tools/apply_timing.cpp)
# 贝瑞特: stub bytes for a disassembly check, the author's tables, the terrain draw and nightlord levels
add_executable(AbyssBeluratTests EXCLUDE_FROM_ALL tools/belurat_test.cpp)
target_include_directories(AbyssBeluratTests PRIVATE src)
target_link_libraries(AbyssBeluratTests PRIVATE minhook)
target_link_libraries(AbyssApplyTiming PRIVATE abyss_params)
# Locate's memory scan must not hold the patcher lock against Present-thread callers
add_executable(AbyssLocateLockTests EXCLUDE_FROM_ALL tools/locate_lock_test.cpp)
target_link_libraries(AbyssLocateLockTests PRIVATE abyss_params)
# the tables come from the game's repository, with old copies lying around and the tables moving mid-run
add_executable(AbyssNativeTableTests EXCLUDE_FROM_ALL tools/native_table_test.cpp)
target_link_libraries(AbyssNativeTableTests PRIVATE abyss_params)
# a relic plan finds its own set again; settled runs are read once
add_executable(AbyssPlanPointsTests EXCLUDE_FROM_ALL tools/plan_and_points_test.cpp)
target_include_directories(AbyssPlanPointsTests PRIVATE src src/gen/nr)

# Offline only: production hook bodies, separate MinHook copies and a local
# representative legacy forwarding provider. Never shipped in the candidate.
foreach(fixture IN ITEMS AbyssProductionHookFixture AbyssLegacyHookFixture)
    add_library(${fixture} SHARED EXCLUDE_FROM_ALL tools/hook_chain_module.cpp src/hdr_composite.cpp src/game_probe.cpp src/event_flags.cpp src/deep_night.cpp)
    target_link_libraries(${fixture} PRIVATE abyss_core abyss_params minhook)
endforeach()
target_compile_definitions(AbyssLegacyHookFixture PRIVATE ABYSS_TEST_LEGACY=1)
add_executable(AbyssHookChainTests EXCLUDE_FROM_ALL tools/hook_chain_test.cpp)
target_compile_options(AbyssHookChainTests PRIVATE /Ob0)
target_link_options(AbyssHookChainTests PRIVATE /OPT:NOICF)
target_link_libraries(AbyssHookChainTests PRIVATE d3d12 dxgi)
add_dependencies(AbyssHookChainTests AbyssProductionHookFixture AbyssLegacyHookFixture)
# Steam Input slots (against the game's steam_api64.dll) and vtable wrapping.
add_executable(AbyssSteamInputTests EXCLUDE_FROM_ALL tools/steam_input_test.cpp)
add_executable(AbyssPresentFixture EXCLUDE_FROM_ALL tools/present_fixture.cpp)
target_link_libraries(AbyssPresentFixture PRIVATE d3d12 dxgi)
add_dependencies(AbyssPresentFixture AbyssProductionHookFixture)

# Runs real production entry/departure logic over private offline fixtures.
add_executable(AbyssEntryTests EXCLUDE_FROM_ALL tools/entry_test.cpp src/hdr_composite.cpp src/game_probe.cpp src/event_flags.cpp src/deep_night.cpp)
target_link_libraries(AbyssEntryTests PRIVATE abyss_core abyss_params minhook)

# Typed offline export of the production run model.
add_executable(AbyssModelDump EXCLUDE_FROM_ALL tools/run_model_dump.cpp)
target_include_directories(AbyssModelDump PRIVATE src src/gen/nr)

# Real-input, six-table runtime transaction checks; never attaches to a process.
add_executable(AbyssPhase2ParamTests EXCLUDE_FROM_ALL tools/phase2_param_verify.cpp)
target_link_libraries(AbyssPhase2ParamTests PRIVATE abyss_params)
# World-generation entry (rejoiner's red-skin tables) over the same real-input copies.
add_executable(AbyssWorldGenerationTests EXCLUDE_FROM_ALL tools/world_generation_param_test.cpp)
target_link_libraries(AbyssWorldGenerationTests PRIVATE abyss_params)

# Actual reward export/queue/scheduler with a fixture-only native boundary.
add_executable(AbyssPhase2RewardTests EXCLUDE_FROM_ALL tools/phase2_reward_test.cpp)
target_include_directories(AbyssPhase2RewardTests PRIVATE src src/gen/nr core)

# Supplied UI input routing, rendering-only model adapter and client boundaries.
add_executable(AbyssUiTests EXCLUDE_FROM_ALL tools/ui_navigation_test.cpp)
target_link_libraries(AbyssUiTests PRIVATE abyss_core abyss_params)
# old saves -> tree 72
add_executable(AbyssTreeTests EXCLUDE_FROM_ALL tools/tree_save_test.cpp)
target_link_libraries(AbyssTreeTests PRIVATE abyss_core abyss_params)
add_executable(AbyssPackTests EXCLUDE_FROM_ALL tools/pack_bridge_test.cpp)
target_link_libraries(AbyssPackTests PRIVATE abyss_core abyss_params)

# Teammate invitation: card, corner badge, the key that opens / closes the teammate screen.
add_executable(AbyssInviteTests EXCLUDE_FROM_ALL tools/party_invite_test.cpp)
target_link_libraries(AbyssInviteTests PRIVATE abyss_core abyss_params)

# Real production native-entry routing and pinned game prologue relocation.
add_executable(AbyssNativeEntryTests EXCLUDE_FROM_ALL tools/native_entry_test.cpp)
target_include_directories(AbyssNativeEntryTests PRIVATE src src/gen/nr)
target_link_libraries(AbyssNativeEntryTests PRIVATE minhook)
add_executable(AbyssSoloMatchingTests EXCLUDE_FROM_ALL tools/solo_matching_test.cpp)
target_include_directories(AbyssSoloMatchingTests PRIVATE src src/gen/nr)
target_link_libraries(AbyssSoloMatchingTests PRIVATE minhook)

# Actual native detail visibility consumer and reserved-row boundaries.
add_executable(AbyssNativeDetailTests EXCLUDE_FROM_ALL tools/native_detail_test.cpp)
target_include_directories(AbyssNativeDetailTests PRIVATE src src/gen/nr)
target_link_libraries(AbyssNativeDetailTests PRIVATE minhook)

# Checked overlay submission failure boundaries; no graphics device or game needed.
add_executable(AbyssGpuTests EXCLUDE_FROM_ALL tools/gpu_submission_test.cpp)
target_include_directories(AbyssGpuTests PRIVATE src)

# Controlled real-GPU dynamic-font queue backlog and immutable production atlas.
add_executable(AbyssOverlayLatencyTests EXCLUDE_FROM_ALL tools/overlay_latency_test.cpp)
target_link_libraries(AbyssOverlayLatencyTests PRIVATE abyss_core)

# Isolated tests of the production DeepNight getters; no game process is launched.
add_executable(AbyssDeepNightTests EXCLUDE_FROM_ALL tools/deep_night_test.cpp src/deep_night.cpp)
target_include_directories(AbyssDeepNightTests PRIVATE src src/gen/nr)
target_link_libraries(AbyssDeepNightTests PRIVATE minhook bcrypt)

add_executable(AbyssNativeOpeningTests EXCLUDE_FROM_ALL tools/native_opening_test.cpp)
target_include_directories(AbyssNativeOpeningTests PRIVATE src src/gen/nr)

# Exact hidden red marker consumer guards; no game process.
add_executable(AbyssRedMarkerTests EXCLUDE_FROM_ALL tools/red_marker_test.cpp)
target_include_directories(AbyssRedMarkerTests PRIVATE src src/gen/nr core)


# Complete production install on SHA-pinned, genuinely relocated private PE images.
add_executable(AbyssDepartureInstallTests EXCLUDE_FROM_ALL tools/native_departure_install_test.cpp src/deep_night.cpp)
target_include_directories(AbyssDepartureInstallTests PRIVATE src src/gen/nr)
target_link_libraries(AbyssDepartureInstallTests PRIVATE minhook bcrypt)

add_executable(AbyssCoopTests EXCLUDE_FROM_ALL tools/coop_transport_test.cpp)
target_include_directories(AbyssCoopTests PRIVATE src src/gen/nr)


add_executable(AbyssCoopSteamFixture EXCLUDE_FROM_ALL tools/coop_steam_fixture.cpp)
target_include_directories(AbyssCoopSteamFixture PRIVATE src src/gen/nr)

# Ready-only co-op veil and native numeral factory, without launching the game.
add_executable(AbyssCoopPolishTests EXCLUDE_FROM_ALL tools/coop_polish_test.cpp src/deep_night.cpp)
target_include_directories(AbyssCoopPolishTests PRIVATE src src/gen/nr)
target_link_libraries(AbyssCoopPolishTests PRIVATE minhook bcrypt)


foreach(pair IN ITEMS "AbyssCoopBoundaryTests|coop_boundary_review.cpp" "AbyssCoopBridgeTests|coop_boundary_bridge_review.cpp" "AbyssDurableOpeningTests|native_opening_durable_test.cpp")
 string(REPLACE "|" ";" target_pair "${pair}")
 list(GET target_pair 0 target_name)
 list(GET target_pair 1 target_file)
 add_executable(${target_name} EXCLUDE_FROM_ALL tools/${target_file})
 target_include_directories(${target_name} PRIVATE src src/gen/nr)
endforeach()

# Authoritative final-value table and old-settings clamp regression.
add_executable(AbyssValuesTests EXCLUDE_FROM_ALL tools/values_verify.cpp)
target_include_directories(AbyssValuesTests PRIVATE src src/gen/nr)

add_executable(AbyssNativeMurkTests EXCLUDE_FROM_ALL tools/native_murk_test.cpp)
target_include_directories(AbyssNativeMurkTests PRIVATE src src/gen/nr)
target_link_libraries(AbyssNativeMurkTests PRIVATE minhook bcrypt)
target_compile_definitions(AbyssNativeMurkTests PRIVATE ABYSS_NATIVE_MURK_TEST=1)
target_compile_options(AbyssNativeMurkTests PRIVATE /UNDEBUG)

# 永夜 party room: wire codec, hostile records and fake-lobby ends (abyss_party_net.h).
add_executable(AbyssPartyRoomTests EXCLUDE_FROM_ALL tools/party_room_test.cpp)
target_include_directories(AbyssPartyRoomTests PRIVATE src src/gen/nr ${IMGUI})
add_executable(AbyssLanTests EXCLUDE_FROM_ALL tools/lan_invite_test.cpp)
target_include_directories(AbyssLanTests PRIVATE src src/gen/nr ${IMGUI})
add_executable(AbyssPowerRecordTests EXCLUDE_FROM_ALL src/power_record_tests.cpp)
target_link_libraries(AbyssPowerRecordTests PRIVATE abyss_core abyss_params)

add_executable(AbyssPartyUploadTests EXCLUDE_FROM_ALL tools/party_upload_test.cpp)
target_link_libraries(AbyssPartyUploadTests PRIVATE abyss_core)

# 深渊 PARAM transaction on the staged regulation's SpEffectParam (curse slots present).
add_executable(AbyssCurseParamTests EXCLUDE_FROM_ALL tools/curse_param_test.cpp)
target_link_libraries(AbyssCurseParamTests PRIVATE abyss_params)
target_include_directories(AbyssCurseParamTests PRIVATE src src/gen/nr)

add_executable(AbyssCarryGreaseTests EXCLUDE_FROM_ALL tools/carry_grease_test.cpp)
target_link_libraries(AbyssCarryGreaseTests PRIVATE abyss_core abyss_params)
