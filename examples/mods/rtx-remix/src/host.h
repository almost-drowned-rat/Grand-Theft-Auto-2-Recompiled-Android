// GTA 2 Recompiled, RTX REMIX mod: what the renderer knows of the port that
// loaded it (the mod interface, src/mods/gta2_mod_api.h).
//
// The original gta2dx9.dll sat in gta2.exe's folder and found everything beside
// itself. Here the port hands over the mod's folder, the window and a way into
// the game's memory and code; this is where they are kept for the renderer.
#pragma once

#include <string>

#include "gta2_mod_api.h"

namespace gta2dx9 {

const gta2mod_host* Host();
void SetHost(const gta2mod_host* host);
void SetHostWindow(void* hwnd);   // the game's window, once it exists (renderer start)
void* HostWindow();

// <root>\mods\<folder>: gta2dx9.ini, the saved tuning, rtx.conf, the Remix
// runtime (d3d9.dll and the rest of it) and its rtx-remix\ folder.
std::string RtxPath(const char* leaf);
// <root>\data: the renderer's own log, the texture report.
std::string LogPath(const char* leaf);
// <root>\game\data: the game's own .gmp / .sty files.
std::string GameDataDir();

}  // namespace gta2dx9
