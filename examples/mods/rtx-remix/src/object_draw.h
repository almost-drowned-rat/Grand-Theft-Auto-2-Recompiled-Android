// Which game object the game is drawing right now: the port's object-draw hook
// (0x004BE060, gta2_mod_api.h object_draw) tells it, so every world sprite can
// be told which object it belongs to. (In gebdag's and 60plus's renderer this
// sat in gibs.cpp, which needed it first; the gibs are not part of this mod.)
#pragma once

#include <cstdint>

namespace gta2dx9 {

// The sprite object the object draw was entered with; null once it is done.
void NoteObjectDraw(const void* spriteObject);
const void* GameObjectBeingDrawn();

// Whether the sprite being drawn is a pedestrian lying on the ground: dead, or
// knocked down and not up yet.
bool GameObjectIsCorpse();

// Whether the sprite being drawn is a power-up token. About half of them have a
// near-black outline, which is what marks a fireball as effect artwork, so they
// have to be told apart by what they are rather than by how they look.
bool GameObjectIsPowerUp();

}  // namespace gta2dx9
