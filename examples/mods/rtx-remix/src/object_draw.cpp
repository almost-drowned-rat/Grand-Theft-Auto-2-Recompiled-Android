// See object_draw.h. From 60plus's gibs.cpp (MIT, after gebdag/gta2-rtx-remix).
#include "object_draw.h"

#include "game_access.h"

namespace gta2dx9 {
namespace {

const void* g_drawing = nullptr;

}  // namespace

void NoteObjectDraw(const void* spriteObject) { g_drawing = spriteObject; }

const void* GameObjectBeingDrawn() { return g_drawing; }

bool GameObjectIsCorpse() {
    const uint8_t* object = static_cast<const uint8_t*>(g_drawing);
    if (!object) return false;
    if (*reinterpret_cast<const int32_t*>(object + game::kSpriteObjectBase) != game::kSpriteBasePed) return false;
    const uint8_t* physics = game::PtrAt(object + game::kSpriteObjectOwner);
    if (!game::PlausiblePointer(physics)) return false;
    const uint8_t* ped = game::PtrAt(physics + game::kPhysicsPed);
    if (!game::PlausiblePointer(ped)) return false;
    const int32_t state = *reinterpret_cast<const int32_t*>(ped + game::kPedState);
    if (state == game::kPedStateDead ||
        *reinterpret_cast<const int32_t*>(ped + game::kPedStatePending) == game::kPedStateDead) {
        return true;
    }
    // Knocked down and still alive - the player included - lies just as flat.
    return state == game::kPedStateInterrupted &&
           game::PedSubStateLying(*reinterpret_cast<const int32_t*>(ped + game::kPedSubState));
}

bool GameObjectIsPowerUp() {
    const uint8_t* object = static_cast<const uint8_t*>(g_drawing);
    if (!object) return false;
    const int32_t base = *reinterpret_cast<const int32_t*>(object + game::kSpriteObjectBase);
    if (base != game::kSpriteBaseCodeObj && base != game::kSpriteBaseCodeObjToo) return false;
    const int number = *reinterpret_cast<const uint16_t*>(object + game::kSpriteObjectNumber);
    return number >= game::kPowerUpSpriteFirst && number < game::kPowerUpSpriteFirst + game::kPowerUpSpriteCount;
}

}  // namespace gta2dx9
