#include "host.h"

#include "game_access.h"

namespace gta2dx9 {
namespace {

const gta2mod_host* g_host = nullptr;
void* g_hwnd = nullptr;

std::string Join(const char* dir, const char* leaf) {
    std::string path = dir ? dir : ".";
    for (char& c : path) {
        if (c == '/') c = '\\';
    }
    if (!path.empty() && path.back() != '\\') path += '\\';
    return path + leaf;
}

}  // namespace

const gta2mod_host* Host() { return g_host; }

void SetHost(const gta2mod_host* host) {
    g_host = host;   // the port keeps the table for the mod's whole life
    game::g_guestBase = host->guest_base;
}

void SetHostWindow(void* hwnd) { g_hwnd = hwnd; }
void* HostWindow() { return g_hwnd; }

std::string RtxPath(const char* leaf) { return Join(g_host ? g_host->mod_dir : nullptr, leaf); }
std::string LogPath(const char* leaf) { return Join(g_host ? g_host->data_dir : nullptr, leaf); }
std::string GameDataDir() { return Join(g_host ? g_host->game_data_dir : nullptr, ""); }

}  // namespace gta2dx9

namespace game {

uint8_t* g_guestBase = nullptr;

bool Valid(uint32_t va, uint32_t size) {
    const gta2mod_host* host = gta2dx9::Host();
    return host && host->mem_valid && host->mem_valid(va, size);
}

uint32_t CallGuest(uint32_t va, uint32_t self, int n, const uint32_t* args) {
    const gta2mod_host* host = gta2dx9::Host();
    return host && host->call_guest ? host->call_guest(va, self, n, args) : 0;
}

HWND MainWindow() { return static_cast<HWND>(gta2dx9::HostWindow()); }

}  // namespace game
