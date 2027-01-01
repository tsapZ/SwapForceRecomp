// swapforcerecomp - ReXGlue Recompiled Project
//
// Customize your app by overriding virtual hooks from rex::ReXApp.

#pragma once

#ifdef _WIN32
#include <windows.h>
#endif

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>

#include <rex/system/gpu_plugin.h>
#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/rex_app.h>
#include <rex/runtime.h>
#include <rex/ui/keybinds.h>
#include <rex/ui/overlay/achievement_notification.h>
#include <rex/ui/ui_event.h>

#include "dev/input_script.h"
#include "dev/write_watch.h"
#include "game/magic_moment_watch.h"
#include "dev/gpu_diagnostics.h"
#include "hooks/gem_mark_hook.h"
#include "hooks/photo_mode_hook.h"
#include "hooks/ultrawide_hook.h"
#include "hooks/where_hook.h"
#include "game/game_art.h"
#include "game/game_fonts.h"
#include "game/level_names.h"
#include "game/toy_images.h"
#include "localization.h"
#include "portal_rex/free_camera.h"
#include "portal_rex/achievements_ui.h"
#include "portal_rex/closing.h"
#include "portal_rex/discord_presence.h"
#include "portal_rex/photo_mode.h"
#include "portal_rex/player_places.h"
#include "portal_rex/portal_menu.h"
#include "portal_rex/portal_menu_input.h"
#include "portal_rex/player_menu.h"
#include "portal_rex/settings_menu.h"
#include "portal_rex/settings_schema.h"
#include "portal_rex/mods.h"
#include "portal_rex/menu_draw.h"
#include "portal_rex/title_music.h"
#include "settings_pages.h"
#include "portal_rex/portal_rex.h"
#include "xex/xex_verify.h"

REXCVAR_DECLARE(std::string, scene_size);  // hooks/scene_size_hook.cpp

// Manual override for the ImGui overlay's size, since there's no reliable way to auto-detect "the
// default looks too small/big" across platforms: the SDK's own physical-to-logical DPI conversion
// (ImGuiDrawer::Draw/UpdateMousePosition) already compensates for actual OS display scaling, so
// this is on top of that -- for e.g. a large 4K monitor running at 100% OS scaling, which the SDK
// can't distinguish from a small one (both report the same "DPI").
REXCVAR_DEFINE_STRING(gpu_backend, "any", "GPU",
                      "Graphics backend: any (D3D12 where available), d3d12, vulkan (only in "
                      "builds with Vulkan compiled in) or native (the native Vulkan renderer, experimental)")
    .allowed({"any", "d3d12", "vulkan", "native"})
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_STRING(config_file, "", "Paths",
                      "Developer option: read and write this settings file instead of "
                      "swapforcerecomp.toml next to the executable, so test runs leave the real "
                      "one alone")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_DOUBLE(ui_scale, 1.0, "UI",
                     "Scales the ImGui overlay's font size and widget sizing. Increase for large "
                     "screens where the default looks small.")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

class SwapforcerecompApp : public rex::ReXApp {
 public:
  using rex::ReXApp::ReXApp;

  static std::unique_ptr<rex::ui::WindowedApp> Create(
      rex::ui::WindowedAppContext& ctx) {
    return std::unique_ptr<SwapforcerecompApp>(new SwapforcerecompApp(ctx, "swapforcerecomp",
        PPCImageConfig));
  }

  // Override virtual hooks for customization:
  // void OnLoadXexImage(std::string& xex_image) override {}
  // void OnPostLoadXexImage() override {}

  // F7: the menus' own achievements list instead of the SDK's overlay; it opens and closes by
  // itself (and from F4 > Spiel > Erfolge with a controller), so nothing is kept here.
  std::unique_ptr<rex::ui::ImGuiDialog> CreateAchievementsOverlay() override {
    skylanders::ToggleAchievementsMenu();
    return nullptr;
  }
  // An unlocked achievement pops up like on the Xbox 360: bottom middle, no sound.
  std::unique_ptr<rex::ui::AchievementNotificationDialog> CreateAchievementNotificationDialog()
      override {
    return skylanders::CreateAchievementToast(imgui_drawer(), immediate_drawer(), runtime());
  }

  // The window's X, Alt+F4 and every other close of it: the SDK ends the program right after this, without OnShutdown.
  bool OnWindowCloseRequested() override {
    skylanders::FinishBeforeClosing("the window was closed");
    return true;
  }

  // Only when the game ends by itself.
  void OnShutdown() override {
    swapforcerecomp::StopMagicMomentWatch();
    // The menu's textures belong to the immediate drawer, which goes away right after this.
    skylanders::ShutdownAchievementsMenu();
    skylanders::ShutdownPhotoMode();
    skylanders::ShutdownPortalMenu();
    skylanders::ShutdownPlayerMenu();
    skylanders::ShutdownSettingsMenu();
    swapforcerecomp::ShutdownGameArt();
    swapforcerecomp::ShutdownToyImages();
  }

  // The title screen's music: one stereo track of the interactive music's launch bank, the only
  // file the game streams there (found with a run logging its file reads, 2026-10-22).
  static skylanders::TitleMusicSource TitleMusic() {
    return {{"archives/INTER_Streamed_Launch_bank.pak", "INTER_Results_Screen"}};
  }

  void OnPreSetup(rex::RuntimeConfig& config) override {
    // "Fenstergröße: Automatisch" in fullscreen: the screen's size for this start, so an ultrawide
    // screen gets the wider picture by itself (UltrawideActive below reads `resolution`).
    skylanders::ResolutionFromScreenIfAutomatic();
    // Mods (F4 > Mods): their files folders laid over the disc, before the runtime mounts it
    // (portal_rex/mods.h).
    skylanders::ApplyMods("swapforce");
    // Before the GPU plugin creates its device (testing only, gpu_crash_diagnostics).
    skylanders::dev::EnableGpuCrashDiagnostics();
    // A wider window with ultrawide_fov: the picture fills it (the camera sees more to the sides)
    // instead of the presenter's black bars, unless present_letterbox was set by hand.
    if (swapforcerecomp::UltrawideActive() && !rex::cvar::HasNonDefaultValue("present_letterbox")) {
      rex::cvar::SetFlagAsProgramDefault("present_letterbox", "false");
    }
    // A 3D scene larger than the 360's needs more EDRAM than it has (#41, scene_size_hook.cpp),
    // unless edram_tile_count was set by hand.
    if (!REXCVAR_GET(scene_size).empty() && !rex::cvar::HasNonDefaultValue("edram_tile_count")) {
      rex::cvar::SetFlagAsProgramDefault("edram_tile_count", "4096");
    }
    // The Xenos GPU plugin renders the Xbox 360 command stream; without it nothing is drawn. With
    // gpu_backend = "native" the SDK's native Vulkan renderer instead (skylanders-portal
    // settings_schema.h: LoadChosenGpuPlugin).
    // Loaded here with the backend gpu_backend names ("any": D3D12 when the plugin has it; Vulkan
    // only exists in builds configured with REXGLUE_USE_VULKAN=ON), not by the SDK right after this
    // function: the plugin's own settings (draw_resolution_scale_threshold, gpu_native_surfaces,
    // gpu_native_resolves_unscaled) only exist once it is loaded, and the defaults below set them.
    // Before that SetFlagByName fails ("Could not set ..." in the log, 2026-11-11); the settings file
    // and the command line are applied when a setting registers, defaults set in code are not.
    skylanders::LoadChosenGpuPlugin(config);
    // Settings files from older setups said render path Fast, which draws wrong textures on Intel graphics older
    // than Arc: once "auto" instead (settings_schema.h, Core of Light #240). After the plugin: its setting.
    skylanders::UpdateOldSettings(settings_path_);
    // Some of the game's text (e.g. the autosave warning dialog) is already resolved by the time
    // OnPostSetup runs -- apply this as early as possible, before the XEX even loads.
    swapforcerecomp::SetDiscArchives(game_data_root() / "archives");
    swapforcerecomp::ApplyLanguageSetting();
    // The portal menu wraps every input driver: it notices its open button on any controller,
    // knows which player that controller is, and hides input from the game while it is open.
    config.input_factory = skylanders::CreatePortalMenuInputSystem;
    // The Guide button opens the portal menu (the menu hides it from the game). SDL drops Guide
    // presses unless this is on.
    SetDefault("guide_button", "true");
    // Texture and vertex fetch constants the GPU emulation calls "invalid" are used anyway (the SDK's
    // default is off: such a texture is left out, such a draw dropped). The installer's settings file
    // has had it on from the start, so every Windows install and every test run (D3D12 and Vulkan)
    // already draws this way. A settings file without the line (the Linux download, one the game
    // wrote itself) ran with it off and logged tens of thousands of warnings in play (Giants' hub:
    // 43000 in 2.5 min, 2026-12-11). A value in the settings file still wins.
    SetDefault("gpu_allow_invalid_fetch_constants", "true");
    // 60 FPS unless the settings file says otherwise (the owner's wish, 2026-10-21): the game swaps
    // every second vblank (30 FPS); present_interval 1 lets it swap every vblank and
    // frame_rate_limit sets the vblank's rate. The game keeps its speed at more frames (measured,
    // docs/STATUS.md). "Off" in the menu is interval 2, the game's own, so it stays off.
    SetDefault("present_interval", "1");
    SetDefault("frame_rate_limit", "60");
    // The final picture sharpened (the menu's "Quality" preset) unless the settings file
    // or the command line sets present_effect (the owner asked for the best picture by default,
    // 2026-10-21). resolution_scale, the preset's other half, belongs to the GPU plugin, which
    // isn't loaded yet here; the installer's settings file sets it for the screen.
    // "fsr" is CAS whenever the picture fits the window and FSR 1's upscaler only when the window is
    // bigger (a 4K screen at 2x; presenter.cpp), so it is the same picture as "cas" everywhere else.
    SetDefaultIfUnset("present_effect", "fsr");
    // Dithering the 10-bit picture to the window's 8 bits, against bands in skies and fog (F4 >
    // Grafik, the dithering row): noise too fine to see, nothing to lose.
    SetDefaultIfUnset("present_dither", "true");
    // The 1x copies of draw_resolution_scale_threshold (bloom, blur, depth of field) are also
    // written into their unscaled textures, so those skip the reload from the console's memory.
    // Uncapped, off -> on at 2x 150.1 -> 154.5 FPS (+2.9 %, medians +2.7 %) (2026-11-11, three rounds each); story
    // sweeps of every level with it gave alike pictures. The SDK's switch (D3D12 only); only
    // when nothing set it.
    // Xenos only, like the native surface defaults below.
    if (!skylanders::NativeRenderer()) SetDefaultIfUnset("gpu_native_resolves_unscaled", "true");
    // Render targets up to 640 pixels wide (the console's half and quarter size bloom, blur and
    // depth of field passes) stay at the console's size while the rest is scaled up: they are
    // blurred by design, so the picture looks the same, and they cost a quarter at 2x. In the hub
    // at 2x, uncapped: 133.5 -> 142.7 FPS (+7 %); story sweeps of every level with and without gave alike
    // pictures (2026-11-09). The SDK's switch (Xenia Canary's draw_resolution_scale_threshold,
    // D3D12 only); only when nothing set it.
    SetDefaultIfUnset("draw_resolution_scale_threshold", "640");
    // Native surfaces: the SDK leaves a render target's pixels where the game drew them instead of
    // copying them through its EDRAM model each time another target takes the same EDRAM, except
    // the copies this game needs (gpu_native_surfaces_keep, in gpu_transfer_report's names).
    // Swap Force reads depth as colour (its fog and sky: without those copies they go white in
    // Wildwoods 3, Frostguard and the Barrens, 2026-11-08), so the depth -> colour kinds stay; the
    // colour -> depth and colour -> colour ones go. In the hub at 2x, uncapped: 147.9 -> 158.9 FPS
    // (+7.4 %); a story sweep of every level and pictures at a fixed spot looked the same as without
    // (2026-11-10). Both only when nothing set them.
    // The native Vulkan renderer has neither setting ("Could not set ..." in its log).
    if (!skylanders::NativeRenderer()) {
      SetDefaultIfUnset("gpu_native_surfaces", "true");
      SetDefaultIfUnset("gpu_native_surfaces_keep", "D0x1->C0x1,D1x1->C14x1,D0x1->C14x1,D1x1->C0x1");
    }
    // Swap Force recognizes figures of its own and the two earlier games only.
    SetDefault("portal_menu_games", "Spyro's Adventure;Giants;Swap Force");
    // For the launcher (Core of Light): the settings menu's pages with their values as a file,
    // then quit, before a window opens (--settings_schema, settings_schema.h).
    skylanders::WriteSettingsSchemaIfRequested(
        config, [] { return swapforcerecomp::BuildSettingsPages([] {}); }, settings_path_);
    // For the launcher: the title music from the disc as a file, then quit (--export_title_music).
    skylanders::ExportTitleMusicIfRequested(game_data_root(), TitleMusic());
  }

  void OnPostSetup() override {
    // One figure folder for every game (Documents\Skylanders\Figures), like the real figures next
    // to the portal; the first start copies this game's old per-game folder into it.
    skylanders::InstallPortal(skylanders::SharedFiguresDir(user_data_root()));
    // The figure pictures this game reads from the disc, also as files for the Core of Light
    // launcher's figure library (Documents\Skylanders\Pictures\Swap Force).
    // Version 2: the LightCores' own pictures (Core of Light #247).
    skylanders::StartFigurePictureCache(skylanders::SharedPicturesDir(user_data_root(), "Swap Force"), 2);
    // And the title music, once (title_music.h).
    skylanders::StartTitleMusicExport(game_data_root(), TitleMusic(),
                                      skylanders::SharedPicturesDir(user_data_root(), "Swap Force"));
    // The Discord status, when the player switched it on (F4 > Spiel).
    skylanders::StartDiscordPresence("Swap Force");
    // A real crash logs where in the game it happened (guest call chain and registers).
    skylanders::dev::InstallCrashReport(runtime()->memory());
    // And where the player was (the level and position), in the log and with a problem note.
    swapforcerecomp::InstallWhere(user_data_root());
    // The achievements list (F7, F4 > Spiel > Erfolge); the kernel's list exists from launch on.
    skylanders::RegisterAchievementsMenu(
        imgui_drawer(), immediate_drawer(), &app_context(), runtime(),
        [this]() -> rex::system::AchievementManager* {
          return runtime() && runtime()->kernel_state() ? &achievements() : nullptr;
        });
    skylanders::free_camera::Install(runtime()->input_system());
    skylanders::dev::InstallInputScript(
        runtime()->input_system(), runtime()->memory(),
        [this]() -> uint64_t {
          auto* graphics_system = runtime() ? runtime()->graphics_system() : nullptr;
          return graphics_system ? graphics_system->guest_frame_count() : 0;
        },
        [this](std::function<void()> f) { app_context().CallInUIThread(std::move(f)); });
    // The F3 debug overlay's FPS line only shows once something calls this; nothing did, so it
    // silently stayed blank. Sampled from the SDK's dedicated guest-swap counter (which only
    // advances on an actual presented guest frame -- see CommandProcessor::guest_frame_count())
    // rather than counting how often the overlay itself gets redrawn: the overlay is repainted at
    // the host's presentation rate, which is a different clock than the guest's and would have
    // reported host FPS mislabeled as "Guest".
    SetGuestFrameStats([this] { return ComputeFrameStats(); });
    // Opens the portal menu by itself when the game shows its "place your Skylander" prompt.
    swapforcerecomp::StartMagicMomentWatch(runtime()->memory());
    // Items go on and off the portal only once the player's Skylander is back in the game.
    skylanders::SetGameBusyProvider([] { return swapforcerecomp::MagicMomentActive(); });
    // Pictures and names for the portal menu from the game's own toy data and collection icons.
    swapforcerecomp::InstallToyImages(runtime()->memory(), game_data_root() / "archives");
    // The levels' names for the Discord status.
    swapforcerecomp::InstallLevelNames(game_data_root() / "archives");
    // Element and stat symbols, hats and upgrades for the menu, also from the game's files.
    swapforcerecomp::InstallGameArt(runtime()->memory(), game_data_root() / "archives");
    // 16x texture filtering unless the owner set his own (skylanders-portal settings_schema.h).
    skylanders::ApplyGraphicsDefaults();
    // An HD texture pack in Documents\Skylanders\Textures\Swap Force, if there is one.
    skylanders::UseTexturePack(user_data_root(), "Swap Force");
    // Estimate the EDRAM extent of draws without clipping by running their vertex shader on the
    // CPU (Xenia's default; the SDK defaults to off). Without it, with the faster RTV render target
    // path, a full-screen pass into the k_32_FLOAT target at EDRAM base 507 counts as using the
    // whole EDRAM, wrapping around into the lit scene at base 0. The following ownership transfer
    // copies the 32-bit float data over the scene before the game resolves it, so the resolved
    // texture is white and every character composited from it turns black (portal intro cards,
    // in-engine cutscenes, parts of levels). Found with RenderDoc: resolve parameters are identical
    // to ROV, only the EDRAM contents differ. See docs/STATUS.md (2026-10-17).
    if (!rex::cvar::HasNonDefaultValue("execute_unclipped_draw_vs_on_cpu") &&
        !rex::cvar::SetFlagAsProgramDefault("execute_unclipped_draw_vs_on_cpu", "true")) {
      REXLOG_WARN("Could not enable execute_unclipped_draw_vs_on_cpu");
    }
  }

  void OnConfigureFonts(ImFontAtlas* atlas) override {
    // The SDK's built-in font (ProggyTiny, forced OversampleH/V=1 + PixelSnapH) is a tiny debug
    // font with no antialiasing. Add a real, readable, antialiased font (ImFontConfig's default
    // oversampling applies since we don't override it) and make it the default everywhere,
    // including the SDK's own F3/console/F4/F7 overlays.
    const float font_size = 18.0f * float(REXCVAR_GET(ui_scale));
    ImFont* font = nullptr;
#ifdef _WIN32
    font = atlas->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", font_size);
#else
    ImFontConfig retry;
    retry.Flags |= ImFontFlags_NoLoadError;
    for (const std::string& path : skylanders::menu_draw::FindDefaultUiFontPaths()) {
      font = atlas->AddFontFromFileTTF(path.c_str(), font_size, &retry);
      if (font) break;
    }
#endif
    if (font) ImGui::GetIO().FontDefault = font;
    // The menus' titles and text in the game's own fonts (its ProximaNova bitmap fonts, #54).
    const skylanders::GameFonts fonts = swapforcerecomp::LoadGameFonts(game_data_root_);
    // And the question mark for the Soul Gems while they bring random Skylanders.
    swapforcerecomp::InstallGemMark(fonts);
    skylanders::SetGameFonts(fonts);
    skylanders::AddPortalMenuFonts(atlas);
  }

  void OnConfigureStyle(ImGuiStyle& imgui_style, rex::ui::Style& ui_style) override {
    (void)ui_style;
    // Replace the SDK's green terminal-console theme with ImGui's normal dark theme, plus a
    // light blue accent so it still has some identity.
    ImGui::StyleColorsDark(&imgui_style);
    imgui_style.WindowRounding = 4.0f;
    imgui_style.FrameRounding = 3.0f;
    imgui_style.Colors[ImGuiCol_Button] = ImVec4(0.20f, 0.45f, 0.80f, 0.75f);
    imgui_style.Colors[ImGuiCol_ButtonHovered] = ImVec4(0.26f, 0.55f, 0.90f, 0.90f);
    imgui_style.Colors[ImGuiCol_ButtonActive] = ImVec4(0.16f, 0.38f, 0.70f, 1.00f);
    imgui_style.Colors[ImGuiCol_Header] = ImVec4(0.20f, 0.45f, 0.80f, 0.55f);
    imgui_style.Colors[ImGuiCol_HeaderHovered] = ImVec4(0.26f, 0.55f, 0.90f, 0.70f);
    imgui_style.Colors[ImGuiCol_HeaderActive] = ImVec4(0.16f, 0.38f, 0.70f, 0.85f);
    imgui_style.Colors[ImGuiCol_TitleBgActive] = ImVec4(0.16f, 0.38f, 0.70f, 1.00f);
    imgui_style.ScaleAllSizes(float(REXCVAR_GET(ui_scale)));
  }

  void OnCreateDialogs(rex::ui::ImGuiDrawer* drawer) override {
    // The game's name in the title bar, the taskbar and Alt+Tab, not the program's and the SDK's version.
    if (window()) window()->SetTitle(SKYLANDERS_GAME_TITLE);
    skylanders::RegisterPortalMenu(drawer, &app_context(), immediate_drawer());
    // The swap wheel over the Skylander: src/hooks/player_place_hook.cpp tells where it is (Core of Light #280).
    skylanders::UsePlayerPlaces();
    // The Skylander stays on while the portal menu is open and comes off only when another Skylander is picked: lifted
    // at the menu's start, a magic item swap put it back on and the game played its arrival again (Core of Light
    // #249). The game pauses behind the menu instead (its own pause menu, Start; B before a swap), as in Giants.
    skylanders::KeepSkylanderOnWhileMenuOpen(true);
    skylanders::PauseGameWhileMenuOpen(true);
    // The portal menu's options (shown games, only my figures) go into the settings file.
    skylanders::SetPortalMenuConfigPath(settings_path_);
    // L3 + R3 or F9: which controller plays as which player.
    skylanders::RegisterPlayerMenu(drawer, &app_context());
    // F1 or F4 > Game: the game stands still and the camera flies (hooks/photo_mode_hook.cpp).
    skylanders::RegisterPhotoMode(drawer, &app_context(), window(),
                                  {"Swap Force", &swapforcerecomp::PhotoModeCanOpen});
    // The settings menu takes F4 (and Back + RB); the SDK's full list of every setting moves to
    // F11 and stays reachable from the menu's last page (F10 until 2026-12-21, but that is Play
    // together's lobby key while a co-op game is hosted).
    SetDefault("bind_settings", "F11");
    skylanders::RegisterSettingsMenu(
        drawer, &app_context(), swapforcerecomp::BuildSettingsPages([] {
          // Through the SDK overlay's own key bind.
          const auto key = rex::ui::ParseVirtualKey(rex::cvar::GetFlagByName("bind_settings"));
          rex::ui::KeyEvent event(nullptr, key, 1, false, false, false, false, false);
          rex::ui::ProcessKeyEvent(event);
        }),
        settings_path_);
    // The controls page shows the menu buttons on the game's own controller picture.
    skylanders::SetControllerPicture(swapforcerecomp::GameArtControllerPicture());
    skylanders::RegisterPortalOverlay(drawer);
  }

  void OnConfigurePaths(rex::PathConfig& paths) override {
    // One data folder for every game (the owner's call, 2026-10-24): "Swap Force" in
    // Documents\Skylanders or in the folder picked in Core of Light. The game's old folder
    // (Documents\swapforcerecomp) is copied there once.
    skylanders::UseSharedDataFolder(paths.user_data_root, paths.cache_root, "Swap Force");
    // game_data_root is read from the cvar registry before the config file loads (see
    // ReXApp::SetupEnvironment), so --game_data_root can't be set via swapforcerecomp.toml the way
    // portal_mode etc. can. Defaulting to "rom" (relative to the working directory, matching every
    // documented way of running this game) means most users need neither the flag nor a config
    // entry for it.
    if (paths.game_data_root.empty()) paths.game_data_root = "rom";
    game_data_root_ = paths.game_data_root;
    if (!REXCVAR_GET(config_file).empty()) {
      paths.config_path = std::filesystem::u8path(REXCVAR_GET(config_file));
    }
    settings_path_ = paths.config_path;
  }

  void OnPostInitLogging() override {
    // The launcher only wants the settings pages (settings_schema.h), which need no disc.
    if (skylanders::SettingsSchemaRequested()) return;
    // ReXApp reports a missing --game_data_root itself when it builds the runtime.
    if (game_data_root_.empty()) return;
    const auto xex = game_data_root_ / "default.xex";
    // Utf8() and wide messages, not path::string(): that throws for characters outside the ANSI
    // code page, and this runs on every startup.
    // The build and the machine first: which version a report comes from (no names, no paths).
    REXLOG_INFO("{}", skylanders::xex::BuildAndSystemLine(SKYLANDERS_GAME_TITLE));
    REXLOG_INFO("{}", skylanders::xex::OriginLine());
    REXLOG_INFO("Checking {} against the pinned SHA-256", skylanders::xex::Utf8(xex));
    const auto result = skylanders::xex::VerifyXex(xex, SKYLANDERS_XEX_SHA256);
    const auto problem = skylanders::xex::DescribeXexProblem(
        xex, result, SKYLANDERS_XEX_SHA256, SKYLANDERS_GAME_TITLE, skylanders::menu_draw::GermanText());
    if (problem.empty()) {
      REXLOG_INFO("default.xex verified");
      return;
    }
    Fatal(problem);
  }

 private:
  // Sets a setting's default without overriding what the user put in the settings file.
  static void SetDefault(std::string_view name, std::string_view value) {
    // A skip because the settings file or the command line set it (a higher source) is no failure.
    if (!rex::cvar::HasNonDefaultValue(name) && !rex::cvar::SetFlagAsProgramDefault(name, value) &&
        rex::cvar::GetFlagSource(name) <= rex::cvar::Source::kProgram) {
      REXLOG_WARN("Could not set {} to {}", name, value);
    }
  }

  // The same, but only when nothing set the setting at all, so a choice of the compiled-in value
  // (e.g. no sharpening, "bilinear") stays chosen.
  static void SetDefaultIfUnset(std::string_view name, std::string_view value) {
    if (rex::cvar::GetFlagSource(name) == rex::cvar::Source::kDefault &&
        !rex::cvar::SetFlagAsProgramDefault(name, value)) {
      REXLOG_WARN("Could not set {} to {}", name, value);
    }
  }

  [[noreturn]] static void Fatal(const std::string& message) {
    REXLOG_ERROR("{}", message);
#ifdef _WIN32
    // message is UTF-8; std::filesystem::path(std::string) assumes the ANSI code page on Windows
    // and mangles anything outside it, so go through the char8_t overload instead (see Utf8()'s
    // own comment for why path::string() has the same trap in the other direction).
    const std::u8string u8(reinterpret_cast<const char8_t*>(message.data()), message.size());
    const auto wide = std::filesystem::path(u8).wstring();
    MessageBoxW(nullptr, wide.c_str(), L"SwapForceRecomp", MB_OK | MB_ICONERROR);
#endif
    std::exit(2);
  }

  // Averaged over kFpsRefreshInterval rather than a raw frame-to-frame delta: at 60-240Hz a raw
  // instantaneous value changes every single call and is unreadable.
  static constexpr double kFpsRefreshIntervalSeconds = 0.5;

  // Called once per host-rendered overlay frame (see OnPostSetup's comment above), which is a
  // different, faster-or-slower clock than the guest's. So rather than counting these calls, each
  // one just samples the SDK's presented-guest-frame counter and computes guest FPS from how much
  // *that* advanced over the window -- the call frequency of this function doesn't matter.
  rex::ui::FrameStats ComputeFrameStats() {
    const auto now = std::chrono::steady_clock::now();
    uint64_t guest_frame_count = 0;
    if (auto* graphics_system = runtime() ? runtime()->graphics_system() : nullptr) {
      guest_frame_count = graphics_system->guest_frame_count();
    }

    if (last_frame_stats_time_) {
      double elapsed_seconds = std::chrono::duration<double>(now - *last_frame_stats_time_).count();
      if (elapsed_seconds >= kFpsRefreshIntervalSeconds) {
        uint64_t delta_frames = guest_frame_count - last_guest_frame_count_;
        // Guard against a zero (or negative/wrapped) delta: with the overlay open but the guest
        // stalled/paused/loading, no new frames were presented in this window, so leave the
        // cached values as-is rather than dividing by a frame count of zero.
        if (delta_frames > 0 && guest_frame_count > last_guest_frame_count_) {
          cached_fps_ = double(delta_frames) / elapsed_seconds;
          cached_frame_time_ms_ = (elapsed_seconds / double(delta_frames)) * 1000.0;
        }
        last_guest_frame_count_ = guest_frame_count;
        last_frame_stats_time_ = now;
      }
    } else {
      last_guest_frame_count_ = guest_frame_count;
      last_frame_stats_time_ = now;
    }

    rex::ui::FrameStats stats;
    stats.fps = cached_fps_;
    stats.frame_time_ms = cached_frame_time_ms_;
    stats.frame_count = guest_frame_count;
    return stats;
  }

  std::filesystem::path game_data_root_;
  std::filesystem::path settings_path_;  // swapforcerecomp.toml
  std::optional<std::chrono::steady_clock::time_point> last_frame_stats_time_;
  uint64_t last_guest_frame_count_ = 0;
  double cached_fps_ = 0.0;
  double cached_frame_time_ms_ = 0.0;
};
