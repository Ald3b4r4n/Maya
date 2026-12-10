// Maya - SDL keys to the Windows virtual keys and scan codes the game reads
#pragma once
#include <SDL3/SDL.h>

namespace maya {
// 0 if the key has no Windows counterpart the game could use
int vkey_from_scancode(SDL_Scancode sc);
int pc_scancode(SDL_Scancode sc);
const char* vkey_name(int vkey);
}  // namespace maya
