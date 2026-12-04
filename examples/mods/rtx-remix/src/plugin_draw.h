// 2D drawn into the overlay as plain primitives: here the port's own 2D (its
// menus, the minimap, the translated text) - see mod_main.cpp PortQuad. (The
// original also routed old DirectX 6 plugins' drawing through this; that part is
// not in this mod.)
//
// Positions are in the game's own screen pixels, the space the game's own HUD
// draws in; colours are 0xAARRGGBB; texture coordinates are 0..1.
#pragma once

#include <cstdint>

namespace gta2dx9 {

struct PluginVertex {
    float x, y;
    uint32_t colour;
    float u, v;
};

enum class PluginPrimitive { LineList, LineStrip, TriangleList, TriangleStrip, TriangleFan };

}  // namespace gta2dx9
