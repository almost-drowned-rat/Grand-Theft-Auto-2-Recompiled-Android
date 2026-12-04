// GTA 2 Recompiled, RTX REMIX mod: the RTX Remix renderer as a mod with code
// (src/mods/gta2_mod_api.h, docs/mods.md). Windows x64, NVIDIA RTX only.
//
// The graphics of gebdag/gta2-rtx-remix (MIT, LICENSE.gta2-rtx-remix): the
// world built from the game's live map, its textures and sprites, the lights
// for Remix and the day / night sky - in the 64-bit form 60plus ported to the
// recomp (issue #1). Only the graphics: the gibs, the F4 panel, the light
// benchmark, the frame limiter and the DirectX 6 stand-in for old plugins are
// not part of it.
//
// Every address the port passes is a guest address; game::Host turns it into a
// pointer into the guest memory block. Nothing here runs unless the player
// switched the mod ON under RECOMP OPTIONS > MODS, and it draws only on an
// NVIDIA RTX card with the Remix runtime beside it; otherwise it says why on its
// page and the port's own renderer draws as always.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dxgi.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../engine/renderer.h"

#include "game_access.h"
#include "host.h"
#include "hud_pass.h"
#include "live_geometry.h"
#include "log.h"
#include "object_draw.h"
#include "plugin_draw.h"
#include "remix_api.h"
#include "remix_lights.h"
#include "settings.h"
#include "synthetic_lights.h"
#include "texture_store.h"
#include "time_of_day.h"
#include "world_view.h"

using gta2dx9::Log;

namespace {

const gta2mod_host* H = nullptr;
gta2dx9::WorldView g_world;
bool g_drawing = false;       // the renderer took the window
bool g_worldTried = false;    // the world view has been asked to come up
char g_status[64] = "";

// the mod's lines under RECOMP OPTIONS > MODS > RTX REMIX
const char* const kOnOff[] = {"OFF", "ON"};
const char* const kHours[] = {"00:00", "01:00", "02:00", "03:00", "04:00", "05:00", "06:00", "07:00",
                              "08:00", "09:00", "10:00", "11:00", "12:00", "13:00", "14:00", "15:00",
                              "16:00", "17:00", "18:00", "19:00", "20:00", "21:00", "22:00", "23:00"};
const char* const kSpeeds[] = {"STOPPED", "0.5X", "1X", "2X", "5X", "10X"};
const float kClockSpeeds[] = {0.0f, 0.5f, 1.0f, 2.0f, 5.0f, 10.0f};
enum { OPT_TIME_OF_DAY, OPT_START_HOUR, OPT_CLOCK_SPEED, OPT_MAP_LIGHTS, OPT_EFFECT_LIGHTS, OPT_N };
const gta2mod_option kOptions[OPT_N] = {
    {"DAY / NIGHT CYCLE", "rtx_time_of_day", 2, kOnOff, 1, 0},
    {"START TIME", "rtx_start_hour", 24, kHours, 2, 0},
    {"CLOCK SPEED", "rtx_clock_speed", 6, kSpeeds, 2, 0},
    {"CITY LIGHTS", "rtx_map_lights", 2, kOnOff, 1, 0},
    {"EFFECT LIGHTS", "rtx_effect_lights", 2, kOnOff, 1, 0},
};
int g_opt[OPT_N];   // their indices from option_add

bool FileExists(const std::string& path) {
    const DWORD attributes = GetFileAttributesA(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

void HostLog(const char* fmt, ...) {
    char line[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (H && H->log) H->log(line);
}

// RTX Remix needs an NVIDIA RTX card (path tracing on its RT cores). Asked of
// DXGI before anything of Remix is loaded, so an AMD or Intel card, or an older
// NVIDIA one, never meets the runtime: the port draws as always instead.
bool NvidiaRtxPresent(std::string* found) {
    typedef HRESULT(WINAPI * CreateFactory1)(REFIID, void**);
    HMODULE dxgi = LoadLibraryA("dxgi.dll");
    auto create = dxgi ? reinterpret_cast<CreateFactory1>(GetProcAddress(dxgi, "CreateDXGIFactory1")) : nullptr;
    IDXGIFactory1* factory = nullptr;
    if (!create || FAILED(create(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory)))) {
        *found = "no DXGI";
        return false;
    }
    bool ok = false;
    IDXGIAdapter1* adapter = nullptr;
    for (UINT i = 0; !ok && factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i) {
        DXGI_ADAPTER_DESC1 desc = {};
        adapter->GetDesc1(&desc);
        adapter->Release();
        if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;
        char name[128];
        WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, sizeof(name), nullptr, nullptr);
        if (!found->empty()) *found += ", ";
        char vendor[16];
        snprintf(vendor, sizeof(vendor), " (0x%04X)", desc.VendorId);
        *found += std::string(name) + vendor;
        // RTX in the name: every NVIDIA card with RT cores carries it (GeForce RTX, RTX A / Ada, Quadro RTX)
        ok = desc.VendorId == 0x10DE && strstr(name, "RTX") != nullptr;
    }
    factory->Release();
    return ok;
}

// Remix's newer GUI input method (Remix Plus 1.5) puts a topmost window of its
// own over the game and gives it the keyboard focus: the game then gets no keys
// at all. The option has to be in rtx.conf before the device exists; written
// there if a replaced rtx.conf has lost it (user.conf still wins). (60plus)
void EnsureOldGuiInputMethod() {
    const std::string path = gta2dx9::RtxPath("rtx.conf");
    if (FILE* in = fopen(path.c_str(), "rb")) {
        std::string text;
        char buffer[4096];
        size_t got;
        while ((got = fread(buffer, 1, sizeof(buffer), in)) > 0) text.append(buffer, got);
        fclose(in);
        if (text.find("useNewGuiInputMethod") != std::string::npos) return;
    }
    if (FILE* out = fopen(path.c_str(), "ab")) {
        fputs("\n# GTA 2 Recompiled: keep the keyboard with the game\nrtx.useNewGuiInputMethod = False\n", out);
        fclose(out);
        Log("rtx.conf: added rtx.useNewGuiInputMethod = False (the game gets no keys without it)");
    }
}

// gta2dx9.ini, as the original read it, less what does not apply here.
void LoadConfig() {
    const std::string iniPath = gta2dx9::RtxPath("gta2dx9.ini");
    const char* ini = iniPath.c_str();
    const int pitch = GetPrivateProfileIntA("camera", "pitch_tenths", -900, ini);
    const int fov = GetPrivateProfileIntA("camera", "fov_tenths", 400, ini);
    const bool gameTiles = GetPrivateProfileIntA("renderer", "use_game_tiles", 1, ini) != 0;
    g_world.Configure(pitch / 10.0f, fov / 10.0f, gameTiles, gta2dx9::PresentWindow::GameWindow);
    // 0 x 0: the window's client area.
    g_world.SetRenderSize(GetPrivateProfileIntA("renderer", "render_width", 0, ini),
                          GetPrivateProfileIntA("renderer", "render_height", 0, ini));
    const int lift = GetPrivateProfileIntA("renderer", "sprite_lift_thousandths",
                                           static_cast<int>(gta2dx9::kDefaultSpriteLift * 1000.0f + 0.5f), ini);
    gta2dx9::SetSpriteLift(lift / 1000.0f);
    gta2dx9::SetSpriteConform(GetPrivateProfileIntA("renderer", "sprite_conform", 1, ini) != 0);
    const int height = GetPrivateProfileIntA("renderer", "sprite_height_thousandths",
                                             static_cast<int>(gta2dx9::kDefaultSpriteHeight * 1000.0f + 0.5f), ini);
    gta2dx9::SetSpriteHeight(height / 1000.0f);
    gta2dx9::SetSpriteRoll(GetPrivateProfileIntA("renderer", "sprite_roll_thousandths",
                                                 static_cast<int>(gta2dx9::kDefaultSpriteRoll * 1000.0f + 0.5f), ini) /
                           1000.0f);
    // The port widens the game's view rectangle to its own ASPECT RATIO.
    gta2dx9::SetSpawnOffscreen(false);
    gta2dx9::SetBlood(GetPrivateProfileIntA("renderer", "blood", gta2dx9::kDefaultBlood ? 1 : 0, ini) != 0);
    gta2dx9::SetOwnCarLamps(
        GetPrivateProfileIntA("renderer", "own_car_lamps", gta2dx9::kDefaultOwnCarLamps ? 1 : 0, ini) != 0);
    gta2dx9::SetTextureDumping(GetPrivateProfileIntA("renderer", "dump_textures", 0, ini) != 0);

    gta2dx9::TimeOfDaySettings& tod = gta2dx9::TimeOfDay();
    tod.latitudeDeg = GetPrivateProfileIntA("timeofday", "latitude_tenths", 400, ini) / 10.0f;
    tod.declinationDeg = GetPrivateProfileIntA("timeofday", "declination_tenths", 0, ini) / 10.0f;
    const int lightsOff = GetPrivateProfileIntA("timeofday", "lights_off_hhmm", 600, ini);
    const int lightsOn = GetPrivateProfileIntA("timeofday", "lights_on_hhmm", 1800, ini);
    tod.lightsOffHour = static_cast<float>(lightsOff / 100) + static_cast<float>(lightsOff % 100) / 60.0f;
    tod.lightsOnHour = static_cast<float>(lightsOn / 100) + static_cast<float>(lightsOn % 100) / 60.0f;
}

// The mod's page lines: they win over gta2dx9.ini and the saved tuning, and are
// applied again whenever the player changes one there.
void ApplyOptions(bool resetClock) {
    gta2dx9::TimeOfDaySettings& tod = gta2dx9::TimeOfDay();
    const float oldStart = tod.startHour;
    tod.enabled = H->option_get(g_opt[OPT_TIME_OF_DAY]) != 0;
    const int hour = H->option_get(g_opt[OPT_START_HOUR]);
    tod.startHour = static_cast<float>(hour);
    const int speed = H->option_get(g_opt[OPT_CLOCK_SPEED]);
    tod.paused = speed == 0;
    if (speed > 0) tod.minutesPerSecond = kClockSpeeds[speed];
    gta2dx9::LightsSettings().enabled = H->option_get(g_opt[OPT_MAP_LIGHTS]) != 0;
    gta2dx9::SyntheticLightsSettings().enabled = H->option_get(g_opt[OPT_EFFECT_LIGHTS]) != 0;
    if (resetClock || tod.startHour != oldStart) gta2dx9::TimeOfDaySetHour(tod.startHour);
    Log("options: day / night %s from %02d:00 at %.1f game min/s%s, city lights %s, effect lights %s",
        tod.enabled ? "on" : "off", hour, tod.minutesPerSecond, tod.paused ? " (stopped)" : "",
        gta2dx9::LightsSettings().enabled ? "on" : "off", gta2dx9::SyntheticLightsSettings().enabled ? "on" : "off");
}

// The device on the port's window, once. Not fatal if it is not up yet: the
// world view retries from the frame loop.
void EnsureWorld() {
    if (g_worldTried) return;
    HWND window = static_cast<HWND>(gta2dx9::HostWindow());
    if (!window) return;
    g_worldTried = true;
    RECT client = {};
    GetClientRect(window, &client);
    const int width = client.right > 0 ? client.right : 640;
    const int height = client.bottom > 0 ? client.bottom : 480;
    std::string error;
    if (!g_world.Initialize(window, width, height, &error)) Log("world view init deferred: %s", error.c_str());
}

// The port's colours have red in the low byte; D3D's have it in bits 16..23.
uint32_t RgbaToArgb(uint32_t c) { return (c & 0xFF00FF00u) | ((c >> 16) & 0xFFu) | ((c & 0xFFu) << 16); }

// ---- the renderer table ----------------------------------------------------

int Start(void* native_window, int w, int h) {
    if (!native_window) return 0;
    gta2dx9::SetHostWindow(native_window);
    Log("window %p, %dx%d", native_window, w, h);
    // Remix reads rtx.conf / user.conf and its rtx-remix\ folder relative to the
    // working directory, not to its own DLL. The port's paths are all absolute,
    // so the process can work in the mod's folder.
    const std::string dir = gta2dx9::RtxPath("");
    EnsureOldGuiInputMethod();
    if (!SetCurrentDirectoryA(dir.c_str()))
        Log("could not change the working directory to %s (error %lu): Remix will not find rtx.conf",
            dir.c_str(), GetLastError());
    EnsureWorld();
    g_drawing = true;
    snprintf(g_status, sizeof(g_status), "RUNNING");
    HostLog("RTX Remix draws the game");
    return 1;
}

void Stop() {
    if (!g_drawing) return;
    g_world.Shutdown();
    g_drawing = false;
}

void WindowResized(int w, int h) { Log("window now %dx%d (the device keeps its size)", w, h); }
void GbhInit() { EnsureWorld(); }
void BeginScene() {
    EnsureWorld();
    g_world.BeginFrame();
}
void EndScene() { g_world.RenderFrame(); }
void BeginLevel() {
    g_world.InvalidateWorld();
    gta2dx9::TimeOfDayReset();
}
void EndLevel() { g_world.InvalidateWorld(); }
void SetCamera(float minX, float minY, float maxX, float maxY) {
    g_world.SetVisibleTileBounds(minX, minY, maxX, maxY);
}
void SetWindow(float l, float t, float r, float b) { g_world.GetOverlay().NoteWindow(l, t, r, b); }

// Sprites (cars, pedestrians, power-ups) and the 2D UI share this entry point,
// so they are told apart by which call site reached it: the object draw
// (0x004BE060) is the only producer of world sprites.
void DrawQuad(uint32_t flags, uint32_t tex, uint32_t verts, uint32_t shade, uint32_t ret) {
    const float* vertices = reinterpret_cast<const float*>(game::Host(verts));
    const void* texture = game::Host(tex);
    if (!vertices) return;
    if (game::IsObjectDraw(ret)) {
        const bool lamps = ret == game::kObjectDrawLampsReturn;
        if (lamps && gta2dx9::SyntheticCarLampsReplaceQuads()) return;
        g_world.Live().AddSprite(flags, texture, vertices, 4, lamps);
        return;
    }
    g_world.GetOverlay().Quad(flags, texture, vertices, static_cast<uint8_t>(shade));
}

// World geometry, built by the static mesh; the game's draw is only a check.
void DrawTile(uint32_t flags, uint32_t tex, uint32_t verts, uint32_t shade) {
    g_world.CheckDrawnShape(4);
    g_world.CheckDrawnTile(game::Host(tex));
}
void DrawTriangle(uint32_t flags, uint32_t tex, uint32_t verts, uint32_t shade) { g_world.CheckDrawnShape(3); }
void DrawFlatRect(uint32_t verts, uint32_t argb) {
    const float* vertices = reinterpret_cast<const float*>(game::Host(verts));
    if (vertices) g_world.GetOverlay().FlatRect(vertices, argb);
}
void DrawLine(int x1, int y1, int x2, int y2, uint32_t colour) { g_world.GetOverlay().Line(x1, y1, x2, y2, colour); }
void RegisterPalette(int index, uint32_t pal) {
    gta2dx9::StorePalette(index, reinterpret_cast<const uint32_t*>(game::Host(pal)));
}
void FreePalette(int index) { gta2dx9::ForgetPalette(index); }
void FreeTexture(uint32_t tex) { gta2dx9::ForgetDeviceTexture(game::Host(tex)); }
// The game edits a texture's pixels between lock and unlock, so an unlock is
// the signal that any cached copy of it is stale.
void UnlockTexture(uint32_t tex) {
    auto* record = reinterpret_cast<gta2dx9::TextureRecord*>(game::Host(tex));
    if (record) ++record->revision;
}
void ResetLights() { gta2dx9::LightsBeginCollect(); }
void AddLight(uint32_t light) {
    if (const void* descriptor = game::Host(light)) gta2dx9::LightsAddRaw(descriptor);
}
void SetAmbient(float ambient) { gta2dx9::LightsSetAmbient(ambient); }
void InitImageTable(int count) { g_world.GetOverlay().InitImageTable(count); }
void FreeImageTable() { g_world.GetOverlay().FreeImageTable(); }
int LoadImage(uint32_t tga) { return g_world.GetOverlay().LoadImage(game::Host(tga)); }
int BlitImage(int image, int sx1, int sy1, int sx2, int sy2, int dx, int dy) {
    return g_world.GetOverlay().BlitImage(image, sx1, sy1, sx2, sy2, dx, dy);
}
void SetMode(int w, int h) { Log("game screen %dx%d", w, h); }
void ScreenClear() { g_world.NoteScreenClear(); }
void Flip() {}
void MovieFrame(const void* bgrx, int w, int h, int pitch) {
    EnsureWorld();
    g_world.ShowMovieFrame(bgrx, w, h, pitch);
}

// The port's own 2D (its menus, the minimap, the translated text) through the
// overlay's image primitives, which take game-screen pixels and 0..1 UVs.
void PortQuad(float x, float y, float w, float h, float u0, float v0, float u1, float v1, uint32_t rgba, int image,
              bool additive, bool linear) {
    const uint32_t c = RgbaToArgb(rgba);
    const gta2dx9::PluginVertex fan[4] = {
        {x, y, c, u0, v0}, {x + w, y, c, u1, v0}, {x + w, y + h, c, u1, v1}, {x, y + h, c, u0, v1}};
    g_world.GetOverlay().PluginPrimitives(gta2dx9::PluginPrimitive::TriangleFan, fan, 4, image, additive, linear);
}
void PortRect(float x, float y, float w, float h, uint32_t rgba) {
    PortQuad(x, y, w, h, 0, 0, 1, 1, rgba, -1, false, false);
}
void* PortAtlasCreate(const uint32_t* rgba, uint32_t w, uint32_t h) {
    if (!rgba || !w || !h) return nullptr;
    std::vector<uint32_t> argb(static_cast<size_t>(w) * h);
    for (size_t i = 0; i < argb.size(); ++i) argb[i] = RgbaToArgb(rgba[i]);
    const int id = g_world.GetOverlay().CreatePluginImage(static_cast<int>(w), static_cast<int>(h), argb.data());
    return id >= 0 ? reinterpret_cast<void*>(static_cast<intptr_t>(id) + 1) : nullptr;   // never null when valid
}
void PortAtlasQuad(void* atlas, float x, float y, float w, float h, float u0, float v0, float u1, float v1,
                   uint32_t rgba, int additive) {
    if (!atlas) return;
    const int id = static_cast<int>(reinterpret_cast<intptr_t>(atlas)) - 1;
    PortQuad(x, y, w, h, u0, v0, u1, v1, rgba, id, additive != 0, true);
}
void PortImage(const uint32_t* rgba, uint32_t iw, uint32_t ih, float x, float y, float w, float h) {
    static const uint32_t* source = nullptr;
    static int id = -1;
    if (!rgba) return;
    if (source != rgba || id < 0) {
        std::vector<uint32_t> argb(static_cast<size_t>(iw) * ih);
        for (size_t i = 0; i < argb.size(); ++i) argb[i] = RgbaToArgb(rgba[i]) | 0xFF000000u;
        if (id >= 0)
            g_world.GetOverlay().UpdatePluginImage(id, static_cast<int>(iw), static_cast<int>(ih), argb.data());
        else
            id = g_world.GetOverlay().CreatePluginImage(static_cast<int>(iw), static_cast<int>(ih), argb.data());
        source = rgba;
    }
    if (id >= 0) PortQuad(x, y, w, h, 0, 0, 1, 1, 0xFFFFFFFFu, id, false, false);
}

const gta2mod_renderer kRenderer = {
    Start, Stop, WindowResized,
    GbhInit, BeginScene, EndScene, BeginLevel, EndLevel, SetCamera, SetWindow,
    DrawQuad, DrawTile, DrawTriangle, DrawFlatRect, DrawLine,
    RegisterPalette, FreePalette, FreeTexture, UnlockTexture,
    ResetLights, AddLight, SetAmbient,
    InitImageTable, FreeImageTable, LoadImage, BlitImage,
    SetMode, ScreenClear, Flip, MovieFrame,
    PortRect, PortAtlasCreate, PortAtlasQuad, PortImage,
    30,   // the game's own ticks; more frames are Remix's frame generation
};

// ---- the plugin table ------------------------------------------------------

void Shutdown() {
    Stop();
    gta2dx9::CloseLog();
}

const char* Status() {
    if (g_drawing) {
        const char* api = gta2dx9::RemixApiStatusText();
        snprintf(g_status, sizeof(g_status), "%s", api && strstr(api, "ready") ? "RUNNING: REMIX LIGHTS ON"
                                                                               : "RUNNING: NO REMIX API");
    }
    return g_status;
}

void OptionChanged(int, int) { ApplyOptions(false); }
void HudDraw(int begin) { gta2dx9::HudPassNote(begin != 0); }
// which object each world sprite belongs to (corpses lie flat, power-ups are not effects)
void ObjectDraw(uint32_t sprite) { gta2dx9::NoteObjectDraw(sprite ? game::Host(sprite) : nullptr); }

gta2mod_plugin g_plugin = {
    GTA2MOD_API_VERSION, Shutdown, Status, OptionChanged,
    ObjectDraw,
    HudDraw,
    nullptr,   // ped_death: only the gibs used it
    nullptr,   // renderer: set in the entry once the card and the runtime are there
};

}  // namespace

extern "C" __declspec(dllexport) const gta2mod_plugin* gta2mod_entry(uint32_t version, const gta2mod_host* host) {
    if (version != GTA2MOD_API_VERSION || !host || !host->guest_base) return nullptr;
    H = host;
    gta2dx9::SetHost(host);
    for (int i = 0; i < OPT_N; ++i) g_opt[i] = host->option_add(&kOptions[i]);
    gta2dx9::OpenLog();
    Log("RTX REMIX mod for GTA 2 Recompiled; guest memory at %p, mod folder %s", host->guest_base, host->mod_dir);

    // Only on an NVIDIA RTX card, and only with the Remix runtime beside the mod:
    // otherwise the mod stays loaded (its page says why) but never draws.
    std::string cards;
    if (!NvidiaRtxPresent(&cards)) {
        snprintf(g_status, sizeof(g_status), "NEEDS AN NVIDIA RTX GPU");
        HostLog("no NVIDIA RTX card (%s): the port's renderer draws", cards.empty() ? "none found" : cards.c_str());
        return &g_plugin;
    }
    const std::string runtime = gta2dx9::RtxPath("d3d9.dll");
    if (!FileExists(runtime)) {
        snprintf(g_status, sizeof(g_status), "REMIX RUNTIME MISSING: SEE README");
        HostLog("no Remix runtime at %s (see the mod's README.txt): the port's renderer draws", runtime.c_str());
        return &g_plugin;
    }
    gta2::SetD3D9Module(runtime.c_str());
    HostLog("card %s, Remix runtime %s", cards.c_str(), runtime.c_str());

    LoadConfig();
    gta2dx9::HudPassInstall();
    gta2dx9::LightsInit(gta2dx9::RtxPath("gta2dx9_lights.ini").c_str());
    gta2dx9::SyntheticLightsLoad(gta2dx9::RtxPath("gta2dx9_effects.ini").c_str());
    gta2dx9::SettingsInit(gta2dx9::RtxPath("gta2dx9_settings.ini").c_str());
    gta2dx9::SettingsLoadAll();
    gta2dx9::TimeOfDayReset();
    ApplyOptions(true);
    snprintf(g_status, sizeof(g_status), "STARTS WITH THE GAME WINDOW");
    g_plugin.renderer = &kRenderer;
    return &g_plugin;
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(module);
    return TRUE;
}
